module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

module vortex.voxel;

import vortex.core;

// The wayside structures (engine/docs/design/land.md "Wayside structures"). Each type is a small plan of Box, Beam and
// Roof records in the structure's own frame (u to its front, v to its left), turned in quarter turns into the world, so
// boxes stay boxes. Every record stands on a foundation 1.5 m under the footprint's lowest ground, or on another record,
// so nothing floats and a blast frees only what it cuts loose.

namespace vortex::voxel {

    namespace {
        constexpr float kSpacing = 38.0f;       // the least distance between the middles of two clusters' sites
        constexpr float kSameKind = 300.0f;     // the least distance between two sites of one kind in different clusters
        constexpr float kEdge = 24.0f;          // metres kept from the fine grid's border
        constexpr float kFoundation = 1.5f;
        constexpr float kPiece = 1.0f;          // a ruined wall's top changes every metre

        uint64_t Mix(uint64_t x) {
            x ^= x >> 30;
            x *= 0xbf58476d1ce4e5b9ull;
            x ^= x >> 27;
            x *= 0x94d049bb133111ebull;
            return x ^ (x >> 31);
        }

        uint8_t Or(uint8_t id, uint8_t fallback) { return id != 0 ? id : fallback; }

        /// The world offset of a local (u, v) after `turn` quarter turns (u to +x at turn 0, turning towards +z).
        glm::vec2 Turned(int turn, glm::vec2 l) {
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

        constexpr std::array<Rule, kLandStructureKinds> kRules = {{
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
            {32.0f, 16.0f, 4.5f, 4.5f, 0.0f, 1.0e9f, 0.0f, 1.0e9f, Facing::Hashed}, // GoblinDungeon (planned in the cave only)
            {24.0f, 24.0f, 1.0f, 1.0f, 0.0f, 1.0e9f, 0.0f, 1.0e9f, Facing::Hashed}, // VillageWall (an arc of the ring, planned with the village)
        }};

        /// The village ring (settlements.md "The village ring"): a polygon of kRingChords chords on an ellipse round `centre`,
        /// its vertices turned by multiplication only (no libm: the plan is the same on every machine). An arc site builds
        /// chords [k0, k1); `openings` are the routes that cross it (a gate), `clear` the route points no wall or ditch
        /// may come within 3.5 m of.
        constexpr int kRingChords = 64;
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
        const std::array<glm::vec2, kRingChords + 1>& RingDirections() {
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

        /// Builds one structure's records in its own frame.
        class Builder {
        public:
            Builder(const LandMap& map, const LandGeneratorSettings& land, LandStructureSite& site)
                : m_Map(map), m_Land(land), m_Site(site), m(land.materials), vs(land.voxelSize) {}

            /// The village ring an arc of it is built from (VillageWall; none: the bench's arc).
            void SetRing(const RingSpec* ring) { m_Ring = ring; }
            glm::vec2 W(float u, float v) const { return m_Site.at + Turned(m_Site.turn, {u, v}); }
            float G(float u, float v) const {
                const glm::vec2 p = W(u, v);
                return LandHeight(m_Map, m_Land, p.x, p.y);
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
            int V(float metres) const { return int(std::floor(metres / vs)); }
            /// A box's edge (metres) as a voxel plane: the box holds the voxels whose centres lie in it, the rule of the beams,
            /// the roofs and Hollowkeep's boxes, so the parts of a structure meet on one voxel plane at any voxel size (the
            /// site's middle lies on a voxel plane).
            int Edge(float e) const { return -int(std::floor(0.5f - e / vs)); }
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

            void Box(float u0, float v0, float u1, float v1, float y0, float y1, uint8_t id) {
                if (y1 <= y0) return;
                const glm::vec2 a = W(u0, v0), b = W(u1, v1);
                const glm::vec2 lo = glm::min(a, b), hi = glm::max(a, b);
                FortRecord r;
                r.shape = FortShape::Box;
                r.id = id;
                r.a = lo;
                r.b = hi;
                r.lo = y0;
                r.hi = y1;
                r.min = glm::ivec3(Edge(lo.x), Edge(y0), Edge(lo.y));
                r.max = glm::max(glm::ivec3(Edge(hi.x), Edge(y1), Edge(hi.y)), r.min + 1);
                Add(r);
            }
            /// An oriented beam from (u0, v0) to (u1, v1), `half` either side, from y0 to y1, rising `rise` towards the end.
            void Beam(float u0, float v0, float u1, float v1, float half, float y0, float y1, uint8_t id, float rise = 0.0f) {
                FortRecord r;
                r.shape = FortShape::Beam;
                r.a = W(u0, v0);
                r.b = W(u1, v1);
                r.half = half;
                r.lo = y0;
                r.hi = y1;
                r.id = id;
                r.height = rise;
                const glm::vec2 lo = glm::min(r.a, r.b) - half - vs, hi = glm::max(r.a, r.b) + half + vs;
                r.min = glm::ivec3(V(lo.x), V(y0 + std::min(0.0f, rise)), V(lo.y));
                r.max = glm::max(glm::ivec3(V(hi.x) + 1, V(y1 + std::max(0.0f, rise)) + 1, V(hi.y) + 1), r.min + 1);
                Add(r);
            }
            /// A square pyramid roof over (u, v), its eaves `half` out at `eave`, rising `pitch` per metre in.
            void Pyramid(float u, float v, float half, float eave, float pitch, uint8_t cover) {
                FortRecord r;
                r.shape = FortShape::Roof;
                r.roof = FortRoof::Cone;
                r.block = FortBlock::Keep;
                r.a = W(u, v);
                r.b = Turned(m_Site.turn, {1.0f, 0.0f});
                r.half = half;
                r.lo = eave;
                r.height = pitch;
                r.id = cover;
                const float reach = half * 2.0f + 0.5f + vs;
                r.min = glm::ivec3(V(r.a.x - reach), V(eave - 0.5f), V(r.a.y - reach));
                r.max = glm::max(glm::ivec3(V(r.a.x + reach) + 1, V(eave + pitch * half + vs) + 1, V(r.a.y + reach) + 1), r.min + 1);
                Add(r);
            }
            /// A gable roof over (u, v) whose ridge runs along v, `length` either side; the slopes fall `pitch` per metre
            /// to the eaves `half` out along u.
            void Gable(float u, float v, float half, float length, float eave, float pitch, uint8_t cover) {
                FortRecord r;
                r.shape = FortShape::Roof;
                r.roof = FortRoof::Gable;
                r.a = W(u, v);
                r.b = Turned(m_Site.turn, {0.0f, 1.0f});
                r.half = half;
                r.length = length;
                r.lo = eave;
                r.height = pitch;
                r.id = cover;
                const float reach = std::max(half, length + 0.25f) + 0.5f + vs;
                r.min = glm::ivec3(V(r.a.x - reach), V(eave - 0.5f), V(r.a.y - reach));
                r.max = glm::max(glm::ivec3(V(r.a.x + reach) + 1, V(eave + pitch * half + vs) + 1, V(r.a.y + reach) + 1), r.min + 1);
                Add(r);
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
            /// The level pad of a building: the floor is the lowest ground over [-A - 1, A + front] x [-B - 1, B + 1], and
            /// everything over it is cut away (a bank on the uphill side).
            float Pad(float A, float B, float front = 1.0f) {
                float lo = 0.0f, hi = 0.0f;
                Range(-A - 1.0f, -B - 1.0f, A + front, B + 1.0f, lo, hi);
                m_Site.ground = lo;
                Box(-A - 1.0f, -B - 1.0f, A + front, B + 1.0f, lo, hi + 14.0f, 0);
                return lo;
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
            void VillageWall();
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
        };


        /// A burned stone ground floor (setting.md 5.1 "Ruin"): `plots` rooms side by side along v under one front, each
        /// with a door; the upper storeys are charred post stumps on the wall tops; one corner slumped into a rubble
        /// mound; a chimney stack stands at the back; charred beams lie on the scorched floors.
        void Builder::Farmstead(int plots) {
            const float t = 0.625f;
            const float A = plots == 1 ? 3.0f + 0.75f * R(1) : 3.5f;
            const float plotW = plots == 1 ? 8.0f + 2.0f * R(2) : 4.5f + 0.5f * R(2);
            const float B = 0.5f * plotW * float(plots);
            float lo = 0.0f, hi = 0.0f;
            Range(-A, -B, A, B, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation, floor = lo;
            const uint8_t charred = Or(m.charredWood, m.wood), scorched = Or(m.scorched, m.dirt), soot = Or(m.soot, m.stoneDark);
            // Clear the rooms (plants, bumps of ground) and lay the scorched floor.
            Box(-A + t, -B + t, A - t, B - t, floor, hi + 8.0f, 0);
            Box(-A + t, -B + t, A - t, B - t, floor - 0.5f, floor, scorched);
            const float base = (hi - floor) + 2.4f + 0.8f * R(3);
            const int slumped = int(Hash32(m_Hash + 77u) & 3u);   // the corner that fell
            const glm::vec2 corner(slumped & 1 ? A : -A, slumped & 2 ? B : -B);
            std::vector<float> plotBase(static_cast<size_t>(plots));
            for (int p = 0; p < plots; ++p) plotBase[size_t(p)] = base * (plots == 1 ? 1.0f : 0.7f + 0.45f * R(10u + uint32_t(p)));
            const auto plotOf = [&](float v) { return std::clamp(int(std::floor((v + B) / plotW)), 0, plots - 1); };
            // A wall piece's top over its own ground (the floor or higher: uphill pieces stand out of the slope).
            const auto ragged = [&](float u, float v, int k, uint32_t salt) {
                const float d = std::max(std::abs(u - corner.x), std::abs(v - corner.y));
                const float h = plotBase[size_t(plotOf(v))];
                const float local = std::max(floor, G(u, v));
                if (d < 2.5f) return local + 0.4f + 0.6f * R(salt + uint32_t(k));
                return local + h * (0.62f + 0.38f * R(salt + uint32_t(k)));
            };
            // The doors (one per plot, in its front wall) and the posts: where a wall piece kept 80 % of its plot's height,
            // a charred stump of the upper storey's frame stands on it.
            std::vector<float> doors(static_cast<size_t>(plots));
            for (int p = 0; p < plots; ++p) doors[size_t(p)] = -B + plotW * float(p) + 1.0f + (plotW - 3.25f) * R(20u + uint32_t(p));
            const auto post = [&](float u, float v, float top, int k) {
                if (top < std::max(floor, G(u, v)) + 0.8f * plotBase[size_t(plotOf(v))]) return;
                // A post on the front or back wall keeps 0.25 m from the side and party walls' ends beside it: a slot of a
                // voxel between them is no plan's.
                if (std::abs(u) > A - t)
                    for (int p = 0; p <= plots; ++p) {
                        const float w = -B + plotW * float(p);
                        if (v + 0.1875f > w - t - 0.25f && v - 0.1875f < w + t + 0.25f) return;
                    }
                const float h = 0.5f + 1.3f * R(40u + uint32_t(k));
                Box(u - 0.1875f, v - 0.1875f, u + 0.1875f, v + 0.1875f, top, top + h, charred);
            };
            const uint8_t body = m.stone;
            int k = 0;
            // The front (u = +A) and back walls run the whole length; the side and party walls fit between them. A door is
            // the front's pieces whose middles lie in its 1.25 m: its opening is their real extent.
            std::vector<float> doorLo(static_cast<size_t>(plots), 1.0e30f), doorHi(static_cast<size_t>(plots), -1.0e30f);
            Ruin(A - t, -B, A, B, bottom, floor + 0.5f, body, 0.375f, floor + 1.2f, [&](float v, int i) {
                for (int p = 0; p < plots; ++p)
                    if (v > doors[size_t(p)] && v < doors[size_t(p)] + 1.25f) {
                        float p0 = 0.0f, p1 = 0.0f;
                        PieceAt(-B, B, kPiece, i, p0, p1);
                        doorLo[size_t(p)] = std::min(doorLo[size_t(p)], p0);
                        doorHi[size_t(p)] = std::max(doorHi[size_t(p)], p1);
                        return floor;
                    }
                const float top = ragged(A, v, i, 100);
                if (i % 2 == 0) post(A - 0.3125f, v, top, k++);
                return top;
            });
            Ruin(-A, -B, -A + t, B, bottom, floor + 0.5f, body, 0.375f, floor + 1.2f, [&](float v, int i) {
                const float top = ragged(-A, v, i, 200);
                if (i % 2 == 1) post(-A + 0.3125f, v, top, k++);
                return top;
            });
            for (int p = 0; p <= plots; ++p) {
                const float v = -B + plotW * float(p);
                const float w0 = p == 0 ? v : (p == plots ? v - t : v - 0.5f * t);
                const float w1 = p == 0 ? v + t : (p == plots ? v : v + 0.5f * t);
                Ruin(-A + t, w0, A - t, w1, bottom, floor + 0.5f, body, 0.375f, floor + 1.2f, [&](float u, int i) {
                    const float top = ragged(u, v, i, 300u + uint32_t(p) * 17u);
                    if (i == 2) post(u, 0.5f * (w0 + w1), top, k++);
                    return top;
                });
            }
            for (int p = 0; p < plots; ++p)
                if (doorHi[size_t(p)] > doorLo[size_t(p)])
                    Door(A - 0.5f * t, 0.5f * (doorLo[size_t(p)] + doorHi[size_t(p)]), 0.5f * (doorHi[size_t(p)] - doorLo[size_t(p)]), 0.5f * t, floor,
                         floor + 2.25f);
            // The chimney stack of the first plot: chimneys outlast the fire.
            const float cv = -B + 0.5f * plotW;
            Box(-A, cv - 0.625f, -A + 1.125f, cv + 0.625f, bottom, floor + base + 1.5f, m.stone);
            Box(-A, cv - 0.625f, -A + 1.125f, cv + 0.625f, floor + base + 1.5f, floor + base + 1.875f, soot);
            // Fallen beams on the floors and a heap of burned rubble, then the slumped corner's mound outside.
            for (int p = 0; p < plots; ++p) {
                const float c = -B + plotW * (float(p) + 0.5f);
                const float s = R(50u + uint32_t(p)) < 0.5f ? 1.0f : -1.0f;
                Beam(-A + t + 0.5f, c - s * (0.5f * plotW - t - 0.6f), A - t - 0.5f, c + s * (0.5f * plotW - t - 0.6f), 0.1875f, floor, floor + 0.375f, charred);
                Box(-0.75f, c - 0.5f, 0.5f, c + 0.75f, floor, floor + 0.375f, Or(m.gravel, m.stone));
            }
            Mound(corner.x + (corner.x > 0.0f ? 1.25f : -1.25f), corner.y, 1.0f, 1.25f, 0.5f, Or(m.rubbleCore, m.stone), m.stone);
        }

        /// A felled stage tower (setting.md 5.1 "Ruin": felled tower stumps): a hollow stone stump with a door, and its
        /// fallen stage lying in a line of blocks and a charred beam where it fell.
        void Builder::TowerStump() {
            const float S = 2.5f + 0.5f * R(1), t = 1.0f;
            float lo = 0.0f, hi = 0.0f;
            Range(-S, -S, S, S, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation, floor = lo;
            const float base = (hi - floor) + 4.5f + 3.0f * R(2);
            const uint8_t granite = Or(m.granite, m.stoneDark), ashlar = Or(m.ashlar, m.stone);
            Box(-S + t, -S + t, S - t, S - t, floor, hi + 12.0f, 0);
            Box(-S + t, -S + t, S - t, S - t, floor - 0.5f, floor + 0.25f, Or(m.gravel, m.stone));
            const auto top = [&](int k, uint32_t salt) { return floor + base * (0.7f + 0.3f * R(salt + uint32_t(k))); };
            // The door in the front wall (u = +S): its threshold, and a lintel 2.25 m over the floor that rests on the
            // pieces either side of the door.
            float doorLo = 1.0e30f, doorHi = -1.0e30f;
            Ruin(S - t, -S, S, S, bottom, floor + 1.0f, ashlar, 0.0f, 0.0f, [&](float v, int k) {
                if (std::abs(v) < 0.75f) {
                    float p0 = 0.0f, p1 = 0.0f;
                    PieceAt(-S, S, kPiece, k, p0, p1);
                    doorLo = std::min(doorLo, p0);
                    doorHi = std::max(doorHi, p1);
                    return floor;
                }
                return top(k, 100);
            });
            Box(S - t, doorLo - 0.5f, S, doorHi + 0.5f, floor + 2.25f, floor + 0.7f * base, ashlar);
            Door(S - 0.5f * t, 0.5f * (doorLo + doorHi), 0.5f * (doorHi - doorLo), 0.5f * t, floor, floor + 2.25f);
            Ruin(-S, -S, -S + t, S, bottom, floor + 1.0f, ashlar, 0.0f, 0.0f, [&](float, int k) { return top(k, 200); });
            Ruin(-S + t, -S, S - t, -S + t, bottom, floor + 1.0f, ashlar, 0.0f, 0.0f, [&](float, int k) { return top(k, 300); });
            Ruin(-S + t, S - t, S - t, S, bottom, floor + 1.0f, ashlar, 0.0f, 0.0f, [&](float, int k) { return top(k, 400); });
            // Granite quoins at the 4 corners, as high as the lower wall beside them.
            for (const float cu : {-S, S - t})
                for (const float cv : {-S, S - t}) Box(cu, cv, cu + t, cv + t, bottom, floor + base * 0.7f, granite);
            // The fallen stage: blocks along one of the 3 sides away from the door, 1-11 m out.
            static constexpr glm::vec2 kSides[3] = {{-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}};
            const glm::vec2 d = kSides[Hash32(m_Hash + 5u) % 3u], side(-d.y, d.x);
            for (int k = 0; k < 5; ++k) {
                const float along = S + 1.5f + 2.0f * float(k);
                const float off = (R(60u + uint32_t(k)) - 0.5f) * 1.2f;
                const glm::vec2 c = d * along + side * off;
                const float w = 0.8f + 0.5f * R(70u + uint32_t(k)), l = 0.6f + 0.3f * R(80u + uint32_t(k));
                const glm::vec2 h = glm::abs(d) * l + glm::abs(side) * w;
                Mound(c.x, c.y, h.x, h.y, 0.25f + 0.6f * R(90u + uint32_t(k)), k % 2 == 0 ? ashlar : Or(m.rubbleCore, m.stone), k == 2 ? granite : ashlar);
            }
            const glm::vec2 b0 = d * (S + 1.0f) + side * 1.25f, b1 = d * (S + 9.0f) + side * 1.75f;
            float bLo = 0.0f, bHi = 0.0f;
            Range(std::min(b0.x, b1.x), std::min(b0.y, b1.y), std::max(b0.x, b1.x), std::max(b0.y, b1.y), bLo, bHi);
            Beam(b0.x, b0.y, b1.x, b1.y, 0.1875f, bLo - 0.125f, bHi + 0.25f, Or(m.charredWood, m.wood));
        }

        /// A wayside chime tower (setting.md 5.7): 4 log posts on stone footings, braces, a platform, a pyramid roof and an
        /// iron bell under it.
        void Builder::ChimeTower() {
            // The posts' outer faces (P + half) and inner faces lie on whole voxels from the middle at 0.1, 0.125 and 0.15 m:
            // the ring beams, the deck and the roof over them are then centred alike.
            const float P = 1.3125f, half = 0.1875f;
            float lo = 0.0f, hi = 0.0f;
            Range(-P - 0.5f, -P - 0.5f, P + 0.5f, P + 0.5f, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation, foot = hi + 0.375f;
            const float H = foot + 7.0f + 1.5f * R(1);
            const float deck = H - 2.25f;
            const uint8_t wood = m.wood, planks = m.planks;
            const uint8_t cover = R(2) < 0.5f ? Or(m.slate, m.planks) : m.planks;
            for (const float u : {-P, P})
                for (const float v : {-P, P}) {
                    Box(u - 0.375f, v - 0.375f, u + 0.375f, v + 0.375f, bottom, foot, m.stone);
                    Box(u - half, v - half, u + half, v + half, foot, H, wood);
                }
            // Ring beams over the footings, under the deck and at the top: each joins 2 posts.
            for (const float y : {foot + 2.5f, deck - 0.5f, H - 0.375f}) {
                for (const float u : {-P, P}) Box(u - half, -P - half, u + half, P + half, y, y + 0.375f, wood);
                for (const float v : {-P, P}) Box(-P - half, v - half, P + half, v + half, y, y + 0.375f, wood);
            }
            // Braces on the two sides from the lower ring to the one under the deck.
            for (const float u : {-P, P}) Beam(u, -P, u, P, 0.125f, foot + 2.75f, foot + 3.25f, wood, (deck - 0.5f) - (foot + 2.75f));
            Box(-P - half, -P - half, P + half, P + half, deck - 0.125f, deck + 0.125f, planks);
            // A rail on 3 sides of the deck (the front is open to the road).
            for (const float v : {-P, P}) Box(-P - half, v - 0.125f, P + half, v + 0.125f, deck + 0.875f, deck + 1.125f, wood);
            Box(-P - 0.125f, -P - half, -P + 0.125f, P + half, deck + 0.875f, deck + 1.125f, wood);
            // The roof sits on the top ring; the bell hangs from the roof's king post on a chain.
            Pyramid(0.0f, 0.0f, 2.0f, H - 0.25f, 0.9f, cover);
            Box(-0.0625f, -0.0625f, 0.0625f, 0.0625f, H - 1.25f, H - 0.125f, m.iron);
            Box(-0.3125f, -0.3125f, 0.3125f, 0.3125f, deck + 0.25f, H - 1.25f, m.iron);
        }

        /// A Ledgerwards waystone (setting.md 5.7): a granite slab on a plinth with an iron tally plate; sometimes under a
        /// small gable roof on two posts (a shrine).
        void Builder::Waystone() {
            const bool shrine = R(1) < 0.45f;
            const float pu = shrine ? 1.0f : 0.75f, pv = shrine ? 1.25f : 0.75f;
            float lo = 0.0f, hi = 0.0f;
            Range(-pu, -pv, pu, pv, lo, hi);
            m_Site.ground = lo;
            const uint8_t granite = Or(m.granite, m.stone);
            const float plinth = hi + 0.375f;
            Box(-pu, -pv, pu, pv, lo - kFoundation, plinth, granite);
            const float top = plinth + 1.8f + 0.6f * R(2);
            Box(-0.25f, -0.5f, 0.25f, 0.5f, plinth, top, granite);
            Box(-0.375f, -0.625f, 0.375f, 0.625f, top, top + 0.25f, granite);
            Box(0.25f, -0.25f, 0.375f, 0.25f, top - 0.9f, top - 0.4f, m.iron);
            if (shrine) {
                const float eave = top + 0.5f;
                for (const float v : {-1.0f, 1.0f}) Box(-0.125f, v - 0.125f, 0.125f, v + 0.125f, plinth, eave + 0.625f, m.wood);
                Box(-0.125f, -1.25f, 0.125f, 1.25f, eave + 0.25f, eave + 0.625f, m.wood);   // the ridge beam on the posts
                Gable(0.0f, 0.0f, 1.0f, 1.25f, eave, 0.8f, R(3) < 0.5f ? Or(m.slate, m.planks) : Or(m.thatch, m.planks));
            }
        }

        /// An open-backed hill-fort tower on a slope (setting.md 5.1 "Fort"), its front downhill, with stubs of the
        /// curtain wall on both sides and a timber floor on two joists; the tops ragged.
        void Builder::HillTower() {
            const float S = 2.75f + 0.5f * R(1), t = 1.25f;
            const float L = 3.0f + 2.0f * R(2);
            float lo = 0.0f, hi = 0.0f;
            Range(-S, -S - L, S, S + L, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation;
            const uint8_t granite = Or(m.granite, m.stoneDark), ashlar = Or(m.ashlar, m.stone);
            float tLo = 0.0f, tHi = 0.0f;
            Range(-S, -S, S, S, tLo, tHi);
            const float joist = tHi + 2.5f;
            const auto localTop = [&](float u0, float v0, float u1, float v1) {
                float a = 0.0f, b = 0.0f;
                Range(u0, v0, u1, v1, a, b);
                return b;
            };
            const float base = 3.5f + 3.0f * R(3);
            // The front, then the 2 sides back to the open back; side pieces stay over the joists they carry.
            Ruin(S - t, -S, S, S, bottom, tLo + 1.5f, ashlar, 0.0f, 0.0f, [&](float v, int k) {
                return localTop(S - t, v - 0.5f, S, v + 0.5f) + base * (0.7f + 0.3f * R(100u + uint32_t(k)));
            });
            for (const float side : {-1.0f, 1.0f}) {
                const float v0 = side < 0.0f ? -S : S - t, v1 = side < 0.0f ? -S + t : S;
                Ruin(-S, v0, S - t, v1, bottom, tLo + 1.5f, ashlar, 0.0f, 0.0f, [&](float u, int k) {
                    const float h = localTop(u - 0.5f, v0, u + 0.5f, v1) + base * (0.55f + 0.45f * R(200u + uint32_t(k) + (side > 0.0f ? 50u : 0u)));
                    return std::max(h, joist + 0.75f);
                });
                // The curtain stub, along the contour, its end lower.
                const float c0 = side < 0.0f ? -S - L : S, c1 = side < 0.0f ? -S : S + L;
                Ruin(-0.5f, c0, 0.5f, c1, bottom, tLo + 1.5f, m.stone, 0.0f, 0.0f, [&](float v, int k) {
                    const float out = std::abs(v) - S;
                    return localTop(-0.5f, v - 0.5f, 0.5f, v + 0.5f) + (1.5f + 2.0f * R(300u + uint32_t(k))) * (1.0f - 0.5f * out / L);
                });
                Box(S - t, v0, S, v1, bottom, tLo + base * 0.6f, granite);   // a quoin at each front corner
            }
            for (const float u : {-S + 0.75f, 0.5f}) Box(u - 0.1875f, -S + t - 0.25f, u + 0.1875f, S - t + 0.25f, joist, joist + 0.375f, m.wood);
            Box(-S + 0.5f, -S + t, 0.75f, 0.25f, joist + 0.375f, joist + 0.5f, m.planks);
        }

        /// A breached border wall (setting.md 7, the Border Centuries): faces of stone over a rubble core, stepping with
        /// the ground, a slumped breach and rubble mounds on both sides of it.
        void Builder::WallRun() {
            const float B = 5.0f + 3.0f * R(1), t = 1.0f + 0.25f * R(2);
            float lo = 0.0f, hi = 0.0f;
            Range(-0.5f * t, -B, 0.5f * t, B, lo, hi);
            m_Site.ground = lo;
            const float breach = (R(3) - 0.5f) * B, width = 2.5f + 1.5f * R(4);
            const float face = 0.375f;
            const uint8_t core = Or(m.rubbleCore, m.stone);
            const int pieces = Pieces(2.0f * B, kPiece);
            for (int k = 0; k < pieces; ++k) {
                float v0 = 0.0f, v1 = 0.0f;
                PieceAt(-B, B, kPiece, k, v0, v1);
                const float v = 0.5f * (v0 + v1);
                float a = 0.0f, b = 0.0f;
                Range(-0.5f * t, v0, 0.5f * t, v1, a, b);
                const bool broken = std::abs(v - breach) < 0.5f * width;
                const float end = std::min(1.0f, (B - std::abs(v)) / 2.0f);   // the run's ends fall away
                const float h = broken ? 0.25f + 0.55f * R(10u + uint32_t(k)) : (1.0f + (1.5f + 1.2f * R(20u + uint32_t(k))) * end);
                const float coreTop = b + h, faceTop = broken ? coreTop - 0.25f : coreTop;
                Box(-0.5f * t, v0, -0.5f * t + face, v1, lo - kFoundation, faceTop, m.stone);
                Box(0.5f * t - face, v0, 0.5f * t, v1, lo - kFoundation, faceTop, m.stone);
                Box(-0.5f * t + face, v0, 0.5f * t - face, v1, lo - kFoundation, coreTop, core);
                if (!broken && h > 2.0f) Box(-0.5f * t, v0, 0.5f * t, v1, coreTop, coreTop + 0.125f, Or(m.moss, m.grass));
            }
            for (const float side : {-1.0f, 1.0f}) {
                Mound(side * (0.5f * t + 1.0f), breach, 1.0f, 0.5f * width, 0.35f + 0.4f * R(side > 0.0f ? 30u : 31u), core, m.stone);
            }
        }

        /// A roadside well (setting.md 5.7): a stone curb round a lined shaft with water at its foot, 2 posts, a crossbeam,
        /// a rope and bucket, and a small gable roof.
        void Builder::Well() {
            const float O = 1.0f, t = 0.375f, I = O - t;
            float lo = 0.0f, hi = 0.0f;
            Range(-O, -O, O, O, lo, hi);
            m_Site.ground = lo;
            const float curb = hi + 0.875f, shaft = lo - 4.0f;
            Box(-I, -I, I, I, shaft + 1.0f, curb + 4.0f, 0);
            Box(-I, -I, I, I, shaft, shaft + 0.5f, m.stone);
            Box(-I, -I, I, I, shaft + 0.5f, shaft + 1.0f, m.water);
            Box(-O, -O, O, -I, shaft, curb, m.stone);
            Box(-O, I, O, O, shaft, curb, m.stone);
            Box(-O, -I, -I, I, shaft, curb, m.stone);
            Box(I, -I, O, I, shaft, curb, m.stone);
            const float T = curb + 1.75f, mid = 0.5f * (I + O);
            for (const float v : {-mid, mid}) Box(-0.125f, v - 0.125f, 0.125f, v + 0.125f, curb, T, m.wood);
            Box(-0.125f, -O, 0.125f, O, T - 0.25f, T + 0.5f, m.wood);
            Gable(0.0f, 0.0f, 1.0f, 1.25f, T - 0.125f, 0.7f, R(1) < 0.5f ? Or(m.thatch, m.planks) : m.planks);
            Box(-0.0625f, -0.0625f, 0.0625f, 0.0625f, T - 1.25f, T - 0.25f, m.wood);
            Box(-0.25f, -0.25f, 0.25f, 0.25f, T - 1.625f, T - 1.25f, m.planks);
        }

        /// A roofless hall of the Unmaking (setting.md 5.1 "Ruin": stone ground floors without their upper storeys): its
        /// long side along u, the door in the tall front gable (u = +A), ragged side and back walls, one back corner slumped
        /// into a rubble mound outside, a granite tally block at the back, and 3 grave slabs beside it.
        void Builder::RuinedHall() {
            const float t = 0.75f, A = 4.5f + 0.5f * R(1), B = 3.0f;
            float lo = 0.0f, hi = 0.0f;
            Range(-A, -B - 1.5f, A + 1.0f, B + 1.5f, lo, hi);   // and 1 m in front: the sill is never over the ground at the door
            m_Site.ground = lo;
            const float bottom = lo - kFoundation, floor = lo;
            const uint8_t ashlar = Or(m.ashlar, m.stone), granite = Or(m.granite, m.stoneDark);
            Box(-A + t, -B + t, A - t, B - t, floor, hi + 12.0f, 0);
            Box(-A + t, -B + t, A - t, B - t, floor - 0.5f, floor, Or(m.gravel, m.stone));
            const float base = (hi - floor) + 3.5f + 2.0f * R(2);
            const float side = R(3) < 0.5f ? -1.0f : 1.0f;   // the side whose back corner fell
            const auto local = [&](float u, float v) { return std::max(floor, G(u, v)); };
            // The front: a gable that rises to the middle, the door's pieces left out, a lintel over the door that rests on the
            // pieces either side (each stands at least 2.8 m over the floor).
            float doorLo = 1.0e30f, doorHi = -1.0e30f;
            Ruin(A - t, -B, A, B, bottom, floor + 0.5f, ashlar, 0.0f, 0.0f, [&](float v, int k) {
                if (std::abs(v) < 0.75f) {
                    float p0 = 0.0f, p1 = 0.0f;
                    PieceAt(-B, B, kPiece, k, p0, p1);
                    doorLo = std::min(doorLo, p0);
                    doorHi = std::max(doorHi, p1);
                    return bottom;
                }
                return local(A, v) + base * (0.8f + 0.2f * R(100u + uint32_t(k))) + 2.5f * (1.0f - std::abs(v) / B);
            });
            Box(A - t, doorLo - 0.5f, A, doorHi + 0.5f, floor + 2.25f, floor + 2.75f, granite);
            Door(A - 0.5f * t, 0.5f * (doorLo + doorHi), 0.5f * (doorHi - doorLo), 0.5f * t, floor, floor + 2.25f);
            Ruin(-A, -B, -A + t, B, bottom, floor + 0.5f, ashlar, 0.0f, 0.0f, [&](float v, int k) {
                const float slump = v * side > B - 2.5f ? 0.25f : 1.0f;
                return local(-A, v) + base * slump * (0.5f + 0.4f * R(200u + uint32_t(k)));
            });
            for (const float s : {-1.0f, 1.0f}) {
                const float v0 = s < 0.0f ? -B : B - t, v1 = s < 0.0f ? -B + t : B;
                Ruin(-A + t, v0, A - t, v1, bottom, floor + 0.5f, ashlar, 0.0f, 0.0f, [&](float u, int k) {
                    const float slump = s == side && u < -A + 2.5f ? 0.25f : 1.0f;
                    return local(u, s * B) + base * slump * (0.4f + 0.5f * R(300u + uint32_t(k) + (s > 0.0f ? 50u : 0u)));
                });
            }
            // The tally block against the back wall, its top slab, and the fallen corner's mound outside the back wall.
            Box(-A + t, -1.0f, -A + t + 1.0f, 1.0f, floor, floor + 1.0f, granite);
            Box(-A + t, -1.125f, -A + t + 1.25f, 1.125f, floor + 1.0f, floor + 1.25f, granite);
            Mound(-A - 1.25f, side * (B - 1.25f), 1.0f, 1.25f, 0.6f, Or(m.rubbleCore, m.stone), ashlar);
            // Grave slabs on the side away from the mound.
            for (int g = 0; g < 3; ++g) {
                const float u = -2.0f + 2.0f * float(g), v = -side * (B + 1.25f);
                float a = 0.0f, b = 0.0f;
                Range(u - 0.375f, v - 0.125f, u + 0.375f, v + 0.125f, a, b);
                Box(u - 0.375f, v - 0.125f, u + 0.375f, v + 0.125f, a - 0.75f, b + 0.625f + 0.375f * R(400u + uint32_t(g)), granite);
            }
        }

        /// A woodcutter's camp (setting.md 5.7, the timber highland): a gable-roofed shelter on 4 posts and 2 eave plates
        /// at the back, a log pile, a chopping block with an axe, a fire ring and a felled trunk at the front.
        void Builder::WoodcutterCamp() {
            float lo = 0.0f, hi = 0.0f;
            Range(-3.5f, -3.5f, 3.5f, 3.75f, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation;
            const float cu = -2.0f;
            float sLo = 0.0f, sHi = 0.0f;
            Range(cu - 1.5f, -1.75f, cu + 1.5f, 1.75f, sLo, sHi);
            const float eave = sHi + 2.0f;
            for (const float u : {cu - 1.25f, cu + 1.25f}) {
                for (const float v : {-1.5f, 1.5f}) Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, bottom, eave, m.wood);
                Box(u - 0.125f, -1.75f, u + 0.125f, 1.75f, eave, eave + 0.25f, m.wood);
                // Knee braces from the posts up to the plate (settlements.md "Relief").
                Beam(u, -1.375f, u, -0.75f, 0.125f, eave - 0.5f, eave - 0.25f, m.wood, 0.375f);
                Beam(u, 1.375f, u, 0.75f, 0.125f, eave - 0.5f, eave - 0.25f, m.wood, 0.375f);
            }
            Gable(cu, 0.0f, 1.625f, 1.75f, eave + 0.25f, 0.8f, R(1) < 0.5f ? Or(m.thatch, m.planks) : m.planks);
            // A bedroll under the roof.
            Box(cu - 0.75f, -1.0f, cu + 0.5f, 0.0f, sLo - 0.25f, sHi + 0.25f, Or(m.thatch, m.planks));
            // The log pile: a stack on its own base, 3 logs on top.
            {
                float a = 0.0f, b = 0.0f;
                Range(0.5f, -3.25f, 2.5f, -1.25f, a, b);
                const float top = b + 0.75f;
                Box(0.5f, -3.25f, 2.5f, -1.25f, bottom, top, m.wood);
                for (int k = 0; k < 3; ++k) Box(0.5f + 0.75f * float(k), -3.25f, 1.0f + 0.75f * float(k), -1.25f, top, top + 0.5f, m.wood);
            }
            // The chopping block and the axe in it.
            {
                float a = 0.0f, b = 0.0f;
                Range(2.5f, 0.75f, 3.25f, 1.5f, a, b);
                const float top = b + 0.625f;
                Box(2.5f, 0.75f, 3.25f, 1.5f, bottom, top, m.wood);
                Box(2.75f, 1.0f, 2.875f, 1.25f, top, top + 0.125f, m.iron);
            }
            // The fire ring: a stone bed, 4 stones round the embers.
            {
                const float fu = 0.5f, fv = 2.0f;
                float a = 0.0f, b = 0.0f;
                Range(fu - 0.625f, fv - 0.625f, fu + 0.625f, fv + 0.625f, a, b);
                const float bed = b;
                Box(fu - 0.625f, fv - 0.625f, fu + 0.625f, fv + 0.625f, bottom, bed, m.stone);
                Box(fu - 0.625f, fv - 0.625f, fu + 0.625f, fv - 0.375f, bed, bed + 0.375f, m.stone);
                Box(fu - 0.625f, fv + 0.375f, fu + 0.625f, fv + 0.625f, bed, bed + 0.375f, m.stone);
                Box(fu - 0.625f, fv - 0.375f, fu - 0.375f, fv + 0.375f, bed, bed + 0.375f, m.stone);
                Box(fu + 0.375f, fv - 0.375f, fu + 0.625f, fv + 0.375f, bed, bed + 0.375f, m.stone);
                Box(fu - 0.375f, fv - 0.375f, fu + 0.375f, fv + 0.375f, bed, bed + 0.125f, Or(m.torch, m.charredWood));
            }
            // A felled trunk lying along u.
            {
                float a = 0.0f, b = 0.0f;
                Range(-3.0f, 3.25f, 3.0f, 3.5f, a, b);
                Box(-3.0f, 3.125f, 3.0f, 3.625f, a - 0.25f, b + 0.375f, m.wood);
            }
        }

        /// A shepherd's hut (setting.md 5.7): a stone hut with a thatched gable roof and a door to the front, its bed inside,
        /// and a dry-stone sheep pen beside it with a gate in its front wall.
        void Builder::ShepherdHut() {
            float lo = 0.0f, hi = 0.0f;
            Range(-3.0f, -4.75f, 3.0f, 7.25f, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation;
            const float A = 2.0f, B = 2.25f, cv = -2.5f, t = 0.5f;
            float hLo = 0.0f, hHi = 0.0f;
            Range(-A, cv - B, A + 1.0f, cv + B, hLo, hHi);   // and 1 m in front of the door
            const float floor = hLo, eave = hHi + 2.25f;
            Box(-A + t, cv - B + t, A - t, cv + B - t, floor, hHi + 10.0f, 0);
            Box(-A + t, cv - B + t, A - t, cv + B - t, floor - 0.25f, floor, m.dirt);
            Box(A - t, cv - B, A, cv + B, bottom, eave, m.stone);
            Box(-A, cv - B, -A + t, cv + B, bottom, eave, m.stone);
            Box(-A + t, cv - B, A - t, cv - B + t, bottom, eave, m.stone);
            Box(-A + t, cv + B - t, A - t, cv + B, bottom, eave, m.stone);
            {
                // Relief: a plinth course over the highest ground, quoins, a door frame.
                const Faces F{A, B, cv};
                Course(F, bottom, hHi + 0.375f, Or(m.stoneDark, m.stone));
                Quoins(F, hHi + 0.375f, eave, Or(m.graniteQuoin, m.stoneDark));
                DoorFrame(F, cv - 0.5f, cv + 0.5f, floor, floor + 2.0f);
            }
            Door(A - 0.5f * t, cv, 0.5f, 0.5f * t, floor, floor + 2.0f);
            Gable(0.0f, cv, A + 0.375f, B, eave, 0.9f, R(1) < 0.7f ? Or(m.thatch, m.planks) : Or(m.slate, m.planks));
            Box(-A + t, cv - B + t, -A + t + 0.75f, cv - B + t + 1.75f, floor, floor + 0.375f, Or(m.thatch, m.planks));
            // The pen: dry-stone walls round [-3, 3] x [0.75, 7.25], each 1 m piece 0.875 m over its own ground; a 1.5 m gate
            // in the front wall.
            const float p0 = 0.75f, p1 = 7.25f, P = 3.0f, w = 0.5f;
            const auto penTop = [&](float u0, float v0, float u1, float v1) {
                float a = 0.0f, b = 0.0f;
                Range(u0, v0, u1, v1, a, b);
                return b + 0.875f;
            };
            const float gate = 0.5f * (p0 + p1);
            Ruin(P - w, p0, P, p1, bottom, bottom, m.stone, 0.0f, 0.0f, [&](float v, int) {
                return std::abs(v - gate) < 0.75f ? bottom : penTop(P - w, v - 0.5f, P, v + 0.5f);
            });
            Ruin(-P, p0, -P + w, p1, bottom, bottom, m.stone, 0.0f, 0.0f, [&](float v, int) { return penTop(-P, v - 0.5f, -P + w, v + 0.5f); });
            for (const float v0 : {p0, p1 - w})
                Ruin(-P + w, v0, P - w, v0 + w, bottom, bottom, m.stone, 0.0f, 0.0f, [&](float u, int) { return penTop(u - 0.5f, v0, u + 0.5f, v0 + w); });
        }

        /// A ring of Ledgerwards marker stones (setting.md 6.3: the order keeps the waystones of the ledger roads): 9 standing
        /// granite stones on a 4.5 m circle round a tally slab and its cap; 2 of them fallen and lying outward. No lintels: a
        /// plain ring, no real monument's form.
        void Builder::StoneRing() {
            float lo = 0.0f, hi = 0.0f;
            Range(-5.5f, -5.5f, 5.5f, 5.5f, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation;
            const uint8_t granite = Or(m.granite, m.stoneDark);
            const auto range = [&](float u0, float v0, float u1, float v1, float& a, float& b) { Range(u0, v0, u1, v1, a, b); };
            {
                float a = 0.0f, b = 0.0f;
                range(-0.75f, -0.5f, 0.75f, 0.5f, a, b);
                Box(-0.75f, -0.5f, 0.75f, 0.5f, bottom, b + 0.75f, granite);
                Box(-0.875f, -0.625f, 0.875f, 0.625f, b + 0.75f, b + 1.0f, granite);
            }
            // The stones' places: 40 degrees apart on the circle (a literal cos / sin table: no libm), snapped to whole
            // quarter metres, each square with its middle on a voxel plane.
            static constexpr float kCos[9] = {1.0f, 0.76604444f, 0.17364818f, -0.5f, -0.93969262f, -0.93969262f, -0.5f, 0.17364818f, 0.76604444f};
            static constexpr float kSin[9] = {0.0f, 0.64278761f, 0.98480775f, 0.8660254f, 0.34202014f, -0.34202014f, -0.8660254f, -0.98480775f, -0.64278761f};
            const int fallenA = int(Hash32(m_Hash + 11u) % 9u), fallenB = (fallenA + 3 + int(Hash32(m_Hash + 12u) % 3u)) % 9;
            for (int k = 0; k < 9; ++k) {
                const float u = std::floor(4.5f * kCos[k] * 4.0f + 0.5f) * 0.25f, v = std::floor(4.5f * kSin[k] * 4.0f + 0.5f) * 0.25f;
                if (k == fallenA || k == fallenB) {
                    // Lying outward along the nearer axis, 2 m long, half sunk.
                    const bool alongU = std::abs(kCos[k]) >= std::abs(kSin[k]);
                    const float su = alongU ? (kCos[k] > 0.0f ? 1.0f : -1.0f) : 0.0f, sv = alongU ? 0.0f : (kSin[k] > 0.0f ? 1.0f : -1.0f);
                    const float u0 = alongU ? (su > 0.0f ? u - 0.5f : u - 1.5f) : u - 0.375f, u1 = alongU ? (su > 0.0f ? u + 1.5f : u + 0.5f) : u + 0.375f;
                    const float v0 = alongU ? v - 0.375f : (sv > 0.0f ? v - 0.5f : v - 1.5f), v1 = alongU ? v + 0.375f : (sv > 0.0f ? v + 1.5f : v + 0.5f);
                    float a = 0.0f, b = 0.0f;
                    range(u0, v0, u1, v1, a, b);
                    Box(u0, v0, u1, v1, a - 0.25f, b + 0.5f, granite);
                    continue;
                }
                float a = 0.0f, b = 0.0f;
                range(u - 0.375f, v - 0.375f, u + 0.375f, v + 0.375f, a, b);
                Box(u - 0.375f, v - 0.375f, u + 0.375f, v + 0.375f, bottom, b + 1.75f + 1.0f * R(600u + uint32_t(k)), granite);
            }
        }

        /// A lived-in house (setting.md 5.1: framed houses on stone ground floors) in 3 sizes: small (5 x 6 m, one stone
        /// storey), middle (6 x 8 m) and large (7 x 10 m) with a timber upper storey of wattle and daub on a sill beam.
        void Builder::House() {
            const int size = int(Hash32(m_Hash + 21u) % 3u);
            const float A = size == 0 ? 2.5f : (size == 1 ? 3.0f : 3.5f), B = size == 0 ? 3.0f : (size == 1 ? 4.0f : 5.0f), t = 0.5f;
            const float floor = Pad(A, B, 1.5f), bottom = floor - kFoundation;
            const float stoneTop = floor + 2.75f, eave = size == 0 ? stoneTop : stoneTop + 2.5f;
            Box(-A + t, -B + t, A - t, B - t, floor - 0.25f, floor, m.planks);
            Walls(A, B, 0.0f, t, bottom, stoneTop, m.stone);
            if (size > 0) {
                // The upper storey: a sill beam on the stone walls, daub panels between corner posts, a top plate; the plank
                // floor rests on the stone walls.
                Box(-A + t, -B + t, A - t, B - t, stoneTop - 0.25f, stoneTop, m.planks);
                Walls(A, B, 0.0f, 0.375f, stoneTop, stoneTop + 0.25f, m.wood);
                const float d0 = stoneTop + 0.25f, d1 = eave - 0.25f;
                const uint8_t daub = Or(m.wattleDaub, m.planks);
                Box(A - 0.375f, -B + 0.375f, A, B - 0.375f, d0, d1, daub);
                Box(-A, -B + 0.375f, -A + 0.375f, B - 0.375f, d0, d1, daub);
                Box(-A + 0.375f, -B, A - 0.375f, -B + 0.375f, d0, d1, daub);
                Box(-A + 0.375f, B - 0.375f, A - 0.375f, B, d0, d1, daub);
                for (const float u : {-A, A - 0.375f})
                    for (const float v : {-B, B - 0.375f}) Box(u, v, u + 0.375f, v + 0.375f, d0, d1, m.wood);
                Walls(A, B, 0.0f, 0.375f, d1, eave, m.wood);
                for (const float v : {-0.5f * B, 0.5f * B}) Box(A - 0.375f, v - 0.375f, A, v + 0.375f, d0 + 0.75f, d0 + 1.5f, 0);
            }
            const float pitch = 0.9f;
            const float pick = R(1);
            const uint8_t cover = pick < 0.45f ? Or(m.thatch, m.planks) : (pick < 0.8f ? Or(m.roofTile, m.planks) : Or(m.slate, m.planks));
            Gable(0.0f, 0.0f, A + 0.375f, B, eave, pitch, cover);
            const float dv = size == 0 ? 0.0f : (R(2) < 0.5f ? -1.0f : 1.0f);
            // Relief (settlements.md "Relief"), varied by the plan's hash: a plinth course, quoins on most, frames round the
            // door and the windows, beam ends under the eaves; on the 2 larger sizes a jettied sill beam, posts, a rail,
            // braces and a top plate a voxel proud of the daub; ivy up the back or a side of some.
            {
                const Faces F{A, B, 0.0f};
                Course(F, bottom, floor + 0.5f, R(30) < 0.5f ? Or(m.stoneDark, m.stone) : Or(m.granite, m.stoneDark));
                if (R(31) < 0.7f) Quoins(F, floor + 0.5f, stoneTop, Or(m.graniteQuoin, m.stoneDark));
                for (const int face : {2, 3}) WindowFrame(F, face, -0.5f, 0.5f, floor + 1.0f, floor + 1.75f);
                DoorFrame(F, dv - 0.625f, dv + 0.625f, floor, floor + 2.25f);
                // Beam ends: over the upper storey's posts on the 2 larger sizes, else 1.25 m either side of the middle; a
                // quarter metre or more from the quoins and the door's frame.
                if (size == 0) {
                    for (const float v : {-1.25f, 1.25f}) BeamEnds(F, {v}, eave);
                }
                if (size > 0) {
                    const float d0 = stoneTop + 0.25f, d1 = eave - 0.25f;
                    Course(F, stoneTop, d0, m.wood);
                    Course(F, d1, eave, m.wood);
                    // Corner posts, proud of both faces.
                    for (const float su : {-1.0f, 1.0f})
                        for (const float sv : {-1.0f, 1.0f}) {
                            const float vEdge = sv * B, uEdge = su * A;
                            Proud(F, su > 0.0f ? 0 : 1, std::min(vEdge - sv * 0.375f, vEdge + sv * vs), std::max(vEdge - sv * 0.375f, vEdge + sv * vs), d0, d1, m.wood);
                            Proud(F, sv > 0.0f ? 2 : 3, std::min(uEdge, uEdge - su * 0.375f), std::max(uEdge, uEdge - su * 0.375f), d0, d1, m.wood);
                        }
                    // The front: a post either side of each window and one in the middle; sills under the windows.
                    for (const float v : {-0.5f * B, 0.5f * B}) {
                        Proud(F, 0, v - 0.625f, v - 0.375f, d0, d1, m.wood);
                        Proud(F, 0, v + 0.375f, v + 0.625f, d0, d1, m.wood);
                        Proud(F, 0, v - 0.375f, v + 0.375f, d0 + 0.625f, d0 + 0.75f, m.wood);
                    }
                    Proud(F, 0, -0.125f, 0.125f, d0, d1, m.wood);
                    for (const float v : {-0.5f * B - 0.5f, -0.5f * B + 0.5f, 0.0f, 0.5f * B - 0.5f, 0.5f * B + 0.5f})
                        Proud(F, 0, v - 0.125f, v + 0.125f, eave - 0.25f, eave, m.wood, 0.375f);
                    // The back: posts at the middle and the quarters, a rail, braces from the corners.
                    for (const float v : {-0.5f * B, 0.0f, 0.5f * B}) {
                        Proud(F, 1, v - 0.125f, v + 0.125f, d0, d1, m.wood);
                        Proud(F, 1, v - 0.125f, v + 0.125f, eave - 0.25f, eave, m.wood, 0.375f);
                    }
                    Proud(F, 1, -B + 0.375f, B - 0.375f, d0 + 1.0f, d0 + 1.125f, m.wood);
                    const bool rising = R(32) < 0.5f;
                    for (const float s : {-1.0f, 1.0f}) {
                        const float c = s * (B - 0.375f), q = s * (0.5f * B + 0.125f);
                        // Each brace runs a voxel into the sill beam and the top plate, so its ends meet them on whole voxels
                        // whatever the floor's height.
                        if (rising) Brace(F, 1, c, d0 - 0.125f, q, d1 - 0.125f);
                        else Brace(F, 1, q, d0 - 0.125f, c, d1 - 0.125f);
                    }
                    // The sides: a middle post, a rail and 2 braces down to it.
                    for (const int face : {2, 3}) {
                        Proud(F, face, -0.125f, 0.125f, d0, d1, m.wood);
                        Proud(F, face, -A + 0.375f, A - 0.375f, d0 + 1.0f, d0 + 1.125f, m.wood);
                        Brace(F, face, -A + 0.375f, d1 - 0.125f, -0.125f, d0 - 0.125f);
                        Brace(F, face, A - 0.375f, d1 - 0.125f, 0.125f, d0 - 0.125f);
                    }
                }
                // Ivy on some: up the back, or up one side clear of its window.
                const float pick = R(33);
                const float ivyTop = (size > 0 ? stoneTop : eave) - 0.5f;
                if (pick < 0.25f) Ivy(F, 1, -B + 1.0f, -0.5f, floor + 0.5f, ivyTop, 400u);
                else if (pick < 0.45f) Ivy(F, R(34) < 0.5f ? 2 : 3, -A + 1.0f, -1.0f, floor + 0.5f, ivyTop, 420u);
            }
            Door(A - 0.5f * t, dv, 0.625f, 0.5f * t, floor, floor + 2.25f);
            for (const float s : {-1.0f, 1.0f}) Box(-0.5f, s < 0.0f ? -B : B - t, 0.5f, s < 0.0f ? -B + t : B, floor + 1.0f, floor + 1.75f, 0);
            // Inside: a table and 2 stools, the hearth and its chimney against the back wall.
            Table(0.25f, -dv, 0.75f, 0.5f, floor, floor + 0.875f);
            for (const float v : {-dv - 1.125f, -dv + 0.75f}) Box(0.0f, v, 0.375f, v + 0.375f, floor, floor + 0.5f, m.planks);
            Hearth(-A + t, 0.0f, floor, eave + pitch * 1.25f + 1.0f, size > 0 ? -A + 0.375f : -A + t);
            // The walk: from the door path to the back corner on the side away from the table.
            const float sgn = dv >= 0.0f ? 1.0f : -1.0f;
            Walk(A + 1.0f, dv, floor, {{-A + t + 0.5f, sgn * (B - t - 0.5f)}});
            // Furniture (settlements.md "Furniture"): the bed along the side wall on the table's side, a chest at its foot,
            // a shelf over it on the back wall, a lantern high on the other side wall; 1 m before the door stays clear.
            const float bedWall = -sgn * (B - t);
            Bed(-A + t, bedWall, -sgn, floor);
            Chest(-A + t + 2.0f, sgn > 0.0f ? bedWall : bedWall - 0.5f, floor);
            Shelf(-A + t, sgn > 0.0f ? bedWall : bedWall - 0.875f, sgn > 0.0f ? bedWall + 0.875f : bedWall, floor + 1.5f);
            Lantern(-0.5f, sgn * (B - t), sgn, floor);
            // The dooryard (settlements.md "Fences and hay"): on the pad, a post-and-rail fence 1.25 m before the front with a
            // gate where the door path meets it, its sides back to posts clear of the eaves; a woodpile for the hearth behind
            // the back wall, clear of the eaves too (what stands under them would carry the roof off centre).
            const float yu = A + 1.25f;
            RailRun(yu, -B, yu + 0.25f, dv - 1.0f, 1.0f, PostStart | PostEnd | GateEnd, floor);
            RailRun(yu, dv + 1.0f, yu + 0.25f, B, 1.0f, PostStart | PostEnd | GateStart, floor);
            RailRun(A + 0.5f, -B, yu, -B + 0.25f, 1.0f, PostStart, floor);
            RailRun(A + 0.5f, B - 0.25f, yu, B, 1.0f, PostStart, floor);
            const float w0 = sgn > 0.0f ? 0.75f : -2.5f;
            Box(-A - 1.0f, w0, -A - 0.5f, w0 + 1.75f, floor, floor + 1.0f, m.wood);
            for (int k = 0; k < 3; ++k) Box(-A - 1.0f, w0 + 0.625f * float(k), -A - 0.5f, w0 + 0.625f * float(k) + 0.375f, floor + 1.0f, floor + 1.375f, m.wood);
        }

        /// A kitchen garden: a wattle fence round beds of plants, a gate gap at the front, a scarecrow.
        void Builder::Garden() {
            const float A = 3.0f, B = 4.0f, w = 0.25f;
            float lo = 0.0f, hi = 0.0f;
            Range(-A, -B, A, B, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation;
            const uint8_t wattle = Or(m.wattleDaub, m.wood);
            Fence(A - w, -B, A, -1.0f, 0.875f, wattle, [](float) { return false; });
            Fence(A - w, 1.0f, A, B, 0.875f, wattle, [](float) { return false; });
            Fence(-A, -B, -A + w, B, 0.875f, wattle, [](float) { return false; });
            for (const float v0 : {-B, B - w}) Fence(-A + w, v0, A - w, v0 + w, 0.875f, wattle, [](float) { return false; });
            // Stakes through the wattle every metre, a voxel proud of both faces and 0.25 m over the top (settlements.md
            // "Relief").
            const auto stake = [&](float u0, float v0, float u1, float v1) {
                float a = 0.0f, b = 0.0f;
                Range(u0 - 1.0f, v0 - 1.0f, u1 + 1.0f, v1 + 1.0f, a, b);
                Box(u0, v0, u1, v1, bottom, b + 0.875f + 0.25f, m.wood);
            };
            // On the joints between the fence's pieces, so each stake holds the ends of both.
            const auto joints = [&](float a0, float a1) {
                std::vector<float> out;
                for (int k = 1; k < Pieces(a1 - a0, kPiece); ++k) out.push_back(a0 + PieceStep(a1 - a0, kPiece) * float(k));
                return out;
            };
            for (const auto& run : {std::array<float, 2>{-B, -1.0f}, std::array<float, 2>{1.0f, B}})
                for (const float v : joints(run[0], run[1])) stake(A - w - vs, v - 0.125f, A + vs, v + 0.125f);
            for (const float v : joints(-B, B)) stake(-A - vs, v - 0.125f, -A + w + vs, v + 0.125f);
            for (const float u : joints(-A + w, A - w)) {
                stake(u - 0.125f, -B - vs, u + 0.125f, -B + w + vs);
                stake(u - 0.125f, B - w - vs, u + 0.125f, B + vs);
            }
            // The gate posts either side of the 1.5 m gap, where the path from the house meets the fence.
            for (const float v0 : {-1.0f, 0.75f}) {
                float a = 0.0f, b = 0.0f;
                Range(A - w, v0, A, v0 + 0.25f, a, b);
                Box(A - w, v0, A, v0 + 0.25f, bottom, b + 1.25f, m.wood);
            }
            // Beds of dug earth with rows of greens and flowers (plants: no collision).
            for (const float v0 : {-3.25f, 0.5f}) {
                float a = 0.0f, b = 0.0f;
                Range(-2.25f, v0, 1.75f, v0 + 2.75f, a, b);
                Box(-2.25f, v0, 1.75f, v0 + 2.75f, a - 0.5f, b + 0.25f, m.dirt);
                for (int k = 0; k < 4; ++k) {
                    const float u = -2.0f + 1.0f * float(k);
                    Box(u, v0 + 0.25f, u + 0.5f, v0 + 2.5f, b + 0.25f, b + 0.625f, k == 3 ? Or(m.flowerYellow, m.fern) : Or(m.fern, m.grass));
                }
            }
            // The scarecrow: a post, a short crossbar, a straw head.
            {
                float a = 0.0f, b = 0.0f;
                Range(2.125f, -0.125f, 2.375f, 0.125f, a, b);
                Box(2.125f, -0.125f, 2.375f, 0.125f, bottom, b + 1.75f, m.wood);
                Box(2.125f, -0.375f, 2.375f, 0.375f, b + 1.25f, b + 1.375f, m.wood);
                Box(2.0f, -0.25f, 2.5f, 0.25f, b + 1.75f, b + 2.25f, Or(m.thatch, m.planks));
            }
        }

        /// A field (settlements.md "New kinds"): 11 furrows of 1 m along v, each in pieces of about 2 m on their own ground,
        /// a row of crops on each; a low fence along the 2 ends at v = -B and v = +B.
        void Builder::Field() {
            const float A = 6.0f, B = 8.0f, w = 0.5f;
            float lo = 0.0f, hi = 0.0f;
            Range(-A, -B, A, B, lo, hi);
            m_Site.ground = lo;
            // A dry-stone wall round it with a gate of 2 m between piers in the front, where the way from the road or the
            // house meets it.
            StoneWall(A - w, -B, A, B, 0.75f, [](float v) { return std::abs(v) < 1.0f; });
            StoneWall(-A, -B, -A + w, B, 0.75f, [](float) { return false; });
            for (const float v0 : {-B, B - w}) StoneWall(-A + w, v0, A - w, v0 + w, 0.75f, [](float) { return false; });
            const float pick = R(1);
            if (pick < 0.4f) {
                // A mown hay meadow: 3 haystacks on the stubble.
                for (const glm::vec2 s : {glm::vec2(-2.5f, -4.0f), glm::vec2(1.5f, 0.5f), glm::vec2(-2.0f, 4.5f)}) Haystack(s.x, s.y, 1.25f, 2.5f);
                return;
            }
            const uint8_t crop = pick < 0.7f ? Or(m.reed, m.grass) : (pick < 0.88f ? Or(m.fern, m.grass) : Or(m.flowerYellow, m.grass));
            const float tall = crop == m.reed ? 0.75f : 0.5f;
            for (int row = 0; row < 11; ++row) {
                const float u0 = -5.5f + float(row);
                const int pieces = Pieces(2.0f * B - 1.0f, 2.0f);
                for (int k = 0; k < pieces; ++k) {
                    float v0 = 0.0f, v1 = 0.0f;
                    PieceAt(-B + 0.5f, B - 0.5f, 2.0f, k, v0, v1);
                    float a = 0.0f, b = 0.0f;
                    Range(u0, v0, u0 + 1.0f, v1, a, b);
                    Box(u0, v0, u0 + 1.0f, v1, a - 0.5f, b + 0.125f, m.dirt);
                    Box(u0 + 0.25f, v0, u0 + 0.75f, v1, b + 0.125f, b + 0.125f + tall, crop);
                }
            }
        }

        /// A pen (settlements.md "New kinds"): a wattle fence round 6 x 8 m with a gate gap at the front, a water trough
        /// inside against the back.
        void Builder::Pen() {
            const float A = 3.0f, B = 4.0f, w = 0.25f;
            float lo = 0.0f, hi = 0.0f;
            Range(-A, -B, A + 0.5f, B, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation;
            // Post and rail round it, a gate of 1.75 m in the front between taller posts.
            RailRun(A - w, -B, A, -0.875f, 1.0f, PostStart | PostEnd | GateEnd);
            RailRun(A - w, 0.875f, A, B, 1.0f, PostStart | PostEnd | GateStart);
            RailRun(-A, -B, -A + w, B, 1.0f, PostStart | PostEnd);
            for (const float v0 : {-B, B - w}) RailRun(-A + w, v0, A - w, v0 + w, 1.0f, PostStart | PostEnd);
            float a = 0.0f, b = 0.0f;
            Range(-A + w, -1.0f, -A + w + 0.75f, 1.0f, a, b);
            Box(-A + w, -1.0f, -A + w + 0.75f, 1.0f, bottom, b + 0.5f, m.wood);
            Box(-A + w + 0.125f, -0.875f, -A + w + 0.625f, 0.875f, b + 0.25f, b + 0.5f, m.water);
            // A heap of hay in the back corner for the beasts.
            Range(-A + w, B - w - 1.25f, -A + w + 1.0f, B - w, a, b);
            Box(-A + w, B - w - 1.25f, -A + w + 1.0f, B - w, a - 0.25f, b + 0.75f, Hay());
        }

        /// The village's longhouse, its inn: one long hall with 2 doors to the street, 2 hearths, a long table with benches
        /// and a sign on a post.
        void Builder::Longhouse() {
            const float A = 3.5f, B = 8.0f, t = 0.5f;
            const float floor = Pad(A, B), bottom = floor - kFoundation, eave = floor + 3.25f;
            Box(-A + t, -B + t, A - t, B - t, floor - 0.25f, floor, m.planks);
            Walls(A, B, 0.0f, t, bottom, eave, m.stone);
            const float pitch = 0.9f;
            Gable(0.0f, 0.0f, A + 0.375f, B, eave, pitch, R(1) < 0.6f ? Or(m.thatch, m.planks) : Or(m.roofTile, m.planks));
            {
                // Relief (settlements.md "Relief"): a plinth course, quoins, frames round the doors and the windows, beam ends
                // under the eaves, ivy up the back of some.
                const Faces F{A, B, 0.0f};
                Course(F, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
                Quoins(F, floor + 0.5f, eave, Or(m.graniteQuoin, m.stoneDark));
                for (const float v : {-4.0f, 4.0f}) DoorFrame(F, v - 0.625f, v + 0.625f, floor, floor + 2.25f);
                for (const float v : {-6.0f, -1.5f, 1.5f, 6.0f}) WindowFrame(F, 0, v - 0.5f, v + 0.5f, floor + 1.0f, floor + 1.75f);
                for (const float v : {-6.5f, -5.5f, -2.0f, 2.0f, 5.5f, 6.5f}) BeamEnds(F, {v}, eave);
                if (R(33) < 0.5f) Ivy(F, 1, -B + 1.0f, -2.5f, floor + 0.5f, eave - 0.5f, 440u);
            }
            for (const float v : {-4.0f, 4.0f}) Door(A - 0.5f * t, v, 0.625f, 0.5f * t, floor, floor + 2.25f);
            for (const float v : {-6.0f, -1.5f, 1.5f, 6.0f}) Box(A - t, v - 0.5f, A, v + 0.5f, floor + 1.0f, floor + 1.75f, 0);
            Table(0.0f, 0.0f, 0.5f, 4.0f, floor, floor + 0.875f);
            for (const float u : {-1.25f, 0.875f}) Box(u, -3.5f, u + 0.375f, 3.5f, floor, floor + 0.5f, m.planks);
            for (const float v : {-4.5f, 4.5f}) Hearth(-A + t, v, floor, eave + pitch * 1.25f + 1.0f, -A + t);
            Box(A + 0.5f, -0.125f, A + 0.75f, 0.125f, bottom, floor + 3.0f, m.wood);
            Box(A + 0.5f, -0.375f, A + 0.75f, 0.375f, floor + 2.0f, floor + 2.75f, m.planks);
            Walk(A + 1.0f, -4.0f, floor, {{-A + t + 0.75f, -B + t + 0.75f}, {-A + t + 0.75f, B - t - 0.75f}});
            // The inn's counter across one end with barrels behind it and a shelf over it, a lantern high on each end wall.
            Box(-1.5f, -B + t + 0.625f, 1.5f, -B + t + 1.125f, floor, floor + 1.0f, m.planks);
            for (const float u : {-1.25f, -0.375f, 0.5f}) Barrel(u, -B + t, floor);
            Box(-1.5f, -B + t, 1.5f, -B + t + 0.375f, floor + 1.625f, floor + 1.75f, m.planks);
            Lantern(1.5f, -B + t, -1.0f, floor);
            Lantern(0.0f, B - t, 1.0f, floor);
            for (const float v : {5.5f, 6.5f}) Crate(1.75f, v, floor);
        }

        /// The smithy: stone back and side walls, the front open under an eave plate on 2 posts, a forge with coals and a
        /// brick chimney, an anvil on a block, a water trough.
        void Builder::Smithy() {
            const float A = 3.0f, B = 3.5f, t = 0.5f;
            const float floor = Pad(A, B), bottom = floor - kFoundation, eave = floor + 3.0f;
            Box(-A + t, -B + t, A, B - t, floor - 0.25f, floor, m.dirt);
            Box(-A, -B, -A + t, B, bottom, eave, m.stone);
            Box(-A + t, -B, A, -B + t, bottom, eave, m.stone);
            Box(-A + t, B - t, A, B, bottom, eave, m.stone);
            Box(A - 0.25f, -B + t, A, B - t, eave - 0.25f, eave, m.wood);
            for (const float v : {-1.25f, 1.25f}) Box(A - 0.25f, v - 0.125f, A, v + 0.125f, bottom, eave - 0.25f, m.wood);
            {
                // Relief: a plinth course round the 3 stone walls, quoins, beam ends under the eaves, ivy up a side of some.
                const Faces F{A, B, 0.0f};
                Proud(F, 1, -B - vs, B + vs, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
                Proud(F, 2, -A, A, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
                Proud(F, 3, -A, A, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
                Quoins(F, floor + 0.5f, eave, Or(m.graniteQuoin, m.stoneDark));
                for (const float v : {-2.0f, 0.0f, 2.0f}) BeamEnds(F, {v}, eave);
                if (R(33) < 0.5f) Ivy(F, R(34) < 0.5f ? 2 : 3, -A + 1.0f, A - 1.25f, floor + 0.5f, eave - 0.5f, 460u);
            }
            const float pitch = 0.8f;
            Gable(0.0f, 0.0f, A + 0.375f, B, eave, pitch, R(1) < 0.5f ? Or(m.slate, m.planks) : m.planks);
            // The forge in the back corner, its coals, its chimney.
            Box(-A + t, -B + t, -A + t + 1.25f, -B + t + 1.5f, floor, floor + 0.875f, m.stone);
            Box(-A + t + 0.25f, -B + t + 0.25f, -A + t + 1.0f, -B + t + 1.25f, floor + 0.875f, floor + 1.0f, Or(m.torch, m.charredWood));
            Box(-A + t, -B + t, -A + t + 0.75f, -B + t + 0.75f, floor + 2.0f, eave + pitch * 1.25f + 1.0f, Or(m.brick, m.stone));
            Box(0.5f, -0.25f, 1.0f, 0.25f, floor, floor + 0.5f, m.wood);
            Box(0.375f, -0.125f, 1.125f, 0.125f, floor + 0.5f, floor + 0.75f, m.iron);
            Box(-1.0f, 2.0f, 0.0f, B - t, floor, floor + 0.625f, m.wood);
            Box(-0.875f, 2.125f, -0.125f, B - t - 0.125f, floor + 0.25f, floor + 0.625f, m.water);
            Walk(A + 0.5f, 0.0f, floor, {{-A + t + 0.75f, 1.0f}});
            // The forge's glow, a tool shelf high on the back wall, a barrel of quench water by the front.
            Light(-A + t + 0.625f, -B + t + 0.75f, floor + 1.25f, glm::vec3(1.0f, 0.45f, 0.15f), 5.0f, 7.0f);
            Shelf(-A + t, -0.5f, 1.0f, floor + 2.125f);
            Barrel(1.25f, 2.375f, floor);
        }

        /// A well round a lined shaft at (cu, cv) with its curb on `floor`: 2 posts, a crossbeam, a small roof.
        void Builder::WellAt(float cu, float cv, float floor) {
            const float O = 1.0f, t = 0.375f, I = O - t, curb = floor + 0.875f, shaft = floor - 4.0f;
            Box(cu - I, cv - I, cu + I, cv + I, shaft + 1.0f, floor, 0);
            Box(cu - I, cv - I, cu + I, cv + I, shaft, shaft + 0.5f, m.stone);
            Box(cu - I, cv - I, cu + I, cv + I, shaft + 0.5f, shaft + 1.0f, m.water);
            Box(cu - O, cv - O, cu + O, cv - I, shaft, curb, m.stone);
            Box(cu - O, cv + I, cu + O, cv + O, shaft, curb, m.stone);
            Box(cu - O, cv - I, cu - I, cv + I, shaft, curb, m.stone);
            Box(cu + I, cv - I, cu + O, cv + I, shaft, curb, m.stone);
            const float T = curb + 1.75f, mid = 0.5f * (I + O);
            for (const float v : {-mid, mid}) Box(cu - 0.125f, cv + v - 0.125f, cu + 0.125f, cv + v + 0.125f, curb, T, m.wood);
            Box(cu - 0.125f, cv - O, cu + 0.125f, cv + O, T - 0.25f, T + 0.5f, m.wood);
            Gable(cu, cv, 1.0f, 1.25f, T - 0.125f, 0.7f, Or(m.slate, m.planks));
        }

        /// The village plaza and market (settlements.md "The town planner"): paving of 16 x 16 m cut level, its middle the spawn
        /// with nothing within 4 m of it; a well at (6.5, 6.5), 3 roofed stalls with counters along the back, crates and barrels.
        void Builder::Market() {
            const float S = 8.0f;
            float lo = 0.0f, hi = 0.0f;
            Range(-S, -S, S, S, lo, hi);
            m_Site.ground = lo;
            const float floor = lo, bottom = lo - kFoundation;
            Box(-S, -S, S, S, floor, hi + 10.0f, 0);
            Box(-S, -S, S, S, floor - 0.25f, floor, Or(m.gravel, m.stone));
            WellAt(6.5f, 6.5f, floor);
            for (const float cv : {-4.0f, 0.0f, 4.0f}) {
                const float cu = -6.5f, eave = floor + 2.25f;
                for (const float u : {cu - 1.0f, cu + 0.75f}) {
                    for (const float v : {cv - 1.25f, cv + 1.0f}) Box(u, v, u + 0.25f, v + 0.25f, bottom, eave, m.wood);
                    Box(u, cv - 1.375f, u + 0.25f, cv + 1.375f, eave, eave + 0.25f, m.wood);
                }
                // Knee braces from each post up to its plate (settlements.md "Relief").
                for (const float u : {cu - 1.0f, cu + 0.75f}) {
                    // Each runs a voxel into its plate, so the ends meet on whole voxels whatever the floor's height.
                    Beam(u + 0.125f, cv - 1.0f, u + 0.125f, cv - 0.5f, 0.125f, eave - 0.5f, eave - 0.25f, m.wood, 0.375f);
                    Beam(u + 0.125f, cv + 1.0f, u + 0.125f, cv + 0.5f, 0.125f, eave - 0.5f, eave - 0.25f, m.wood, 0.375f);
                }
                Gable(cu, cv, 1.375f, 1.375f, eave + 0.25f, 0.6f, R(10u + uint32_t(cv + 8.0f)) < 0.5f ? Or(m.thatch, m.planks) : m.planks);
                Box(cu + 0.5f, cv - 1.0f, cu + 0.75f, cv + 1.0f, floor, floor + 0.875f, m.planks);
                // The stall's stock behind its counter: a crate and a barrel side by side.
                Box(cu - 0.5f, cv - 0.75f, cu + 0.25f, cv, floor, floor + 0.75f, m.planks);
                Barrel(cu - 0.5f, cv, floor);
            }
            for (const float u : {2.5f, 3.5f}) Box(u, -7.5f, u + 0.75f, -6.75f, floor, floor + 0.75f, m.planks);
            Box(2.625f, -7.375f, 3.125f, -6.875f, floor + 0.75f, floor + 1.25f, m.planks);
            for (const float u : {-1.0f, 0.0f}) Box(u, 6.75f, u + 0.75f, 7.5f, floor, floor + 1.0f, Or(m.oakIron, m.wood));
        }

        /// A village gate on a road (u along the road): 2 posts beside it with a lintel over it, and palisades of
        /// sharpened logs either side along v.
        void Builder::VillageGate() {
            float lo = 0.0f, hi = 0.0f;
            Range(-0.25f, -9.0f, 0.25f, 9.0f, lo, hi);
            m_Site.ground = lo;
            const float bottom = lo - kFoundation;
            float pLo = 0.0f, pHi = 0.0f;
            Range(-0.25f, -3.0f, 0.25f, 3.0f, pLo, pHi);
            const float top = pHi + 4.0f;
            for (const float v : {-3.0f, 2.5f}) Box(-0.25f, v, 0.25f, v + 0.5f, bottom, top, m.wood);
            Box(-0.25f, -3.0f, 0.25f, 3.0f, top, top + 0.375f, m.wood);
            for (const float v : {-3.0f, 2.5f}) Box(-0.125f, v + 0.125f, 0.125f, v + 0.375f, top + 0.375f, top + 0.625f, Or(m.torch, m.wood));
            for (const float s : {-1.0f, 1.0f})
                for (int k = 0; k < 12; ++k) {
                    const float v0 = s > 0.0f ? 3.0f + 0.5f * float(k) : -3.5f - 0.5f * float(k), v1 = v0 + 0.5f;
                    float a = 0.0f, b = 0.0f;
                    Range(-0.25f, v0, 0.25f, v1, a, b);
                    const float h = b + 2.5f + ((k & 1) ? 0.5f : 0.0f);
                    Box(-0.25f, v0, 0.25f, v1, bottom, h, m.wood);
                    // A sharpened tip: the middle of the log's thickness, its whole width (a taller neighbour meets it face to face).
                    Box(-0.125f, v0, 0.125f, v1, h, h + 0.375f, m.wood);
                }
        }

        /// A barn (settlements.md "More structure types"): a stone plinth under plank walls, a wide door to the yard, a
        /// gable roof, hay stacked at the back.
        void Builder::Barn() {
            const float A = 3.5f, B = 5.0f, t = 0.5f;
            const float floor = Pad(A, B), bottom = floor - kFoundation, plinth = floor + 1.0f, eave = floor + 4.0f;
            Box(-A + t, -B + t, A - t, B - t, floor - 0.25f, floor, m.dirt);
            Walls(A, B, 0.0f, t, bottom, plinth, m.stone);
            Walls(A, B, 0.0f, 0.25f, plinth, eave, m.planks);
            {
                // Relief: a plinth course, battens over the planks' joints, corner posts and a top plate a voxel proud, a
                // frame round the wide door, beam ends under the eaves.
                const Faces F{A, B, 0.0f};
                Course(F, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
                Course(F, eave - 0.25f, eave, m.wood);
                for (const float su : {-1.0f, 1.0f})
                    for (const float sv : {-1.0f, 1.0f}) {
                        const float vEdge = sv * B, uEdge = su * A;
                        Proud(F, su > 0.0f ? 0 : 1, std::min(vEdge - sv * 0.375f, vEdge + sv * vs), std::max(vEdge - sv * 0.375f, vEdge + sv * vs), plinth, eave - 0.25f, m.wood);
                        Proud(F, sv > 0.0f ? 2 : 3, std::min(uEdge, uEdge - su * 0.375f), std::max(uEdge, uEdge - su * 0.375f), plinth, eave - 0.25f, m.wood);
                    }
                for (float a = -B + 0.875f; a < B - 0.875f; a += 0.75f) {
                    if (std::abs(a + 0.125f) >= 2.0f) Proud(F, 0, a, a + 0.25f, plinth, eave - 0.25f, m.wood);
                    Proud(F, 1, a, a + 0.25f, plinth, eave - 0.25f, m.wood);
                }
                for (float a = -A + 0.875f; a < A - 0.875f; a += 0.75f)
                    for (const int face : {2, 3}) Proud(F, face, a, a + 0.25f, plinth, eave - 0.25f, m.wood);
                DoorFrame(F, -1.25f, 1.25f, floor, floor + 3.0f);
                for (const float v : {-4.125f, -3.375f, 2.625f, 3.375f}) Proud(F, 0, v, v + 0.25f, eave - 0.25f, eave, m.wood, 0.375f);
                for (const float v : {-4.125f, -3.375f, 2.625f, 3.375f}) Proud(F, 1, v, v + 0.25f, eave - 0.25f, eave, m.wood, 0.375f);
            }
            Gable(0.0f, 0.0f, A + 0.375f, B, eave, 0.9f, R(1) < 0.6f ? Or(m.thatch, m.planks) : m.planks);
            Door(A - 0.25f, 0.0f, 1.25f, 0.25f, floor, floor + 3.0f);
            const uint8_t hay = Hay();
            Box(-A + t, -B + t, -A + t + 1.5f, -B + t + 3.0f, floor, floor + 1.5f, hay);
            Box(-A + t, -B + t, -A + t + 1.0f, -B + t + 2.0f, floor + 1.5f, floor + 2.375f, hay);
            Barrel(A - t - 0.625f, B - t - 0.625f, floor);
            Walk(A + 1.0f, 0.0f, floor, {{-A + t + 0.5f, B - t - 0.5f}});
            // The hay loft (settlements.md "Fences and hay"): a plank deck over the back half between the plank walls, its front
            // edge on a beam and 2 posts, 2.375 m over the floor so a walk passes under it; bales in 2 layers along its back.
            const float deck = floor + 2.375f, inner = A - 0.25f, side = B - 0.25f;
            Box(-inner, -side, -0.5f, side, deck, deck + 0.125f, m.planks);
            Box(-0.75f, -side, -0.5f, side, deck - 0.25f, deck, m.wood);
            for (const float v : {-2.125f, 1.875f}) Box(-0.75f, v, -0.5f, v + 0.25f, floor, deck - 0.25f, m.wood);
            for (const float s : {-1.0f, 1.0f}) {
                for (int k = 0; k < 5; ++k) {
                    const float v0 = s < 0.0f ? -side + 0.75f * float(k) : side - 0.5f - 0.75f * float(k);
                    Bale(-inner, v0, deck + 0.125f, true);
                }
                for (int k = 0; k < 4; ++k) {
                    const float v0 = s < 0.0f ? -side + 0.375f + 0.75f * float(k) : side - 0.875f - 0.75f * float(k);
                    Bale(-inner, v0, deck + 0.625f, true);
                }
            }
            // A hay cart inside by the door: a plank bed on 2 wheels and 2 legs, side boards, a load of hay.
            const float c0 = 0.0f, c1 = 2.0f, cv0 = B - t - 1.875f, cv1 = cv0 + 1.25f;
            Box(c0, cv0, c1, cv1, floor + 0.5f, floor + 0.625f, m.planks);
            for (const float u : {c0, c1 - 0.25f}) Box(u, cv0 + 0.5f, u + 0.25f, cv0 + 0.75f, floor, floor + 0.5f, m.wood);
            Box(0.625f, cv0 - 0.125f, 1.375f, cv0, floor, floor + 0.75f, m.wood);
            Box(0.625f, cv1, 1.375f, cv1 + 0.125f, floor, floor + 0.75f, m.wood);
            for (const float v : {cv0, cv1 - 0.125f}) Box(c0, v, c1, v + 0.125f, floor + 0.625f, floor + 1.0f, m.planks);
            Box(c0, cv0 + 0.125f, c1, cv1 - 0.125f, floor + 0.625f, floor + 1.5f, hay);
            // Bales stacked against the outside of a side wall, on the pad.
            for (int k = 0; k < 3; ++k) Bale(-2.75f + 1.25f * float(k), B, floor, true);
            for (int k = 0; k < 2; ++k) Bale(-2.125f + 1.25f * float(k), B, floor + 0.5f, true);
        }

        /// The Ledgerwards' chapter house (settlements.md "More structure types"; setting.md 4.2: no real sacred forms): a
        /// stone hall with a door in its long front, a granite tally block at the back, benches, 2 lanterns, and a stone
        /// chime tower at one front corner with an open belfry, a pyramid roof and an iron bell.
        void Builder::Chapel() {
            const float A = 3.0f, B = 4.5f, t = 0.5f;
            const float floor = Pad(A, B), bottom = floor - kFoundation, eave = floor + 4.0f;
            const uint8_t granite = Or(m.granite, m.stoneDark);
            {
                // The tower's yard, cut down to the floor like the pad.
                float lo = 0.0f, hi = 0.0f;
                Range(A - 3.0f, -B - 3.5f, A + 1.0f, -B - 1.0f, lo, hi);
                Box(A - 3.0f, -B - 3.5f, A + 1.0f, -B - 1.0f, floor, hi + 14.0f, 0);
            }
            Box(-A + t, -B + t, A - t, B - t, floor - 0.25f, floor, Or(m.gravel, m.stone));
            Walls(A, B, 0.0f, t, bottom, eave, Or(m.ashlar, m.stone));
            {
                // Relief: a granite plinth course, quoins, a corbel course under the eaves, frames round the door and the
                // tall windows; the tower's own plinth and quoins.
                const Faces F{A, B, 0.0f};
                Course(F, bottom, floor + 0.5f, granite);
                Quoins(F, floor + 0.5f, eave - 0.25f, Or(m.graniteQuoin, granite));
                Course(F, eave - 0.25f, eave, granite);
                DoorFrame(F, -0.625f, 0.625f, floor, floor + 2.5f);
                for (const float v : {-2.5f, 2.5f}) WindowFrame(F, 0, v - 0.375f, v + 0.375f, floor + 1.25f, floor + 2.75f);
                const Faces T{1.0f, 0.75f, -B - 1.75f, A - 1.0f};
                Course(T, bottom, floor + 0.5f, granite);
                Quoins(T, floor + 0.5f, eave + 1.5f, Or(m.graniteQuoin, granite));
            }
            Gable(0.0f, 0.0f, A + 0.375f, B, eave, 0.9f, Or(m.slate, m.planks));
            Door(A - 0.5f * t, 0.0f, 0.625f, 0.5f * t, floor, floor + 2.5f);
            for (const float v : {-2.5f, 2.5f}) Box(A - t, v - 0.375f, A, v + 0.375f, floor + 1.25f, floor + 2.75f, 0);
            // The tally block and its slab against the back wall, 2 rows of benches with an aisle to it.
            Box(-A + t, -0.75f, -A + t + 0.75f, 0.75f, floor, floor + 1.0f, granite);
            Box(-A + t, -1.0f, -A + t + 1.0f, 1.0f, floor + 1.0f, floor + 1.25f, granite);
            for (const float u : {-0.75f, 0.75f})
                for (const float s : {-1.0f, 1.0f}) Box(u, s < 0.0f ? -B + t + 0.5f : 0.75f, u + 0.375f, s < 0.0f ? -0.75f : B - t - 0.5f, floor, floor + 0.5f, m.planks);
            Lantern(-1.0f, -B + t, -1.0f, floor, 2.5f);
            Lantern(-1.0f, B - t, 1.0f, floor, 2.5f);
            // The chime tower 1 m off the front corner (v < 0): stone to 2 m over the eave, then 4 posts, a pyramid roof.
            const float T = eave + 2.0f, top = T + 2.0f;
            const float c1 = -B - 1.0f, c0 = c1 - 1.5f;   // the tower's faces along v
            Box(A - 2.0f, c0, A, c1, bottom, T, Or(m.ashlar, m.stone));
            for (const float u : {A - 2.0f, A - 0.25f})
                for (const float v : {c0, c1 - 0.25f}) Box(u, v, u + 0.25f, v + 0.25f, T, top, m.wood);
            Box(A - 2.0f, c0, A, c1, top, top + 0.25f, m.wood);
            Pyramid(A - 1.0f, c0 + 0.75f, 1.0f, top + 0.125f, 1.0f, Or(m.slate, m.planks));
            Box(A - 1.25f, c0 + 0.5f, A - 0.75f, c0 + 1.0f, T + 0.75f, top, m.iron);
            Walk(A + 1.0f, 0.0f, floor, {{-A + t + 1.25f, B - t - 0.5f}, {-A + t + 1.25f, -B + t + 0.5f}});
        }

        /// The goblins' dungeon (land.md "The goblin dungeon ([land-7c])"). The frame's middle is the guard room's (the cave's
        /// chamber on the map), +u into the hill. On the map the cave's own tunnel is the way in, with a palisade and 2 totems
        /// at its mouth, and a stone fill raises the guard room's floor to the tunnel's floor at the chamber. Off the map (a
        /// bench preset) the rooms are dug under the ground and a ramp of 1 in 2.5 climbs 19.5 m behind the guard room to the
        /// surface, where the palisade and the totems stand. Every room is a carved cell on a stone floor; the rock is the
        /// terrain's, and where a cell meets open air its floor reaches 1.5 m under the lowest ground of its footprint.
        void Builder::GoblinDungeon() {
            const LandCave& cave = m_Map.cave;
            const glm::vec2 chamber = m_Land.origin + glm::vec2(cave.x[1], cave.z[1]);
            const glm::vec2 offset = m_Site.at - chamber;
            const bool inCave = cave.placed && offset.x * offset.x + offset.y * offset.y < 1.0f;
            const auto snap = [&](float y) { return std::floor(y / vs + 0.5f) * vs; };
            constexpr float kBack = -4.5f, kRamp = 19.5f, kGrade = 2.5f, kTunnel = 2.75f;
            const float F = inCave ? snap(cave.y[1] - 0.55f * cave.radius) : snap(G(kBack - kRamp, 0.0f) - kRamp / kGrade);
            m_Site.ground = F;

            // The cells: the rooms and the tunnels between them, 2.5 m wide and 2.75 m high, all on one floor.
            Cell(-4.5f, -4.5f, 4.5f, 4.5f, F, 3.5f);       // the guard room (the chamber)
            Cell(4.5f, -1.25f, 8.5f, 1.25f, F, kTunnel);
            Cell(8.5f, -4.0f, 16.5f, 4.0f, F, 3.5f);       // the pit room
            Cell(16.5f, -1.25f, 20.5f, 1.25f, F, kTunnel);
            Cell(20.5f, -5.0f, 31.5f, 5.0f, F, 5.0f);      // the boss hall
            Cell(-1.25f, -8.5f, 1.25f, -4.5f, F, kTunnel);
            Cell(-3.0f, -14.5f, 3.0f, -8.5f, F, 3.0f);     // the store
            Cell(-1.25f, 4.5f, 1.25f, 8.5f, F, kTunnel);
            Cell(-3.5f, 8.5f, 3.5f, 15.5f, F, 3.0f);       // the sleeping den
            Cell(14.0f, 4.0f, 16.5f, 8.0f, F, kTunnel);
            Cell(11.5f, 8.0f, 17.5f, 14.0f, F, 3.75f);     // the shaman room

            // The way in.
            glm::vec2 start(0.0f);
            if (inCave) {
                // The palisade 2 m outside the cave's mouth, across the frame's u.
                const glm::vec2 mouth = Turned((4 - m_Site.turn) & 3, m_Land.origin + glm::vec2(cave.x[0], cave.z[0]) - m_Site.at);
                const float mu = snap(mouth.x), mv = snap(mouth.y);
                Entrance(mu - 2.375f, mv);
                start = {mu - 4.0f, mv};
            } else {
                const float top = kBack - kRamp;
                Beam(kBack, 0.0f, top, 0.0f, 1.25f, F - kFoundation, F, m.stone, kRamp / kGrade);
                Beam(kBack, 0.0f, top, 0.0f, 1.25f, F, F + kTunnel, 0, kRamp / kGrade);
                Entrance(top - 0.375f, 0.0f);
                start = {top - 2.0f, 0.0f};
            }

            // The guard room: a table with stools, a weapon rack, 2 standing torches.
            Table(1.5f, -2.5f, 1.0f, 0.5f, F, F + 0.875f);
            for (const float u : {0.75f, 1.875f}) Box(u, -1.625f, u + 0.375f, -1.25f, F, F + 0.5f, m.wood);
            Box(-3.875f, 1.5f, -3.625f, 1.75f, F, F + 1.5f, m.wood);
            Box(-3.875f, 3.25f, -3.625f, 3.5f, F, F + 1.5f, m.wood);
            Box(-3.875f, 1.75f, -3.625f, 3.25f, F + 1.25f, F + 1.5f, m.wood);
            for (const float v : {2.125f, 2.5f, 2.875f}) Box(-3.875f, v, -3.75f, v + 0.125f, F, F + 1.875f, m.iron);
            StandingTorch(3.75f, 3.75f, F);
            StandingTorch(-3.75f, -3.75f, F);

            // The store: crates and barrels along its walls.
            Crate(-2.75f, -14.25f, F);
            Crate(-2.0f, -14.25f, F);
            Crate(-2.75f, -14.25f, F + 0.75f);
            Crate(-2.75f, -13.5f, F);
            Barrel(2.0f, -14.25f, F);
            Barrel(2.0f, -13.625f, F);
            Barrel(1.375f, -14.25f, F);
            Crate(2.0f, -12.5f, F);
            StandingTorch(2.5f, -9.0f, F);

            // The sleeping den: straw beds round a cookfire.
            const uint8_t straw = Or(m.thatch, m.planks);
            for (const float u : {-3.25f, 2.5f})
                for (const float v : {9.0f, 11.25f}) Box(u, v, u + 0.75f, v + 1.75f, F, F + 0.25f, straw);
            Box(-0.875f, 14.5f, 0.875f, 15.25f, F, F + 0.25f, straw);
            Cookfire(0.0f, 12.5f, F);

            // The pit across the room, 3 m wide and 6 m deep, a rope bridge over it and a scaffold down into it.
            Box(11.0f, -4.0f, 14.0f, 4.0f, F - 6.0f, F, 0);
            Box(11.0f, -4.0f, 14.0f, 4.0f, F - 7.5f, F - 6.0f, Or(m.mud, m.dirt));
            Box(11.0f, -0.75f, 14.0f, 0.75f, F - 0.25f, F, m.planks);
            for (const float s : {-1.0f, 1.0f}) {
                const float v0 = s < 0.0f ? -1.0f : 0.75f;
                for (const float u : {10.75f, 14.0f}) Box(u, v0, u + 0.25f, v0 + 0.25f, F, F + 1.125f, m.wood);
                Box(11.0f, s < 0.0f ? -1.0f : 0.875f, 14.0f, s < 0.0f ? -0.875f : 1.0f, F + 0.875f, F + 1.0f, m.wood);
            }
            for (const float u : {11.25f, 12.5f})
                for (const float v : {-3.75f, -2.5f}) Box(u, v, u + 0.25f, v + 0.25f, F - 6.0f, F - 0.25f, m.wood);
            for (const float y : {F - 4.5f, F - 3.0f, F - 1.5f}) Box(11.25f, -3.75f, 12.75f, -2.25f, y - 0.125f, y, m.planks);
            StandingTorch(9.0f, 3.5f, F);
            StandingTorch(16.0f, -3.5f, F);

            // The shaman room: a fire pit of embers in a stone ring, a cauldron, a totem, piles of bones.
            Cookfire(14.5f, 11.75f, F);
            Box(12.0f, 12.75f, 12.75f, 13.5f, F, F + 0.75f, m.iron);
            Box(12.125f, 12.875f, 12.625f, 13.375f, F + 0.5f, F + 0.75f, Or(m.slag, m.water));
            Totem(16.75f, 13.25f, F, F);
            const uint8_t bone = Or(m.barkPale, m.stone);
            for (const glm::vec2 b : {glm::vec2(11.75f, 8.25f), glm::vec2(16.75f, 8.75f)}) {
                Box(b.x, b.y, b.x + 0.75f, b.y + 0.5f, F, F + 0.25f, bone);
                Box(b.x + 0.125f, b.y + 0.125f, b.x + 0.5f, b.y + 0.375f, F + 0.25f, F + 0.375f, bone);
            }

            // The boss hall: a dais, a stone throne with a bone crown, a gold hoard, 4 torches.
            const uint8_t granite = Or(m.granite, m.stoneDark);
            Box(28.0f, -3.0f, 31.5f, 3.0f, F, F + 0.5f, Or(m.stoneDark, m.stone));
            Box(30.75f, -0.75f, 31.5f, 0.75f, F + 0.5f, F + 2.75f, granite);
            Box(30.0f, -0.75f, 30.75f, 0.75f, F + 0.5f, F + 1.0f, granite);
            for (const float v : {-0.75f, 0.5f}) Box(30.0f, v, 30.75f, v + 0.25f, F + 1.0f, F + 1.5f, granite);
            Box(30.75f, -0.5f, 31.25f, 0.5f, F + 2.75f, F + 3.0f, bone);
            for (const float v : {-0.5f, -0.0625f, 0.375f}) Box(30.875f, v, 31.125f, v + 0.125f, F + 3.0f, F + 3.375f, bone);
            Box(28.5f, 1.75f, 30.0f, 2.75f, F + 0.5f, F + 0.875f, m.gold);
            Box(28.75f, 2.0f, 29.5f, 2.5f, F + 0.875f, F + 1.25f, m.gold);
            for (const float u : {21.5f, 27.0f})
                for (const float v : {-4.25f, 4.25f}) StandingTorch(u, v, F);

            // The reach check: from outside the palisade to the floor of every room and the pit room's far side.
            const glm::vec2 a = W(start.x, start.y);
            m_Site.plan.walkFrom = glm::vec3(a.x, G(start.x, start.y), a.y);
            for (const glm::vec2 t : {glm::vec2(0.0f, 0.0f), glm::vec2(0.0f, -11.5f), glm::vec2(0.0f, 10.5f), glm::vec2(9.75f, 0.0f),
                                      glm::vec2(15.25f, 0.0f), glm::vec2(13.0f, 10.0f), glm::vec2(24.0f, 0.0f)}) {
                const glm::vec2 b = W(t.x, t.y);
                m_Site.plan.walkTargets.emplace_back(b.x, F, b.y);
            }
        }

        /// An arc of the village ring (settlements.md "The village ring"): a dry-stone wall in pieces of about 1 m along each
        /// chord, each on its own ground (a footing course 1 voxel proud, a ragged top, a timber post through every third
        /// piece), gates where the routes cross (2 posts, and a lintel over a road), breaches (a gap of 4 pieces with low
        /// rubble, broken stumps either side, a fallen section lying outward), and a shallow ditch outside in 3 bands (0.3,
        /// 0.6 and 0.3 m deep). Nothing within 3.5 m of a route, nothing in water.
        void Builder::VillageWall() {
            RingSpec preset;
            if (m_Ring == nullptr) {
                // The bench's arc: 4 chords of a ring of 70 m whose middle vertex is the site, a road gate there.
                preset.radii = glm::vec2(70.0f);
                const int c0 = m_Site.turn * (kRingChords / 4);
                preset.centre = m_Site.at - RingDirections()[size_t(c0)] * preset.radii;
                preset.k0 = c0 - 2;
                preset.k1 = c0 + 2;
                preset.openings.push_back({m_Site.at, 2.5f, true});
                preset.preset = true;
                m_Ring = &preset;
            }
            const RingSpec& rs = *m_Ring;
            const auto& dirs = RingDirections();
            const auto vertex = [&](int k) { return rs.centre + dirs[size_t(((k % kRingChords) + kRingChords) % kRingChords)] * rs.radii; };
            const auto L = [&](glm::vec2 w) { return Turned((4 - m_Site.turn) & 3, w - m_Site.at); };
            const auto ground = [&](glm::vec2 w) { return LandHeight(m_Map, m_Land, w.x, w.y); };
            const auto wet = [&](glm::vec2 w) { return LandWaterLevel(m_Map, m_Land, w.x, w.y) > kNoLandWater; };
            const auto nearRoute = [&](glm::vec2 w, float r) {
                for (const glm::vec2& p : rs.clear)
                    if ((p.x - w.x) * (p.x - w.x) + (p.y - w.y) * (p.y - w.y) < r * r) return true;
                return false;
            };
            enum class Piece : uint8_t { Wall, Stump, Breach, Gate, Clear };
            struct Run {
                glm::vec2 a, b, out;
                Piece piece;
                int opening;
                float lo, hi;
            };
            std::vector<Run> runs;
            float lowest = 1.0e30f;
            for (int k = rs.k0; k < rs.k1; ++k) {
                const glm::vec2 a = vertex(k), b = vertex(k + 1), mid = 0.5f * (a + b);
                const glm::vec2 chord = b - a;
                const float len = std::sqrt(chord.x * chord.x + chord.y * chord.y);
                // Out: the chord's normal away from the middle.
                glm::vec2 out = glm::vec2(chord.y, -chord.x) / len;
                if (out.x * (mid.x - rs.centre.x) + out.y * (mid.y - rs.centre.y) < 0.0f) out = -out;
                const int n = Pieces(len, 1.0f);
                // A breach on about 1 chord in 6 with no opening near it: its middle 4 pieces, a stump either side.
                bool opened = false;
                for (const RingOpening& o : rs.openings) {
                    const glm::vec2 d = o.at - mid;
                    if (d.x * d.x + d.y * d.y < (0.5f * len + 6.0f) * (0.5f * len + 6.0f)) opened = true;
                }
                const uint32_t ck = Hash32(m_Hash + 0x7269u + uint32_t(((k % kRingChords) + kRingChords) % kRingChords) * 2654435761u);
                const bool breached = !opened && n >= 6 && (rs.preset ? k == rs.k0 : ck % 6u == 0u);
                const int b0 = n / 2 - 2;
                for (int i = 0; i < n; ++i) {
                    const glm::vec2 p0 = a + chord * (float(i) / float(n)), p1 = a + chord * (float(i + 1) / float(n));
                    const glm::vec2 pm = 0.5f * (p0 + p1);
                    Run r{p0, p1, out, Piece::Wall, -1, 0.0f, 0.0f};
                    for (size_t o = 0; o < rs.openings.size(); ++o) {
                        const glm::vec2 d = rs.openings[o].at - pm;
                        if (d.x * d.x + d.y * d.y < (rs.openings[o].half + 0.5f) * (rs.openings[o].half + 0.5f)) {
                            r.piece = Piece::Gate;
                            r.opening = int(o);
                        }
                    }
                    if (r.piece == Piece::Wall && (wet(pm) || wet(p0) || wet(p1) || nearRoute(pm, 3.5f))) r.piece = Piece::Clear;
                    if (r.piece == Piece::Wall && breached && i >= b0 - 1 && i <= b0 + 4) r.piece = (i >= b0 && i <= b0 + 3) ? Piece::Breach : Piece::Stump;
                    r.lo = 1.0e30f;
                    r.hi = -1.0e30f;
                    for (const glm::vec2 q : {p0, p1, pm, pm + out * 0.5f, pm - out * 0.5f}) {
                        r.lo = std::min(r.lo, ground(q));
                        r.hi = std::max(r.hi, ground(q));
                    }
                    lowest = std::min(lowest, r.lo);
                    runs.push_back(r);
                }
            }
            // The site's ground: the lowest under what it builds; an arc that builds no wall is no site.
            lowest = 1.0e30f;
            for (const Run& r : runs)
                if (r.piece == Piece::Wall || r.piece == Piece::Stump) lowest = std::min(lowest, r.lo);
            if (lowest > 1.0e29f) {
                if (m_Ring == &preset) m_Ring = nullptr;
                return;
            }
            m_Site.ground = lowest;
            const uint8_t stone = m.stone, dark = Or(m.stoneDark, m.stone), rubble = Or(m.rubbleCore, m.stoneDark);
            const auto beam = [&](glm::vec2 p, glm::vec2 q, float half, float y0, float y1, uint8_t id) {
                const glm::vec2 a = L(p), b = L(q);
                Beam(a.x, a.y, b.x, b.y, half, y0, y1, id);
            };
            for (size_t i = 0; i < runs.size(); ++i) {
                const Run& r = runs[i];
                const float bottom = r.lo - kFoundation;
                const float rag = R(900u + uint32_t(i));
                if (r.piece == Piece::Wall) {
                    const float top = r.hi + 1.75f + 0.375f * rag;
                    beam(r.a, r.b, 0.5f, bottom, r.hi + 0.375f, dark);          // the footing course, a voxel proud
                    beam(r.a, r.b, 0.375f, r.hi + 0.375f, top, stone);
                    if (i % 3 == 0) {
                        // A timber post set through the wall, standing out of its top and a voxel proud of both faces.
                        const glm::vec2 d = (r.b - r.a) * (0.375f / std::sqrt((r.b - r.a).x * (r.b - r.a).x + (r.b - r.a).y * (r.b - r.a).y));
                        beam(r.a, r.a + d, 0.5f, r.hi + 0.375f, top + 0.625f, m.wood);
                    }
                } else if (r.piece == Piece::Stump) {
                    beam(r.a, r.b, 0.5f, bottom, r.hi + 0.375f, dark);
                    beam(r.a, r.b, 0.375f, r.hi + 0.375f, r.hi + 0.625f + 0.75f * rag, stone);
                    // Rubble fallen from the broken top at its foot, inside and outside, beside the breach's way through.
                    for (const float s : {-1.0f, 1.0f}) {
                        const glm::vec2 foot = 0.5f * (r.a + r.b) + r.out * (s * 0.5f), end = foot + r.out * (s * 0.75f);
                        const float g0 = std::min(ground(foot), ground(end)), g1 = std::max(ground(foot), ground(end));
                        beam(foot, end, 0.375f, g0 - 0.5f, g1 + 0.375f, rubble);
                    }
                }
            }
            // Gates: a post at each end of a run of opening pieces, a lintel over a road; the walk's targets.
            glm::vec2 inside(0.0f);
            bool haveInside = false;
            std::vector<glm::vec2> targets;
            for (size_t i = 0; i < runs.size(); ++i) {
                if (runs[i].piece != Piece::Gate || (i > 0 && runs[i - 1].piece == Piece::Gate)) continue;
                size_t j = i;
                while (j + 1 < runs.size() && runs[j + 1].piece == Piece::Gate) ++j;
                const glm::vec2 e1 = runs[i].a, e2 = runs[j].b;
                const RingOpening& o = rs.openings[size_t(runs[i].opening)];
                float lo = 1.0e30f, hi = -1.0e30f;
                for (size_t k = i; k <= j; ++k) {
                    lo = std::min(lo, runs[k].lo);
                    hi = std::max(hi, runs[k].hi);
                }
                const float top = hi + (o.road ? 4.25f : 2.75f);
                const glm::vec2 along = (e2 - e1) / std::sqrt((e2 - e1).x * (e2 - e1).x + (e2 - e1).y * (e2 - e1).y);
                if (i > 0) beam(e1 - along * 0.5f, e1, 0.5f, lo - kFoundation, top + 0.25f, m.wood);
                if (j + 1 < runs.size()) beam(e2, e2 + along * 0.5f, 0.5f, lo - kFoundation, top + 0.25f, m.wood);
                if (o.road && i > 0 && j + 1 < runs.size()) beam(e1, e2, 0.375f, top - 0.375f, top, m.wood);
                const glm::vec2 mid = 0.5f * (e1 + e2);
                targets.push_back(mid);
                m_Site.gates.emplace_back(mid.x, ground(mid), mid.y);
                m_Site.gateSpans.push_back({e1, e2, lo, o.road});
                if (!haveInside) {
                    inside = mid - runs[i].out * 5.0f;
                    targets.push_back(mid + runs[i].out * 6.5f);
                    haveInside = true;
                }
            }
            // Breaches: a fallen section of wall lying outward from the first stump; the breach's middle is a target.
            for (size_t i = 0; i + 1 < runs.size(); ++i) {
                if (runs[i].piece != Piece::Stump || runs[i + 1].piece != Piece::Breach) continue;
                const glm::vec2 foot = runs[i].b + runs[i].out * 0.75f, end = foot + runs[i].out * 2.5f;
                const float g = std::min(ground(foot), ground(end));
                beam(foot, end, 0.375f, g - 0.5f, std::max(ground(foot), ground(end)) + 0.5f, stone);
                size_t j = i + 1;
                while (j + 1 < runs.size() && runs[j + 1].piece == Piece::Breach) ++j;
                const glm::vec2 mid = 0.5f * (runs[i + 1].a + runs[j].b);
                targets.push_back(mid);
                if (!haveInside) {
                    inside = mid - runs[i].out * 5.0f;
                    targets.push_back(mid + runs[i].out * 6.5f);
                    haveInside = true;
                }
            }
            // The ditch outside, in 3 bands; none at a gate or by a route, none in water.
            static constexpr float kBand[3][3] = {{2.25f, 0.5f, 0.3125f}, {3.5f, 0.75f, 0.625f}, {4.75f, 0.5f, 0.3125f}};
            for (const Run& r : runs) {
                if (r.piece == Piece::Gate || r.piece == Piece::Clear) continue;
                const glm::vec2 along = (r.b - r.a) / std::sqrt((r.b - r.a).x * (r.b - r.a).x + (r.b - r.a).y * (r.b - r.a).y);
                for (const auto& band : kBand) {
                    const glm::vec2 p = r.a + r.out * band[0] - along * 0.25f, q = r.b + r.out * band[0] + along * 0.25f;
                    const glm::vec2 pm = 0.5f * (p + q);
                    if (wet(p) || wet(q) || wet(pm) || nearRoute(pm, 4.0f)) continue;
                    // Only on gentle ground: the bands' steps stay under a stride where the slope across them is under 1 in 8.
                    const glm::vec2 c = 0.5f * (r.a + r.b);
                    if (std::abs(ground(c + r.out * 5.25f) - ground(c + r.out * 1.75f)) > 3.5f * 0.125f) continue;
                    const float g0 = std::min(std::min(ground(p), ground(q)), ground(pm));
                    const float g1 = std::max(std::max(ground(p), ground(q)), ground(pm));
                    beam(p, q, band[1], g0 - band[2], g1 + 4.0f, 0);
                }
            }
            if (haveInside) {
                m_Site.plan.walkFrom = glm::vec3(inside.x, ground(inside), inside.y);
                for (const glm::vec2& t : targets) m_Site.plan.walkTargets.emplace_back(t.x, ground(t), t.y);
            }
            if (m_Ring == &preset) m_Ring = nullptr;
        }

        void Builder::Build(uint32_t hash) {
            m_Hash = hash;
            switch (m_Site.kind) {
            case LandStructureKind::Farmstead: Farmstead(1); break;
            case LandStructureKind::BurnedRow: Farmstead(2 + int(Hash32(hash + 3u) & 1u)); break;
            case LandStructureKind::TowerStump: TowerStump(); break;
            case LandStructureKind::ChimeTower: ChimeTower(); break;
            case LandStructureKind::Waystone: Waystone(); break;
            case LandStructureKind::HillTower: HillTower(); break;
            case LandStructureKind::WallRun: WallRun(); break;
            case LandStructureKind::Well: Well(); break;
            case LandStructureKind::RuinedHall: RuinedHall(); break;
            case LandStructureKind::WoodcutterCamp: WoodcutterCamp(); break;
            case LandStructureKind::ShepherdHut: ShepherdHut(); break;
            case LandStructureKind::StoneRing: StoneRing(); break;
            case LandStructureKind::House: House(); break;
            case LandStructureKind::Garden: Garden(); break;
            case LandStructureKind::Field: Field(); break;
            case LandStructureKind::Pen: Pen(); break;
            case LandStructureKind::Longhouse: Longhouse(); break;
            case LandStructureKind::Smithy: Smithy(); break;
            case LandStructureKind::Market: Market(); break;
            case LandStructureKind::VillageGate: VillageGate(); break;
            case LandStructureKind::Barn: Barn(); break;
            case LandStructureKind::Chapel: Chapel(); break;
            case LandStructureKind::GoblinDungeon: GoblinDungeon(); break;
            case LandStructureKind::VillageWall: VillageWall(); break;
            }
            const glm::vec2 lo = glm::vec2(float(m_Site.min.x), float(m_Site.min.z)) * vs - m_Site.at;
            const glm::vec2 hi = glm::vec2(float(m_Site.max.x), float(m_Site.max.z)) * vs - m_Site.at;
            const glm::vec2 far = glm::max(glm::abs(lo), glm::abs(hi));
            m_Site.radius = std::sqrt(far.x * far.x + far.y * far.y);
        }

        /// The fine grid's surface at map metres (Natural outside it).
        LandSurface FineSurface(const LandMap& map, float mx, float mz) {
            const LandFine& f = map.fine;
            const int i = int(std::floor(mx)) - f.x0, j = int(std::floor(mz)) - f.z0;
            if (i < 0 || j < 0 || i >= f.width || j >= f.height) return LandSurface::Natural;
            return f.surface[f.Index(i, j)];
        }
    }

    const char* LandStructureName(LandStructureKind kind) {
        switch (kind) {
        case LandStructureKind::Farmstead: return "farmstead";
        case LandStructureKind::BurnedRow: return "burned row";
        case LandStructureKind::TowerStump: return "tower stump";
        case LandStructureKind::ChimeTower: return "chime tower";
        case LandStructureKind::Waystone: return "waystone";
        case LandStructureKind::HillTower: return "hill tower";
        case LandStructureKind::WallRun: return "wall run";
        case LandStructureKind::Well: return "well";
        case LandStructureKind::RuinedHall: return "ruined hall";
        case LandStructureKind::WoodcutterCamp: return "woodcutter camp";
        case LandStructureKind::ShepherdHut: return "shepherd hut";
        case LandStructureKind::StoneRing: return "stone ring";
        case LandStructureKind::House: return "house";
        case LandStructureKind::Garden: return "garden";
        case LandStructureKind::Field: return "field";
        case LandStructureKind::Pen: return "pen";
        case LandStructureKind::Longhouse: return "longhouse";
        case LandStructureKind::Smithy: return "smithy";
        case LandStructureKind::Market: return "market";
        case LandStructureKind::VillageGate: return "village gate";
        case LandStructureKind::Barn: return "barn";
        case LandStructureKind::Chapel: return "chapel";
        case LandStructureKind::GoblinDungeon: return "goblin dungeon";
        case LandStructureKind::VillageWall: return "village wall";
        }
        return "?";
    }

    const char* LandRoleName(LandRole role) {
        switch (role) {
        case LandRole::Waypost: return "waypost";
        case LandRole::Lookout: return "lookout";
        case LandRole::Farm: return "farm";
        case LandRole::Hamlet: return "hamlet";
        case LandRole::BurnedFarm: return "burned farm";
        case LandRole::Woodcutter: return "woodcutter";
        case LandRole::Shepherd: return "shepherd";
        case LandRole::OldSite: return "old site";
        case LandRole::Border: return "border";
        case LandRole::Village: return "village";
        case LandRole::Dungeon: return "dungeon";
        }
        return "?";
    }

    std::array<uint8_t, 3> LandStructureColour(LandStructureKind kind) {
        switch (kind) {
        case LandStructureKind::Farmstead: return {200, 60, 40};
        case LandStructureKind::BurnedRow: return {240, 120, 40};
        case LandStructureKind::TowerStump: return {130, 130, 140};
        case LandStructureKind::ChimeTower: return {250, 250, 110};
        case LandStructureKind::Waystone: return {255, 255, 255};
        case LandStructureKind::HillTower: return {70, 70, 80};
        case LandStructureKind::WallRun: return {20, 20, 20};
        case LandStructureKind::Well: return {40, 120, 255};
        case LandStructureKind::RuinedHall: return {140, 30, 30};
        case LandStructureKind::WoodcutterCamp: return {20, 100, 20};
        case LandStructureKind::ShepherdHut: return {240, 200, 160};
        case LandStructureKind::StoneRing: return {170, 60, 220};
        case LandStructureKind::House: return {255, 150, 0};
        case LandStructureKind::Garden: return {120, 220, 60};
        case LandStructureKind::Field: return {230, 210, 90};
        case LandStructureKind::Pen: return {150, 100, 50};
        case LandStructureKind::Longhouse: return {255, 60, 160};
        case LandStructureKind::Smithy: return {60, 60, 200};
        case LandStructureKind::Market: return {255, 230, 0};
        case LandStructureKind::VillageGate: return {100, 60, 20};
        case LandStructureKind::Barn: return {170, 120, 60};
        case LandStructureKind::Chapel: return {220, 220, 255};
        case LandStructureKind::GoblinDungeon: return {60, 170, 40};
        case LandStructureKind::VillageWall: return {120, 110, 100};
        }
        return {255, 0, 255};
    }

    LandStructureGroup LandStructureGroupOf(LandStructureKind kind) {
        if (kind == LandStructureKind::GoblinDungeon) return LandStructureGroup::Dungeon;
        if (kind == LandStructureKind::VillageWall) return LandStructureGroup::Village;
        return kind >= LandStructureKind::Longhouse && kind <= LandStructureKind::VillageGate ? LandStructureGroup::Village : LandStructureGroup::Wayside;
    }

    LandStructureSite PlanLandStructureAt(const LandMap& map, const LandGeneratorSettings& land, LandStructureKind kind, glm::vec2 at, int turn,
                                          uint32_t hash) {
        LandStructureSite site;
        site.kind = kind;
        site.at = glm::floor(at / land.voxelSize + 0.5f) * land.voxelSize;
        site.turn = turn & 3;
        Builder(map, land, site).Build(hash);
        return site;
    }

    LandStructures PlanLandStructures(const LandMap& map, const LandGeneratorSettings& land) {
        LandStructures out;
        const LandFine& fine = map.fine;
        if (fine.Empty()) return out;
        const glm::vec2 origin = land.origin;
        const float vs = land.voxelSize;
        const auto ground = [&](glm::vec2 p) { return LandHeight(map, land, p.x, p.y); };

        // What stays clear: Hollowkeep's site with 30 m round its curtain, its approach (the field, the bridge, the siege's
        // attacking spawn) 100 m out from the gate and 50 m either side, and the points of interest.
        glm::vec2 keep(0.0f), gate(0.0f), axis(0.0f);
        float castle = 0.0f;
        if (map.site.placed) {
            keep = origin + glm::vec2(map.site.x, map.site.z);
            for (const float r : map.site.curtain) castle = std::max(castle, r);
            castle += 30.0f;
            gate = keep + LandSiteDirection(map.site.gate) * map.site.curtain[size_t(map.site.gate)];
            axis = LandSiteGateAxis(map.site);
        }
        // Hollowkeep's plan reaches past that circle (its ring road, its camp, its ditch): every record's bounds stay 6 m
        // clear, and the approach is the plan's own, out from its outer gate.
        struct FortBox {
            glm::vec2 lo, hi;
        };
        std::vector<FortBox> fortBoxes;
        glm::vec2 fortGate(0.0f), fortAxis(0.0f);
        if (map.site.placed) {
            const FortPlan fort = PlanFort(map, land);
            for (const FortRecord& r : fort.records)
                fortBoxes.push_back({glm::vec2(float(r.min.x), float(r.min.z)) * vs - 6.0f, glm::vec2(float(r.max.x), float(r.max.z)) * vs + 6.0f});
            fortGate = fort.gatePoint;
            fortAxis = fort.axis;
        }
        // True when the box [lo, hi] (world metres) meets Hollowkeep or its approach.
        const auto meetsFort = [&](glm::vec2 lo, glm::vec2 hi) {
            if (!map.site.placed) return false;
            for (const FortBox& b : fortBoxes)
                if (lo.x < b.hi.x && hi.x > b.lo.x && lo.y < b.hi.y && hi.y > b.lo.y) return true;
            const glm::vec2 c = (lo + hi) * 0.5f, h = (hi - lo) * 0.5f, q = c - fortGate;
            const float reach = std::sqrt(h.x * h.x + h.y * h.y);
            const float along = q.x * fortAxis.x + q.y * fortAxis.y, across = q.x * -fortAxis.y + q.y * fortAxis.x;
            return along > -20.0f - reach && along < 100.0f + reach && std::abs(across) < 50.0f + reach;
        };
        struct Keepout {
            glm::vec2 at;
            float radius;
            bool village = false;   // the village point: the village's own lots stand inside it
        };
        std::vector<Keepout> points;
        for (const LandPoint& p : map.points) {
            float r = 15.0f;
            switch (p.kind) {
            case LandPointKind::Village: r = 50.0f; break;
            case LandPointKind::Landing: r = 30.0f; break;
            case LandPointKind::Cave: r = 30.0f; break;
            case LandPointKind::Landmark: r = 20.0f; break;
            default: break;
            }
            points.push_back({origin + glm::vec2(p.x, p.z), r, p.kind == LandPointKind::Village});
        }
        if (map.cave.placed)
            for (int k = 0; k < 2; ++k) points.push_back({origin + glm::vec2(map.cave.x[k], map.cave.z[k]), 30.0f});
        std::vector<glm::vec2> road;
        for (const LandRoad& r : map.roads)
            for (size_t k = 0; k < r.x.size(); ++k) road.push_back(origin + glm::vec2(r.x[k], r.z[k]));
        const auto nearestRoad = [&](glm::vec2 c, glm::vec2& at) {
            float best = 1.0e30f;
            for (const glm::vec2& p : road) {
                const glm::vec2 d = p - c;
                const float d2 = d.x * d.x + d.y * d.y;
                if (d2 < best) {
                    best = d2;
                    at = p;
                }
            }
            return std::sqrt(best);
        };

        const float fx0 = origin.x + float(fine.x0) + kEdge, fx1 = origin.x + float(fine.x0 + fine.width) - kEdge;
        const float fz0 = origin.y + float(fine.z0) + kEdge, fz1 = origin.y + float(fine.z0 + fine.height) - kEdge;
        const uint32_t seed = Hash32(land.seed * 0x9e3779b9u + 0x73747275u);
        const auto cellOfMap = [&](glm::vec2 p, int& cx, int& cz) {
            cx = int(std::floor((p.x - origin.x) / map.cellSize));
            cz = int(std::floor((p.y - origin.y) / map.cellSize));
            return cx >= 0 && cz >= 0 && cx < map.width && cz < map.height;
        };
        const auto biomeAt = [&](glm::vec2 p) {
            int cx = 0, cz = 0;
            return cellOfMap(p, cx, cz) ? LandBiome(map.biomes[map.Index(cx, cz)]) : LandBiome::Sea;
        };
        const auto regionAt = [&](glm::vec2 p) {
            int cx = 0, cz = 0;
            return cellOfMap(p, cx, cz) ? int(map.regions[map.Index(cx, cz)]) : 0;
        };
        const auto riverAt = [&](glm::vec2 p) {
            int cx = 0, cz = 0;
            return cellOfMap(p, cx, cz) && map.waterKind[map.Index(cx, cz)] == WaterKind::River;
        };
        glm::vec2 village(1.0e9f);
        for (const LandPoint& p : map.points)
            if (p.kind == LandPointKind::Village) village = origin + glm::vec2(p.x, p.z);
        const auto villageDistance = [&](glm::vec2 c) {
            const glm::vec2 d = c - village;
            return std::sqrt(d.x * d.x + d.y * d.y);
        };
        static constexpr float kDir8[8][2] = {{1.0f, 0.0f},  {0.70710678f, 0.70710678f},   {0.0f, 1.0f},  {-0.70710678f, 0.70710678f},
                                              {-1.0f, 0.0f}, {-0.70710678f, -0.70710678f}, {0.0f, -1.0f}, {0.70710678f, -0.70710678f}};
        // The first water on 8 rays at 6, 12, 24 and 36 m: its distance (1e9 if none) and whether it is a river.
        const auto waterNear = [&](glm::vec2 c, bool& river) {
            river = false;
            for (const float r : {6.0f, 12.0f, 24.0f, 36.0f})
                for (const auto& d : kDir8) {
                    const glm::vec2 q = c + glm::vec2(d[0], d[1]) * r;
                    if (LandWaterLevel(map, land, q.x, q.y) > kNoLandWater) {
                        river = riverAt(q);
                        return r;
                    }
                }
            return 1.0e9f;
        };

        // The land's features every 10 m (settlements.md "The land's features").
        struct Spot {
            glm::vec2 at;
            float relief = 0.0f, rise = 0.0f, road = 0.0f, water = 0.0f, village = 0.0f;
            bool river = false;
            int wood = 0;
            LandBiome biome = LandBiome::Grassland;
            int region = 0;
            uint32_t hash = 0;
        };
        std::vector<glm::vec2> roadEvery2;
        for (size_t k = 0; k < road.size(); k += 2) roadEvery2.push_back(road[k]);
        std::vector<Spot> spots;
        constexpr float kStep = 10.0f;
        for (int j = 0; fz0 + kStep * float(j) <= fz1; ++j)
            for (int i = 0; fx0 + kStep * float(i) <= fx1; ++i) {
                Spot s;
                s.at = glm::vec2(fx0 + kStep * float(i), fz0 + kStep * float(j));
                const float g = ground(s.at);
                if (g < 2.0f || LandWaterLevel(map, land, s.at.x, s.at.y) > kNoLandWater) continue;
                float lo = 1.0e30f, hi = -1.0e30f;
                for (int b = -2; b <= 2; ++b)
                    for (int a = -2; a <= 2; ++a) {
                        const float h = ground(s.at + glm::vec2(3.0f * float(a), 3.0f * float(b)));
                        lo = std::min(lo, h);
                        hi = std::max(hi, h);
                    }
                s.relief = hi - lo;
                float ring = 0.0f;
                for (const auto& d : kDir8) ring += ground(s.at + glm::vec2(d[0], d[1]) * 40.0f);
                s.rise = g - ring / 8.0f;
                float best = 1.0e30f;
                for (const glm::vec2& p : roadEvery2) {
                    const glm::vec2 d = p - s.at;
                    best = std::min(best, d.x * d.x + d.y * d.y);
                }
                s.road = roadEvery2.empty() ? 1.0e9f : std::sqrt(best);
                s.water = waterNear(s.at, s.river);
                for (int b = -1; b <= 1; ++b)
                    for (int a = -1; a <= 1; ++a) {
                        const LandBiome bio = biomeAt(s.at + glm::vec2(16.0f * float(a), 16.0f * float(b)));
                        s.wood += bio == LandBiome::Forest || bio == LandBiome::DarkForest ? 1 : 0;
                    }
                s.biome = biomeAt(s.at);
                s.region = regionAt(s.at);
                s.village = villageDistance(s.at);
                s.hash = Hash3(i, j, 0x7370, seed);
                spots.push_back(s);
            }

        // The routes' junctions (a later route leaves an earlier one) and crossings, with the route's direction there.
        struct RoutePoint {
            glm::vec2 at, dir;
            bool crossing = false;
        };
        std::vector<RoutePoint> wayposts;
        for (size_t n = 1; n < map.roads.size(); ++n) {
            const LandRoad& r = map.roads[n];
            for (size_t k = 1; k + 1 < r.x.size(); ++k) {
                const glm::vec2 p = origin + glm::vec2(r.x[k], r.z[k]);
                bool shared = false;
                for (size_t e = 0; e < n && !shared; ++e)
                    for (size_t q = 0; q < map.roads[e].x.size() && !shared; ++q) {
                        const glm::vec2 d = origin + glm::vec2(map.roads[e].x[q], map.roads[e].z[q]) - p;
                        shared = d.x * d.x + d.y * d.y < 9.0f;
                    }
                if (shared) continue;
                if (k > 1) {
                    const glm::vec2 dir(r.x[k + 1] - r.x[k - 1], r.z[k + 1] - r.z[k - 1]);
                    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
                    if (len > 1.0e-3f) wayposts.push_back({p, dir / len, false});
                }
                break;
            }
        }
        for (const LandPoint& p : map.points) {
            if (p.kind != LandPointKind::Crossing) continue;
            const glm::vec2 c = origin + glm::vec2(p.x, p.z);
            // The direction of the route through the crossing: its nearest point and the next one.
            float best = 1.0e30f;
            glm::vec2 dir(1.0f, 0.0f);
            for (const LandRoad& r : map.roads)
                for (size_t k = 1; k + 1 < r.x.size(); ++k) {
                    const glm::vec2 d = origin + glm::vec2(r.x[k], r.z[k]) - c;
                    const float d2 = d.x * d.x + d.y * d.y;
                    if (d2 >= best) continue;
                    const glm::vec2 a(r.x[k + 1] - r.x[k - 1], r.z[k + 1] - r.z[k - 1]);
                    const float len = std::sqrt(a.x * a.x + a.y * a.y);
                    if (len < 1.0e-3f) continue;
                    best = d2;
                    dir = a / len;
                }
            wayposts.push_back({c, dir, true});
        }

        // Lots: one per site; sites of one cluster keep 2 m apart, of different clusters 38 m (their middles); outside its
        // cluster a landmark kind keeps 300 m from itself and a cluster 300 m from those of its role.
        struct Lot {
            glm::vec2 lo, hi, at;
            int cluster;
            LandStructureKind kind;
        };
        std::vector<Lot> lots;
        struct ClusterInfo {
            LandRole role;
            int region;
        };
        std::vector<ClusterInfo> clusters;
        const auto extent = [&](LandStructureKind kind, int turn) {
            const Rule& rule = kRules[size_t(kind)];
            return glm::abs(Turned(turn, {rule.halfU, 0.0f})) + glm::abs(Turned(turn, {0.0f, rule.halfV}));
        };
        float groundCap = 80.0f;   // the highest ground a site stands on (the summit lookout's is higher)
        const auto fits = [&](LandStructureKind kind, glm::vec2 c, int turn, int cluster) {
            const Rule& rule = kRules[size_t(kind)];
            const glm::vec2 h = extent(kind, turn);
            const float reach = std::sqrt(h.x * h.x + h.y * h.y);
            if (c.x - h.x < fx0 || c.x + h.x > fx1 || c.y - h.y < fz0 || c.y + h.y > fz1) return false;
            if (map.site.placed) {
                const glm::vec2 k = c - keep;
                if (std::sqrt(k.x * k.x + k.y * k.y) < castle + reach) return false;
                const glm::vec2 q = c - gate;
                const float along = q.x * axis.x + q.y * axis.y, across = q.x * -axis.y + q.y * axis.x;
                if (along > -20.0f - reach && along < 100.0f + reach && std::abs(across) < 50.0f + reach) return false;
                if (meetsFort(c - h, c + h)) return false;
            }
            for (const Keepout& p : points) {
                if (p.village && clusters[size_t(cluster)].role == LandRole::Village) continue;
                const glm::vec2 d = c - p.at;
                if (std::sqrt(d.x * d.x + d.y * d.y) < p.radius + reach) return false;
            }
            for (const Lot& l : lots) {
                const glm::vec2 d = c - l.at;
                const float d2 = d.x * d.x + d.y * d.y;
                if (l.cluster == cluster) {
                    if (c.x - h.x < l.hi.x + 2.0f && c.x + h.x > l.lo.x - 2.0f && c.y - h.y < l.hi.y + 2.0f && c.y + h.y > l.lo.y - 2.0f) return false;
                } else {
                    if (d2 < kSpacing * kSpacing) return false;
                    // A landmark kind keeps 300 m from itself; the lived-in kinds (a house, a garden, a field, a pen, a
                    // well) keep it from clusters of their own role only, so a farm and a hamlet may stand nearer.
                    const bool lived = kind == LandStructureKind::House || kind == LandStructureKind::Garden || kind == LandStructureKind::Field ||
                                       kind == LandStructureKind::Pen || kind == LandStructureKind::Well;
                    const bool sameRole = clusters[size_t(l.cluster)].role == clusters[size_t(cluster)].role;
                    if (groundCap <= 80.0f && ((l.kind == kind && !lived) || sameRole))   // the summit lookout keeps only the spacing
                        if (d2 < kSameKind * kSameKind) return false;
                }
            }
            const glm::vec2 bu = glm::abs(Turned(turn, {rule.bodyU, 0.0f})) + glm::abs(Turned(turn, {0.0f, rule.bodyV}));
            float lo = 1.0e30f, hi = -1.0e30f;
            for (float z = -bu.y; z <= bu.y + 0.01f; z += 1.0f)
                for (float x = -bu.x; x <= bu.x + 0.01f; x += 1.0f) {
                    const float g = ground(c + glm::vec2(x, z));
                    lo = std::min(lo, g);
                    hi = std::max(hi, g);
                    if (hi - lo > rule.reliefMax) return false;
                }
            if (lo < 2.0f || hi > groundCap || hi - lo < rule.reliefMin) return false;
            // The fine grid's cells are 1 m and its water cells 4 m: these steps see every one.
            for (float z = -h.y - 1.5f; z <= h.y + 1.51f; z += 1.0f)
                for (float x = -h.x - 1.5f; x <= h.x + 1.51f; x += 1.0f)
                    if (FineSurface(map, c.x + x - origin.x, c.y + z - origin.y) != LandSurface::Natural) return false;
            for (float z = -h.y - 3.0f; z <= h.y + 3.01f; z += 2.0f)
                for (float x = -h.x - 3.0f; x <= h.x + 3.01f; x += 2.0f)
                    if (LandWaterLevel(map, land, c.x + x, c.y + z) > kNoLandWater) return false;
            return true;
        };
        const auto place = [&](LandStructureKind kind, glm::vec2 c, int turn, uint32_t hash, int cluster) {
            c = glm::floor(c * 2.0f) * 0.5f;
            if (!fits(kind, c, turn, cluster)) return false;
            const glm::vec2 h = extent(kind, turn);
            lots.push_back({c - h, c + h, c, cluster, kind});
            out.sites.push_back(PlanLandStructureAt(map, land, kind, c, turn, hash));
            out.sites.back().role = clusters[size_t(cluster)].role;
            out.sites.back().cluster = cluster;
            if (clusters[size_t(cluster)].role == LandRole::Village) out.sites.back().group = LandStructureGroup::Village;
            return true;
        };
        // A cluster is opened, filled and kept, or dropped whole when its first member found no lot.
        const auto open = [&](LandRole role, int region) {
            clusters.push_back({role, region});
            return int(clusters.size()) - 1;
        };
        const auto drop = [&](int cluster, size_t sites, size_t lotCount) {
            out.sites.resize(sites);
            lots.resize(lotCount);
            if (cluster == int(clusters.size()) - 1) clusters.pop_back();
        };
        const auto used = [&](LandRole role, int region) {
            int n = 0;
            for (const ClusterInfo& c : clusters) n += c.role == role && c.region == region ? 1 : 0;
            return n;
        };
        const auto toward = [](glm::vec2 from, glm::vec2 to) {
            const glm::vec2 d = to - from;
            return std::abs(d.x) >= std::abs(d.y) ? (d.x > 0.0f ? 0 : 2) : (d.y > 0.0f ? 1 : 3);
        };
        const auto roadTurn = [&](glm::vec2 c) {
            glm::vec2 at(0.0f);
            nearestRoad(c, at);
            return road.empty() ? 0 : toward(c, at);
        };
        const auto downhill = [&](glm::vec2 c) {
            const float e = ground(c + glm::vec2(6.0f, 0.0f)), w = ground(c - glm::vec2(6.0f, 0.0f));
            const float so = ground(c + glm::vec2(0.0f, 6.0f)), no = ground(c - glm::vec2(0.0f, 6.0f));
            return std::abs(e - w) >= std::abs(so - no) ? (e < w ? 0 : 2) : (so < no ? 1 : 3);
        };
        // The spots a role takes, best score first (ties by hash).
        const auto candidates = [&](auto&& keep, auto&& score) {
            std::vector<uint32_t> idx;
            for (uint32_t n = 0; n < spots.size(); ++n)
                if (keep(spots[n])) idx.push_back(n);
            std::sort(idx.begin(), idx.end(), [&](uint32_t a, uint32_t b) {
                const float sa = score(spots[a]), sb = score(spots[b]);
                if (sa != sb) return sa < sb;
                if (spots[a].hash != spots[b].hash) return spots[a].hash < spots[b].hash;
                return a < b;
            });
            return idx;
        };
        // One single site per spot of a role: its kind and turn from the spot, tried at the spot and 4 and 8 m round it;
        // `fallback` (if not the kind itself) is tried the same way when the kind finds no lot.
        const auto singles = [&](LandRole role, int quota, const std::vector<uint32_t>& idx, auto&& kindOf, auto&& turnOf,
                                 LandStructureKind fallback) {
            for (const uint32_t n : idx) {
                const Spot& s = spots[n];
                if (used(role, s.region) >= quota) continue;
                const LandStructureKind first = kindOf(s);
                const int cluster = open(role, s.region);
                bool done = false;
                for (const LandStructureKind kind : {first, fallback}) {
                    for (int k = 0; k < 17 && !done; ++k) {
                        // The spot, then 4 m to the 4 sides, 8 m to the 4 corners and 12 m all round.
                        const int d = k <= 4 ? 2 * (k - 1) : (k <= 8 ? 2 * (k - 5) + 1 : k - 9);
                        const glm::vec2 c = k == 0 ? s.at : s.at + glm::vec2(kDir8[d][0], kDir8[d][1]) * (k <= 4 ? 4.0f : (k <= 8 ? 8.0f : 12.0f));
                        done = place(kind, c, turnOf(kind, c), Hash32(s.hash + uint32_t(k)), cluster);
                    }
                    if (done || fallback == first) break;
                }
                if (!done) clusters.pop_back();
            }
        };

        // The village (settlements.md "The town planner"): the plaza on the village point (the spawn), lots along the routes that
        // start there, nearest first, the kinds by zone (the inn and the shrine in the centre, the smithy next, then the
        // homes, gardens, a pen and a field at the edge); a gate on each road past the last building.
        int villageIndex = -1;
        for (size_t k = 0; k < map.points.size() && villageIndex < 0; ++k)
            if (map.points[k].kind == LandPointKind::Village) villageIndex = int(k);
        if (villageIndex >= 0 && village.x >= fx0 + 8.0f && village.x <= fx1 - 8.0f && village.y >= fz0 + 8.0f && village.y <= fz1 - 8.0f) {
            const uint32_t vh = Hash32(seed + 0x76696cu);
            const int cluster = open(LandRole::Village, regionAt(village));
            {
                // The plaza is paved over the routes' first metres: it takes no lot test. Its back to the first road.
                glm::vec2 out0 = village + glm::vec2(1.0f, 0.0f);
                for (const LandRoad& r : map.roads)
                    if (int(r.from) == villageIndex && r.x.size() > 12) {
                        out0 = origin + glm::vec2(r.x[12], r.z[12]);
                        break;
                    }
                const int turn = (toward(village, out0) + 2) & 3;
                const glm::vec2 h = extent(LandStructureKind::Market, turn);
                lots.push_back({village - h, village + h, village, cluster, LandStructureKind::Market});
                out.sites.push_back(PlanLandStructureAt(map, land, LandStructureKind::Market, village, turn, vh));
                out.sites.back().role = LandRole::Village;
                out.sites.back().cluster = cluster;
                out.sites.back().group = LandStructureGroup::Village;
            }
            static constexpr LandStructureKind kOrder[] = {
                LandStructureKind::Longhouse, LandStructureKind::Chapel, LandStructureKind::Smithy, LandStructureKind::House,
                LandStructureKind::House,     LandStructureKind::Garden,     LandStructureKind::House,  LandStructureKind::House,
                LandStructureKind::House,     LandStructureKind::Garden,     LandStructureKind::House,  LandStructureKind::House,
                LandStructureKind::House,     LandStructureKind::House,      LandStructureKind::Barn,   LandStructureKind::House,
                LandStructureKind::Garden,    LandStructureKind::Field,
            };
            size_t next = 0;
            for (int k = 12; k <= 110 && next < std::size(kOrder); k += 2)
                for (size_t n = 0; n < map.roads.size() && next < std::size(kOrder); ++n) {
                    const LandRoad& r = map.roads[n];
                    if (int(r.from) != villageIndex || size_t(k) + 1 >= r.x.size()) continue;
                    const glm::vec2 p = origin + glm::vec2(r.x[size_t(k)], r.z[size_t(k)]);
                    const glm::vec2 dir(r.x[size_t(k) + 1] - r.x[size_t(k) - 1], r.z[size_t(k) + 1] - r.z[size_t(k) - 1]);
                    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
                    if (len < 1.0e-3f) continue;
                    const glm::vec2 normal(-dir.y / len, dir.x / len);
                    const uint32_t hk = Hash3(int(n), k, 0x76696c, seed);
                    for (int side = 0; side < 2 && next < std::size(kOrder); ++side) {
                        const float sign = ((hk >> side) & 1u) != 0u ? 1.0f : -1.0f;
                        const LandStructureKind kind = kOrder[next];
                        const float depth = kRules[size_t(kind)].halfU;
                        for (const float front : {3.0f, 4.5f, 6.0f}) {
                            const glm::vec2 c = p + normal * (sign * (front + depth));
                            if (place(kind, c, toward(c, p), Hash32(hk + uint32_t(side)), cluster)) {
                                ++next;
                                break;
                            }
                        }
                    }
                }
            // The yards at the edge (settlements.md "Fences and hay"): a pen, a barn and a field the street did not take stand
            // behind the homes farthest from the plaza, each turned as its house, so its gate or door faces the house's back.
            {
                std::vector<size_t> homes;
                for (size_t s = 0; s < out.sites.size(); ++s)
                    if (out.sites[s].cluster == cluster && out.sites[s].kind == LandStructureKind::House) homes.push_back(s);
                std::sort(homes.begin(), homes.end(), [&](size_t a, size_t b) {
                    const float da = villageDistance(out.sites[a].at), db = villageDistance(out.sites[b].at);
                    return da != db ? da > db : a < b;
                });
                for (const LandStructureKind kind : {LandStructureKind::Pen, LandStructureKind::Barn, LandStructureKind::Field}) {
                    bool have = false;
                    for (const LandStructureSite& s : out.sites) have = have || (s.cluster == cluster && s.kind == kind);
                    for (size_t n = 0; n < homes.size() && !have; ++n) {
                        const glm::vec2 at = out.sites[homes[n]].at;
                        const int turn = out.sites[homes[n]].turn;
                        const float back = kRules[size_t(LandStructureKind::House)].halfU + 2.5f + kRules[size_t(kind)].halfU;
                        for (const float side : {0.0f, 3.0f, -3.0f}) {
                            const uint32_t hk = Hash32(vh + 0x79617264u + 131u * uint32_t(kind) + uint32_t(homes[n]));
                            if (place(kind, at + Turned(turn, {-back, side}), turn, hk, cluster)) {
                                have = true;
                                break;
                            }
                        }
                    }
                }
            }
            // The ring (settlements.md "The village ring"): a dry-stone wall round the middle of the village's sites, 8 m past
            // the farthest of them (62 m round at least), a gate where each route from the village crosses it, 8 arcs of it
            // as sites; the wayside sites keep out.
            {
                glm::vec2 lo(1.0e30f), hi(-1.0e30f);
                for (const LandStructureSite& s : out.sites)
                    if (s.cluster == cluster) {
                        lo = glm::min(lo, s.at - s.radius);
                        hi = glm::max(hi, s.at + s.radius);
                    }
                RingSpec ring;
                ring.centre = glm::floor(0.5f * (lo + hi) + 0.5f);
                // An ellipse of the sites' bounds' shape (40 m half axes at least), grown until every site's bounds lie
                // inside it, then 8 m more.
                ring.radii = glm::max(glm::vec2(40.0f), 0.5f * (hi - lo));
                // The ring's own distance: 1 on the ellipse.
                const auto fromCentre = [&](glm::vec2 p) {
                    const glm::vec2 d = (p - ring.centre) / ring.radii;
                    return std::sqrt(d.x * d.x + d.y * d.y);
                };
                float grow = 0.0f;
                for (const LandStructureSite& s : out.sites)
                    if (s.cluster == cluster)
                        for (const glm::vec2 c : {glm::vec2(-1.0f, -1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(1.0f, 1.0f)})
                            grow = std::max(grow, fromCentre(s.at + c * s.radius));
                ring.radii = ring.radii * std::max(grow, 1.0f) + 8.0f;
                for (const LandRoad& r : map.roads) {
                    for (size_t k = 0; k < r.x.size(); ++k) {
                        const glm::vec2 p = origin + glm::vec2(r.x[k], r.z[k]);
                        if (std::abs(fromCentre(p) - 1.0f) * std::min(ring.radii.x, ring.radii.y) < 12.0f) ring.clear.push_back(p);
                    }
                    if (int(r.from) != villageIndex) continue;
                    for (size_t k = 1; k < r.x.size(); ++k) {
                        const glm::vec2 p = origin + glm::vec2(r.x[k - 1], r.z[k - 1]), q = origin + glm::vec2(r.x[k], r.z[k]);
                        const float dp = fromCentre(p), dq = fromCentre(q);
                        if (dp < 1.0f && dq >= 1.0f) {
                            // Where the route crosses the ring, on the ring: its direction from the middle at the crossing.
                            const glm::vec2 x = p + (q - p) * ((1.0f - dp) / std::max(dq - dp, 1.0e-6f));
                            const glm::vec2 d = x - ring.centre;
                            ring.openings.push_back({ring.centre + d / fromCentre(x), r.trail ? 1.5f : 2.5f, !r.trail});
                            break;
                        }
                    }
                }
                // 8 arcs of 8 chords; a boundary that falls within 8 m of an opening moves on a chord, so no gate is cut.
                const auto& dirs = RingDirections();
                std::array<int, 9> bounds{};
                for (int a = 0; a < 8; ++a) {
                    int b = 8 * a;
                    for (int tries = 0; tries < 3; ++tries) {
                        const glm::vec2 v = ring.centre + dirs[size_t(b % kRingChords)] * ring.radii;
                        bool near = false;
                        for (const RingOpening& o : ring.openings)
                            near = near || (o.at.x - v.x) * (o.at.x - v.x) + (o.at.y - v.y) * (o.at.y - v.y) < 64.0f;
                        if (!near) break;
                        ++b;
                    }
                    bounds[size_t(a)] = b;
                }
                bounds[8] = bounds[0] + kRingChords;
                for (int a = 0; a < 8; ++a) {
                    ring.k0 = bounds[size_t(a)];
                    ring.k1 = bounds[size_t(a) + 1];
                    // The arc's site: its middle vertex, or the dry vertex nearest it.
                    glm::vec2 at(0.0f);
                    bool dry = false;
                    for (int step = 0; step <= ring.k1 - ring.k0 && !dry; ++step)
                        for (const int k : {(ring.k0 + ring.k1) / 2 + step, (ring.k0 + ring.k1) / 2 - step}) {
                            if (dry || k < ring.k0 || k > ring.k1) continue;
                            at = ring.centre + dirs[size_t(k % kRingChords)] * ring.radii;
                            dry = LandWaterLevel(map, land, at.x, at.y) <= kNoLandWater;
                        }
                    if (!dry) continue;
                    LandStructureSite site;
                    site.kind = LandStructureKind::VillageWall;
                    site.at = glm::floor(at / vs + 0.5f) * vs;
                    site.turn = toward(ring.centre, at);
                    Builder builder(map, land, site);
                    builder.SetRing(&ring);
                    builder.Build(Hash32(vh + 0x72696e67u));
                    if (site.plan.records.empty()) continue;
                    // Hollowkeep's 30 m and its approach stay clear, as for every site.
                    if (map.site.placed) {
                        const glm::vec2 k = site.at - keep;
                        if (std::sqrt(k.x * k.x + k.y * k.y) < castle + site.radius) continue;
                        const glm::vec2 q = site.at - gate;
                        const float along = q.x * axis.x + q.y * axis.y, across = q.x * -axis.y + q.y * axis.x;
                        if (along > -20.0f - site.radius && along < 100.0f + site.radius && std::abs(across) < 50.0f + site.radius) continue;
                        if (meetsFort(site.at - site.radius, site.at + site.radius)) continue;
                    }
                    const glm::vec2 h = glm::vec2(site.radius);
                    lots.push_back({site.at - h, site.at + h, site.at, cluster, LandStructureKind::VillageWall});
                    site.role = LandRole::Village;
                    site.cluster = cluster;
                    site.group = LandStructureGroup::Village;
                    out.sites.push_back(std::move(site));
                }
                points.push_back({ring.centre, std::max(ring.radii.x, ring.radii.y) + 12.0f});
            }
        }

        // The goblin dungeon (land.md "The goblin dungeon ([land-7c])"): in the cave's chamber, its front turned from the mouth
        // into the hill, unless its rooms would reach Hollowkeep's 30 m; the wayside sites keep clear of its rooms.
        if (map.cave.placed) {
            const glm::vec2 mouth = origin + glm::vec2(map.cave.x[0], map.cave.z[0]), chamber = origin + glm::vec2(map.cave.x[1], map.cave.z[1]);
            const glm::vec2 d = chamber - mouth;
            const int turn = std::abs(d.x) >= std::abs(d.y) ? (d.x >= 0.0f ? 0 : 2) : (d.y >= 0.0f ? 1 : 3);
            LandStructureSite dungeon = PlanLandStructureAt(map, land, LandStructureKind::GoblinDungeon, chamber, turn, Hash32(seed + 0x676f62u));
            const glm::vec2 k = dungeon.at - keep;
            const glm::vec2 dlo = glm::vec2(float(dungeon.min.x), float(dungeon.min.z)) * vs, dhi = glm::vec2(float(dungeon.max.x), float(dungeon.max.z)) * vs;
            if (!map.site.placed || (std::sqrt(k.x * k.x + k.y * k.y) >= castle + dungeon.radius && !meetsFort(dlo, dhi))) {
                const int cluster = open(LandRole::Dungeon, regionAt(chamber));
                out.sites.push_back(std::move(dungeon));
                LandStructureSite& site = out.sites.back();
                site.role = LandRole::Dungeon;
                site.cluster = cluster;
                site.group = LandStructureGroup::Dungeon;
                const glm::vec2 lo = glm::vec2(float(site.min.x), float(site.min.z)) * vs, hi = glm::vec2(float(site.max.x), float(site.max.z)) * vs;
                lots.push_back({lo, hi, site.at, cluster, LandStructureKind::GoblinDungeon});
                points.push_back({site.at + Turned(turn, {13.5f, 0.0f}), 24.0f});
            }
        }

        // Wayposts: a waystone beside each junction and crossing; at a dry junction a well across the route.
        for (size_t w = 0; w < wayposts.size(); ++w) {
            const RoutePoint& p = wayposts[w];
            if (villageDistance(p.at) < 120.0f || used(LandRole::Waypost, regionAt(p.at)) >= 4) continue;
            const uint32_t hk = Hash3(int(w), 0, 0x7770, seed);
            const glm::vec2 normal(-p.dir.y, p.dir.x);
            const float sign = (hk & 1u) != 0u ? 1.0f : -1.0f;
            const size_t sites = out.sites.size(), lotCount = lots.size();
            const int cluster = open(LandRole::Waypost, regionAt(p.at));
            bool stone = false;
            for (int k = 0; k < 4 && !stone; ++k) {
                const glm::vec2 c = p.at + normal * ((k & 1 ? -sign : sign) * (k < 2 ? 4.5f : 6.0f));
                stone = place(LandStructureKind::Waystone, c, toward(c, p.at), hk, cluster);
            }
            if (!stone) {
                drop(cluster, sites, lotCount);
                continue;
            }
            bool river = false;
            if (!p.crossing && waterNear(p.at, river) > 1.0e8f)
                for (int k = 0; k < 4; ++k) {
                    const glm::vec2 c = p.at - normal * (sign * 6.0f) + p.dir * (k < 2 ? 0.0f : (k == 2 ? 6.0f : -6.0f)) - normal * (k == 1 ? sign * 2.0f : 0.0f);
                    if (place(LandStructureKind::Well, c, toward(c, p.at), Hash32(hk + 7u), cluster)) break;
                }
        }

        // A hamlet: a well, 2-5 houses round it facing it, a chime tower, gardens behind 2 houses and a field.
        {
            const auto idx = candidates(
                [&](const Spot& s) {
                    return (s.biome == LandBiome::Grassland || (s.wood >= 2 && s.wood <= 6)) && s.relief <= 2.0f && s.road <= 40.0f && s.village >= 250.0f;
                },
                [](const Spot& s) { return s.relief; });
            for (const uint32_t n : idx) {
                const Spot& s = spots[n];
                if (used(LandRole::Hamlet, s.region) >= 1) continue;
                const size_t sites = out.sites.size(), lotCount = lots.size();
                const int cluster = open(LandRole::Hamlet, s.region);
                if (!place(LandStructureKind::Well, s.at, roadTurn(s.at), s.hash, cluster)) {
                    drop(cluster, sites, lotCount);
                    continue;
                }
                const glm::vec2 well = out.sites.back().at;
                int houses = 0, gardens = 0;
                // The 4 sides first, then the 4 corners; each house's front to the well.
                for (int k = 0; k < 8 && houses < 5; ++k) {
                    const int d = (k < 4 ? 2 * k : 2 * (k - 4) + 1);
                    const glm::vec2 dir(kDir8[d][0], kDir8[d][1]);
                    const glm::vec2 c = well + dir * (k < 4 ? 11.0f : 15.0f);
                    const int turn = toward(c, well);
                    if (!place(LandStructureKind::House, c, turn, Hash32(s.hash + 31u * uint32_t(k)), cluster)) continue;
                    ++houses;
                    if (gardens < 2 && place(LandStructureKind::Garden, c + Turned(turn, {-10.0f, 0.0f}), turn, Hash32(s.hash + 97u * uint32_t(k)), cluster))
                        ++gardens;
                }
                if (houses < 2) {
                    drop(cluster, sites, lotCount);
                    continue;
                }
                for (int k = 0; k < 4; ++k) {
                    const glm::vec2 c = well + glm::vec2(kDir8[2 * k + 1][0], kDir8[2 * k + 1][1]) * 9.0f;
                    if (place(LandStructureKind::ChimeTower, c, toward(c, well), Hash32(s.hash + 401u), cluster)) break;
                }
                for (int k = 0; k < 8; ++k) {
                    const glm::vec2 dir(kDir8[k][0], kDir8[k][1]);
                    const glm::vec2 c = well + dir * 34.0f;
                    if (place(LandStructureKind::Field, c, toward(c, well), Hash32(s.hash + 503u), cluster)) break;
                }
            }
        }

        // A farm: a farmhouse to the road, a garden beside it, 1-2 fields and a pen behind it.
        const auto farmSpot = [&](const Spot& s) {
            return s.biome == LandBiome::Grassland && s.relief <= 1.5f && s.water <= 36.0f && s.road >= 15.0f && s.road <= 60.0f && s.village >= 150.0f;
        };
        {
            const auto idx = candidates(farmSpot, [](const Spot& s) { return s.relief; });
            for (const uint32_t n : idx) {
                const Spot& s = spots[n];
                if (used(LandRole::Farm, s.region) >= 2) continue;
                const size_t sites = out.sites.size(), lotCount = lots.size();
                const int cluster = open(LandRole::Farm, s.region);
                const int turn = roadTurn(s.at);
                if (!place(LandStructureKind::House, s.at, turn, s.hash, cluster)) {
                    drop(cluster, sites, lotCount);
                    continue;
                }
                const glm::vec2 house = out.sites.back().at;
                const float side = (s.hash & 2u) != 0u ? 1.0f : -1.0f;
                for (const float sv : {side, -side})
                    if (place(LandStructureKind::Garden, house + Turned(turn, {0.0f, sv * 12.0f}), turn, Hash32(s.hash + 3u), cluster)) break;
                int fields = 0;
                for (const float fv : {0.0f, 18.0f, -18.0f})
                    if (fields < 1 + int(s.hash >> 8 & 1u) && place(LandStructureKind::Field, house + Turned(turn, {-15.0f, fv}), turn, Hash32(s.hash + 5u + uint32_t(fields)), cluster))
                        ++fields;
                for (const float sv : {-side, side})
                    if (place(LandStructureKind::Pen, house + Turned(turn, {-2.0f, sv * 12.0f}), turn, Hash32(s.hash + 9u), cluster)) break;
                for (const glm::vec2 b : {glm::vec2(-2.0f, -side * 23.0f), glm::vec2(-2.0f, side * 23.0f), glm::vec2(-30.0f, 0.0f)})
                    if (place(LandStructureKind::Barn, house + Turned(turn, b), turn, Hash32(s.hash + 11u), cluster)) break;
            }
        }

        // A burned farm of the Unmaking: a farmstead or a burned row to the road on farm land (other spots: by hash).
        singles(LandRole::BurnedFarm, 2, candidates([&](const Spot& s) { return farmSpot(s) && s.village >= 200.0f; }, [](const Spot& s) { return float(s.hash >> 8); }),
                [](const Spot& s) { return (s.hash & 1u) != 0u ? LandStructureKind::Farmstead : LandStructureKind::BurnedRow; },
                [&](LandStructureKind, glm::vec2 c) { return roadTurn(c); }, LandStructureKind::Farmstead);
        // A lookout on a hill over a road: a hill tower on a slope, else a tower stump.
        singles(LandRole::Lookout, 2,
                candidates([](const Spot& s) { return s.rise >= 4.0f && s.relief <= 6.0f && s.road >= 30.0f && s.road <= 150.0f; },
                           [](const Spot& s) { return -s.rise; }),
                [](const Spot& s) { return s.relief >= 1.5f ? LandStructureKind::HillTower : LandStructureKind::TowerStump; },
                [&](LandStructureKind kind, glm::vec2 c) { return kind == LandStructureKind::HillTower ? downhill(c) : roadTurn(c); },
                LandStructureKind::TowerStump);
        // A woodcutter's camp at a forest edge within reach of a route.
        singles(LandRole::Woodcutter, 2,
                candidates([](const Spot& s) { return s.wood >= 1 && s.wood <= 7 && s.relief <= 2.0f && s.road <= 80.0f && s.village >= 120.0f; },
                           [](const Spot& s) { return s.road + 10.0f * float(s.wood > 4 ? s.wood - 4 : 4 - s.wood); }),
                [](const Spot&) { return LandStructureKind::WoodcutterCamp; }, [&](LandStructureKind, glm::vec2 c) { return roadTurn(c); },
                LandStructureKind::WoodcutterCamp);
        // A shepherd's hut on pasture slopes far from roads.
        singles(LandRole::Shepherd, 2,
                candidates([](const Spot& s) { return s.biome == LandBiome::Grassland && s.relief >= 1.0f && s.relief <= 3.0f && s.road >= 40.0f; },
                           [](const Spot& s) { return -s.road; }),
                [](const Spot&) { return LandStructureKind::ShepherdHut; }, [&](LandStructureKind, glm::vec2 c) { return downhill(c); },
                LandStructureKind::ShepherdHut);
        // An old site on a rise far from every road: a stone ring, then a ruined hall.
        singles(LandRole::OldSite, 2,
                candidates([](const Spot& s) { return s.rise >= 2.0f && s.road >= 80.0f; }, [](const Spot& s) { return -s.road; }),
                [&](const Spot& s) { return used(LandRole::OldSite, s.region) == 0 ? LandStructureKind::StoneRing : LandStructureKind::RuinedHall; },
                [&](LandStructureKind, glm::vec2 c) { return roadTurn(c); }, LandStructureKind::StoneRing);
        // A border wall on a ridge far from roads, across the slope.
        singles(LandRole::Border, 2,
                candidates([](const Spot& s) { return s.rise >= 4.0f && s.relief <= 3.0f && s.road >= 60.0f; }, [](const Spot& s) { return -s.rise; }),
                [](const Spot&) { return LandStructureKind::WallRun; }, [&](LandStructureKind, glm::vec2 c) { return downhill(c); }, LandStructureKind::WallRun);

        // A summit lookout near the village (the owner's hot fix of 2026-12-04): on the highest spot within 300 m of the
        // village point where one fits, a hill tower, else a chime tower, else a tower stump; tried at the spot and 4 and
        // 8 m round it.
        if (village.x < 1.0e8f) {
            groundCap = 120.0f;
            const auto idx = candidates([](const Spot& s) { return s.village <= 300.0f && s.village >= 60.0f; },
                                        [&](const Spot& s) { return -ground(s.at); });
            bool placed = false;
            for (size_t n = 0; n < idx.size() && n < 64 && !placed; ++n) {
                const Spot& s = spots[idx[n]];
                const size_t sites = out.sites.size(), lotCount = lots.size();
                const int cluster = open(LandRole::Lookout, s.region);
                for (const LandStructureKind kind : {LandStructureKind::HillTower, LandStructureKind::ChimeTower, LandStructureKind::TowerStump}) {
                    for (int k = 0; k < 17 && !placed; ++k) {
                        const glm::vec2 c = k == 0 ? s.at : s.at + glm::vec2(kDir8[(k - 1) % 8][0], kDir8[(k - 1) % 8][1]) * (k <= 8 ? 4.0f : 8.0f);
                        const int turn = kind == LandStructureKind::HillTower ? downhill(c) : toward(c, village);
                        placed = place(kind, c, turn, Hash32(s.hash + 0x73756du), cluster);
                        // The top 2 m under the build ceiling (128 m) stay clear.
                        if (placed && float(out.sites.back().max.y) * vs > 126.0f) {
                            out.sites.pop_back();
                            lots.pop_back();
                            placed = false;
                        }
                    }
                    if (placed) break;
                }
                if (!placed) drop(cluster, sites, lotCount);
            }
            groundCap = 80.0f;
        }

        // The index: each site under every cell its voxel bounds meet.
        out.bucket = std::max(1, int(std::floor(32.0f / vs)));
        if (!out.sites.empty()) {
            glm::ivec2 lo(INT32_MAX), hi(INT32_MIN);
            const auto cellOf = [&](int v) { return v >= 0 ? v / out.bucket : -((-v + out.bucket - 1) / out.bucket); };
            for (const LandStructureSite& s : out.sites) {
                lo = glm::min(lo, glm::ivec2(cellOf(s.min.x), cellOf(s.min.z)));
                hi = glm::max(hi, glm::ivec2(cellOf(s.max.x - 1), cellOf(s.max.z - 1)));
            }
            out.cellMin = lo;
            out.cells = hi - lo + 1;
            out.index.resize(size_t(out.cells.x) * size_t(out.cells.y));
            for (uint32_t n = 0; n < out.sites.size(); ++n) {
                const LandStructureSite& s = out.sites[n];
                for (int cz = cellOf(s.min.z); cz <= cellOf(s.max.z - 1); ++cz)
                    for (int cx = cellOf(s.min.x); cx <= cellOf(s.max.x - 1); ++cx)
                        out.index[size_t(cx - lo.x) + size_t(cz - lo.y) * size_t(out.cells.x)].push_back(n);
            }
        }
        return out;
    }

    uint64_t LandStructuresHash(const LandStructures& structures) {
        uint64_t h = Mix(0x77617973ull ^ structures.sites.size());
        const auto put = [&](uint64_t v) { h = Mix(h ^ v) + 0x9e3779b97f4a7c15ull; };
        for (const LandStructureSite& s : structures.sites) {
            put(uint64_t(s.kind) | uint64_t(uint32_t(s.turn)) << 8);
            for (const float f : {s.at.x, s.at.y, s.ground, s.radius}) put(std::bit_cast<uint32_t>(f));
            put(FortPlanHash(s.plan));
        }
        return h;
    }

    void LandStructuresIn(const LandStructures& structures, int x0, int z0, int x1, int z1, std::vector<uint32_t>& out) {
        out.clear();
        if (structures.index.empty()) return;
        const int b = structures.bucket;
        const auto cellOf = [b](int v) { return v >= 0 ? v / b : -((-v + b - 1) / b); };
        const int cx0 = std::max(cellOf(x0) - structures.cellMin.x, 0), cx1 = std::min(cellOf(x1 - 1) - structures.cellMin.x, structures.cells.x - 1);
        const int cz0 = std::max(cellOf(z0) - structures.cellMin.y, 0), cz1 = std::min(cellOf(z1 - 1) - structures.cellMin.y, structures.cells.y - 1);
        for (int cz = cz0; cz <= cz1; ++cz)
            for (int cx = cx0; cx <= cx1; ++cx)
                for (const uint32_t n : structures.index[size_t(cx) + size_t(cz) * size_t(structures.cells.x)]) {
                    const LandStructureSite& s = structures.sites[n];
                    if (s.max.x <= x0 || s.min.x >= x1 || s.max.z <= z0 || s.min.z >= z1) continue;
                    out.push_back(n);
                }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }

    bool LandStructureRows(const LandStructures& structures, int x0, int z0, int x1, int z1, int& lo, int& hi) {
        std::vector<uint32_t> near;
        LandStructuresIn(structures, x0, z0, x1, z1, near);
        bool any = false;
        for (const uint32_t n : near) {
            int a = 0, b = 0;
            if (!FortRows(structures.sites[n].plan, x0, z0, x1, z1, a, b)) continue;
            lo = any ? std::min(lo, a) : a;
            hi = any ? std::max(hi, b) : b;
            any = true;
        }
        return any;
    }

    bool NearLandStructure(const LandStructures& structures, float voxelSize, float x, float z, float margin) {
        if (structures.index.empty()) return false;
        const int vx0 = int(std::floor((x - margin) / voxelSize)), vx1 = int(std::floor((x + margin) / voxelSize)) + 1;
        const int vz0 = int(std::floor((z - margin) / voxelSize)), vz1 = int(std::floor((z + margin) / voxelSize)) + 1;
        std::vector<uint32_t> near;
        LandStructuresIn(structures, vx0, vz0, vx1, vz1, near);
        return !near.empty();
    }

    void StampLandStructures(const LandStructures& structures, const WorldMaterials& materials, float voxelSize, const glm::ivec3& coord,
                             const float* ground, Chunk& chunk) {
        std::vector<uint32_t> near;
        const glm::ivec3 c0 = coord * kChunkSize;
        LandStructuresIn(structures, c0.x, c0.z, c0.x + kChunkSize, c0.z + kChunkSize, near);
        for (const uint32_t n : near) {
            const LandStructureSite& s = structures.sites[n];
            if (s.max.y <= c0.y || s.min.y >= c0.y + kChunkSize) continue;
            StampFort(s.plan, materials, voxelSize, coord, ground, chunk);
        }
    }
}
