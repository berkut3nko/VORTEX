module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The summit tower (engine/docs/design/summit-tower.md): a square keep of 24 x 24 m on the landmark, hollow inside: one
// open shaft from its floor to the sky, and a spiral stair along its inner walls, two turns to the walkway on the walls'
// top. Each break in the stair is a section of the course: one movement spell (or the sliding slabs' timing) crosses it.
// Its frame: (u, v) in [0, 20] over the shaft inside the walls, u to the front (the door), turned in quarter turns like
// every structure; heights over the shaft's floor. The records and the course come from the same constants, so the
// guide's boxes always match the stone.

namespace vortex::voxel {

    namespace {

        constexpr float kIn = 20.0f, kWall = 2.0f;  // the shaft and the walls
        constexpr float kStair = 3.0f;              // the stair's width from the wall
        constexpr float kDeck = 1.0f;               // a landing's thickness
        constexpr float kRun = 0.5f, kRise = 0.25f; // a step: 0.5 m deep, 0.25 m high (under the 0.35 m step height)
        constexpr float kParapet = 1.5f, kMerlon = 0.75f, kTurret = 4.0f;
        constexpr float kSlabDepth = 1.75f;         // a sliding slab, from the wall into the shaft (its travel)
        constexpr float kSlabThick = 0.5f;

        struct Rect {
            float u0, v0, u1, v1;
        };

        // Heights of the landings over the shaft's floor (summit-tower.md "The course").
        // Turn 1, the moves learnt with room to spare; a fall from its first two sections stays under the 8 m of fall
        // damage (fight.md).
        constexpr float kSlabsA = 1.75f;            // 1: the sliding stair, over a jump and a step from the floor
        constexpr float kSW1 = 4.0f;
        constexpr float kDashA = 4.5f;              // 2: Dash over 7.5 m (a running jump covers 6.9), landing 3 voxels lower
        constexpr float kNW1 = kDashA - 0.375f;     // 3: Updraft beside a ledge 6.875 m up (over Rising Spire's 6 m)
        constexpr float kLedge = kNW1 + 6.875f;
        constexpr float kNE1 = kLedge + 3.375f;     // 4: Rising Spire stairs up a sheer wall of 3.375 m (stairs reach 6 m)
                                                    // 5: a Rising Spire bridge over 8 m, level
        // Turn 2, the Ascent's trial line: the same moves at the edge of their reach.
        constexpr float kSlabsB = kNE1 + 1.0f;      // 6: the sliding stair as a wave
        constexpr float kSW2 = kSlabsB + 3.0f;      // 7: Meteor Leap over 9.75 m and 3.5 m up
        constexpr float kNW2 = kSW2 + 3.5f;
        constexpr float kStepUp = 0.5f;             // 8: Dash twice over pits of 8 m and 7 m, a chain: each leg lands lower
                                                    //    than a dash drops (0.44 m), so the second goes over the slab
        constexpr float kNE2 = kNW2 - 0.625f;       //    ... the landing
        constexpr float kLedge9 = kNE2 + 3.375f;    // 9: Updraft twice: the pad's Lift stops under the walkway, the feet
        constexpr float kR = kNE2 + 6.875f;         //    hover over a ledge beside it; the ledge's Lift rises to the top

        // The boxes in the shaft's frame.
        constexpr Rect kAll{0.0f, 0.0f, kIn, kIn};
        constexpr Rect kSlotA{7.5f, -kSlabDepth, 13.5f, 0.0f};     // the wall's slot the first slabs slide into
        constexpr Rect kSlotB{9.0f, -kSlabDepth, 15.0f, 0.0f};
        constexpr float kGapA0 = 4.0f, kGapA1 = 11.5f;             // the first Dash's gap along v
        constexpr Rect kPad{0.75f, 17.75f, 2.25f, 19.25f};         // the Updraft's gold pad, the north-west corner
        constexpr Rect kLedgeR{3.25f, 17.0f, 10.0f, kIn};          // the ledge over it, the stairs' run
        constexpr Rect kWallS{10.0f, 17.0f, 11.0f, kIn};           // the stairs' sheer wall (face at u 10)
        constexpr float kBridge0 = 9.0f, kBridge1 = 17.0f;         // the bridge's gap along v on the east side
        constexpr float kLip = 3.0f, kLeapLand = 12.75f;           // the leap: from v 3 to v 12.75
        constexpr float kLeg = 8.0f, kLegB = 7.0f;                // the double dash: two pits, a 0.875 m slab between
        constexpr float kPitA0 = 2.5f,  kPitA1 = kPitA0 + kLeg, kPitB0 = kPitA1 + 0.875f, kPitB1 = kPitB0 + kLegB;
        constexpr Rect kPad9{17.0f, 12.5f, kIn, 15.5f};            // the last Updraft's pad, the walkway over it
        constexpr Rect kLedge9R{17.0f, 8.0f, kIn, 11.0f};          // the ledge beside it, 1.5 m off; open to the sky

        // [trap-1] The traps (traps.md): swinging blades over the plain flights after the sliding stairs, crumbling blocks in
        // the corner after the first flight (a fall of 4 m to the floor) and in the corner after the bridge.
        /// A blade over a flight down -u (its first step from `a`, its first top `h` + kRise): where it hangs, its cycle.
        struct BladeAt {
            float u, a, h;
            uint16_t period, phase;
        };
        constexpr std::array<BladeAt, 3> kBlades = {{
            {4.75f, 7.5f, kSlabsA, 180, 0},    // turn 1, after the first slabs: one blade, a swing of 1.5 s
            {5.5f, kSlotB.u0, kSlabsB, 144, 0},   // turn 2, after the wave: two blades, swings of 1.2 s, a quarter apart
            {3.75f, kSlotB.u0, kSlabsB, 144, 36},
        }};
        constexpr float kBladeV = 1.75f;       // the pivot over the stair, from the wall
        constexpr float kBladeArm = 2.5f, kBladeHead = 0.75f, kBladeLen = 1.25f, kBladeThick = 0.25f;
        constexpr float kBladeClear = 0.375f;  // the head's bottom over the highest step under it
        constexpr uint16_t kBladeSwing = 364;  // 32 degrees each way: the head stays a voxel off the wall
        constexpr float kCrumble = 0.75f, kCrumbleSide = 1.5f, kCrumbleDrop = 3.0f;

        /// The top of the step of a flight down -u (from `a`, first top `h` + kRise) under `u`.
        float FlightTop(float a, float h, float u) { return h + kRise * (std::floor((a - u) / kRun) + 1.0f); }
        /// The blade's pivot over the shaft's floor: its head's bottom kBladeClear over the highest step under it.
        float BladePivot(const BladeAt& b) { return FlightTop(b.a, b.h, b.u - 0.5f * kBladeLen) + kBladeClear + kBladeHead + kBladeArm; }

        /// The shaft's frame turned into the world: (u, v) in metres, heights over the floor.
        struct Frame {
            glm::vec2 at{0.0f};
            int turn = 0;
            float floor = 0.0f;
            glm::vec2 W(float u, float v) const { return at + landbuild::Turned(turn, {u - 0.5f * kIn, v - 0.5f * kIn}); }
            glm::vec3 P(float u, float v, float h) const {
                const glm::vec2 p = W(u, v);
                return {p.x, floor + h, p.y};
            }
            TowerBox Box(const Rect& r, float h0, float h1) const {
                const glm::vec2 a = W(r.u0, r.v0), b = W(r.u1, r.v1);
                return {glm::vec3(std::min(a.x, b.x), floor + h0, std::min(a.y, b.y)), glm::vec3(std::max(a.x, b.x), floor + h1, std::max(a.y, b.y))};
            }
        };

        /// A light on the wall: where it hangs (u, v on the wall's inner face, h) and the face's normal into the shaft.
        struct Sconce {
            float u, v, h;
            float nu, nv;
        };
        /// One on the wall beside each section's start, and one high in the middle of each wall.
        constexpr std::array<Sconce, 13> kSconces = {{
            {15.0f, 0.0f, 3.5f, 0.0f, 1.0f},          // 1, the south wall
            {0.0f, 2.0f, 6.75f, 1.0f, 0.0f},          // 2, the west wall
            {0.0f, 15.5f, 6.5f, 1.0f, 0.0f},          // 3
            {4.5f, kIn, 13.25f, 0.0f, -1.0f},         // 4, the north wall
            {kIn, 18.0f, 17.25f, -1.0f, 0.0f},        // 5, the east wall
            {16.0f, 0.0f, 18.25f, 0.0f, 1.0f},        // 6
            {0.0f, 1.5f, 21.25f, 1.0f, 0.0f},         // 7
            {1.5f, kIn, 25.25f, 0.0f, -1.0f},         // 8
            {kIn, 18.5f, 24.5f, -1.0f, 0.0f},         // 9
            {5.0f, 0.0f, 9.0f, 0.0f, 1.0f},           // the shaft
            {0.0f, 7.0f, 12.0f, 1.0f, 0.0f},
            {14.0f, kIn, 20.0f, 0.0f, -1.0f},
            {kIn, 14.0f, 9.0f, -1.0f, 0.0f},
        }};

        class TowerRecords {
        public:
            TowerRecords(LandStructureSite& site, const WorldMaterials& m, float vs) : m_Site(site), m(m), vs(vs) {
                f.at = site.at;
                f.turn = site.turn;
                f.floor = site.ground;
            }

            void Build(float footing) {
                const float F = f.floor;
                const uint8_t granite = landbuild::Or(m.granite, m.stone), core = landbuild::Or(m.bedrock, granite);
                const uint8_t marker = landbuild::Or(m.graniteDamp, granite), pad = landbuild::Or(m.gold, marker);
                const uint8_t trim = landbuild::Or(m.graniteQuoin, granite);
                const uint8_t iron = landbuild::Or(m.iron, granite), flame = landbuild::Or(m.torch, iron);
                const float top = kR;   // the walls' top: the walkway's floor
                // The plinth under the shaft's floor, a bedrock core in it.
                Box({0.0f, 0.0f, kIn, kIn}, footing, F, granite);
                Box({0.5f, 0.5f, kIn - 0.5f, kIn - 0.5f}, footing, F - 0.5f, core);
                // The walls: 0.5 m of granite on each face round 1 m of bedrock, from the footing to the top.
                for (const Rect& r : WallRing(0.0f)) Box(r, footing, F + top, granite);
                for (const Rect& r : WallRing(0.5f)) Box(r, footing, F + top - 0.5f, core);
                // The shaft's air: the summit's ground inside is cut down to the floor, open to the sky.
                Box(kAll, F, F + top + kParapet + kMerlon + 1.0f, 0);
                // The step out of the door onto the trail, the ground over it cut away.
                Box({kIn + kWall, 8.0f, kIn + kWall + 2.5f, 12.0f}, footing, F, granite);
                Box({kIn + kWall, 8.0f, kIn + kWall + 3.0f, 12.0f}, F, F + 3.5f, 0);
                // String courses a voxel proud: the turns read from outside.
                // Over 7 m: on a slope of 30 degrees the ground rises that far beside the walls.
                for (const float h : {kLedge, kSW2, kLedge9}) Course(F + h - 0.375f, F + h - 0.125f, trim);

                // Turn 1. 1: steps up the south wall, three sliding slabs (mechanisms: their place is air), steps on.
                Flight(17.0f, kSlabsA - 7.0f * kRise, 7, true, -1.0f, 0.0f, kStair);
                Box(kSlotA, F + kSlabsA - kSlabThick, F + kSlabsA, 0);
                Flight(7.5f, kSlabsA, 9, true, -1.0f, 0.0f, kStair);
                // The corner is the crumbling blocks (mechanisms: their place is air).
                // 2: two steps up the west wall to the Dash's edge; the gap; the landing 3 voxels lower.
                Flight(kStair, kSW1, 2, false, 1.0f, 0.0f, kStair);
                Deck(kNW1, {{0.0f, kGapA1, kStair, kIn}});
                // 3 and 4: the ledge over the Updraft's corner and the stairs' run; the sheer wall; the north side on.
                Deck(kLedge, {kLedgeR});
                Slab(kWallS, kLedge - kDeck, kNE1);
                Deck(kNE1, {{kWallS.u1, 17.0f, kIn, kIn}});
                // 5: the bridge's gap down the east side; its far side and the south-east corner.
                Deck(kNE1, {{17.0f, kStair, kIn, kBridge0}});   // the south-east corner: crumbling blocks
                // Turn 2. 6: steps, the second slabs, steps up the south wall.
                Flight(17.0f, kNE1, 4, true, -1.0f, 0.0f, kStair);
                Box(kSlotB, F + kSlabsB - kSlabThick, F + kSlabsB, 0);
                Flight(kSlotB.u0, kSlabsB, 12, true, -1.0f, 0.0f, kStair);
                Deck(kSW2, {{0.0f, 0.0f, kStair, kStair}});
                // 7: the leap's gap up the west side; the landing and the north-west corner, a step at the dash's edge.
                Deck(kNW2, {{0.0f, kLeapLand, kStair, 17.0f}, {0.0f, 17.0f, kPitA0, kIn}});
                Box({0.0f, 17.0f, kPitA0, kIn}, F + kNW2, F + kNW2 + kStepUp, granite);
                // 8: the two pits along the north side, the slab between them, the landing in the north-east corner.
                Deck(kNW2, {{kPitA1, 17.0f, kPitB0, kIn}});
                Deck(kNE2, {{kPitB1, 17.0f, kIn, kIn}});
                // 9: the landing down the east side to the pad's edge; the ledge 1.5 m past it, 0.75 m thick (a
                // stone ledge that carries itself off the wall, not a thin slab).
                Deck(kNE2, {{17.0f, kPad9.v0, kIn, 17.0f}});
                Slab(kLedge9R, kLedge9 - 0.75f, kLedge9);
                // The walkway on the walls' top: the stair's width round the shaft, over the last pad (its ceiling), open
                // over the ledge.
                Deck(kR, {{0.0f, 0.0f, kStair, kIn}, {kStair, 17.0f, 17.0f, kIn}, {kStair, 0.0f, kIn, kStair}, {17.0f, kStair, kIn, kLedge9R.v0},
                          {17.0f, kLedge9R.v1, kIn, kIn}});

                // [trap-1] The blades' beams: an iron bar out of the south wall over the stair, the pivot under its end.
                for (const BladeAt& b : kBlades) {
                    Box({b.u - 0.125f, 0.0f, b.u + 0.125f, kBladeV + 0.125f}, F + BladePivot(b), F + BladePivot(b) + 0.25f, iron);
                    m_Site.plan.records.back().trim |= FortTrim_Free;   // held by the wall at one end only
                }

                // The marks: the gold pads, damp granite on the stairs' wall, trim at the edges to dash or leap from.
                Box(kPad, F + kNW1 - vs, F + kNW1, pad);
                Box({kPad9.u0 + 0.75f, kPad9.v0 + 0.75f, kPad9.u1 - 0.75f, kPad9.v1 - 0.75f}, F + kNE2 - vs, F + kNE2, pad);
                Box({kWallS.u0, 17.5f, kWallS.u0 + vs, 19.5f}, F + kLedge, F + kNE1, marker);
                Box({0.0f, kGapA0 - 0.25f, kStair, kGapA0}, F + kDashA - vs, F + kDashA, trim);
                Box({17.0f, kBridge1, kIn, kBridge1 + 0.25f}, F + kNE1 - vs, F + kNE1, trim);
                Box({0.0f, kLip - 0.25f, kStair, kLip}, F + kSW2 - vs, F + kSW2, trim);
                Box({kPitA0 - 0.25f, 17.0f, kPitA0, kIn}, F + kNW2 + kStepUp - vs, F + kNW2 + kStepUp, trim);

                // The door to the trail and the arrow slits (0.375 m: no one fits through).
                Box({kIn - 0.25f, 8.5f, kIn + kWall + 0.25f, 11.5f}, F, F + 3.5f, 0);
                Box({kIn, 8.25f, kIn + kWall, 8.5f}, F, F + 3.75f, trim);
                Box({kIn, 11.5f, kIn + kWall, 11.75f}, F, F + 3.75f, trim);
                Box({kIn, 8.25f, kIn + kWall, 11.75f}, F + 3.5f, F + 3.75f, trim);
                const std::array<std::array<float, 2>, 5> slits = {{{5.0f, 7.0f}, {10.0f, 12.0f}, {15.5f, 17.5f}, {20.5f, 22.5f}, {24.5f, 26.5f}}};
                for (const auto& s : slits)
                    for (const float a : {6.0f, 14.0f}) {
                        const float a0 = a - 0.1875f, a1 = a + 0.1875f;
                        Box({-kWall, a0, 0.0f, a1}, F + s[0], F + s[1], 0);
                        Box({kIn, a0, kIn + kWall, a1}, F + s[0], F + s[1], 0);
                        Box({a0, -kWall, a1, 0.0f}, F + s[0], F + s[1], 0);
                        Box({a0, kIn, a1, kIn + kWall}, F + s[0], F + s[1], 0);
                    }

                // The top: a parapet on the walls' outer 0.75 m with merlons (crenels 0.75 m high: no one fits through) and
                // 4 corner turrets of 3 x 3 m.
                const float o = -kWall, e = kIn + kWall, p = 0.75f;
                for (const Rect& r : {Rect{o, o, e, o + p}, Rect{o, e - p, e, e}, Rect{o, o + p, o + p, e - p}, Rect{e - p, o + p, e, e - p}})
                    Box(r, F + top, F + top + kParapet, granite);
                for (int side = 0; side < 4; ++side)
                    for (float a = o + 3.0f; a + 1.25f <= e - 3.0f + 0.01f; a += 2.0f) {
                        const float a1 = a + 1.25f;
                        const Rect r = side == 0 ? Rect{a, o, a1, o + p} : side == 1 ? Rect{a, e - p, a1, e} : side == 2 ? Rect{o, a, o + p, a1} : Rect{e - p, a, e, a1};
                        Box(r, F + top + kParapet, F + top + kParapet + kMerlon, granite);
                    }
                for (const float cu : {o, e - 3.0f})
                    for (const float cv : {o, e - 3.0f}) {
                        Box({cu, cv, cu + 3.0f, cv + 3.0f}, F + top, F + top + kTurret, granite);
                        Box({cu + 0.5f, cv + 0.5f, cu + 2.5f, cv + 2.5f}, F + top, F + top + kTurret - 0.5f, core);
                        Box({cu - vs, cv - vs, cu + 3.0f + vs, cv + 3.0f + vs}, F + top + kTurret, F + top + kTurret + 0.25f, trim);
                    }

                // The sconces: an iron bracket a voxel proud of the wall with a burning torch on it, and its light half a metre
                // out (FortPlan::lights; the game makes a scene light of each, offline and in a session).
                const glm::vec3 warm(1.0f, 0.72f, 0.42f);
                for (const Sconce& s : kSconces) {
                    const float cu = s.u + s.nu * 0.5f * vs, cv = s.v + s.nv * 0.5f * vs;
                    const float h = 0.5f * vs;
                    Box({cu - h - std::abs(s.nv) * vs, cv - h - std::abs(s.nu) * vs, cu + h + std::abs(s.nv) * vs, cv + h + std::abs(s.nu) * vs},
                        F + s.h - vs, F + s.h, iron);
                    Box({cu - h, cv - h, cu + h, cv + h}, F + s.h, F + s.h + vs, flame);
                    FortLight l;
                    l.at = f.P(s.u + s.nu * 0.5f, s.v + s.nv * 0.5f, s.h + 0.35f);
                    l.color = warm;
                    l.intensity = 5.0f;
                    l.radius = 12.0f;
                    m_Site.plan.lights.push_back(l);
                }
            }

        private:
            static std::array<Rect, 4> WallRing(float in) {
                const float o = -kWall + in, e = kIn + kWall - in, i0 = -in, i1 = kIn + in;
                return {{{o, o, e, i0}, {o, i1, e, e}, {o, i0, i0, i1}, {i1, i0, e, i1}}};
            }
            void Box(const Rect& r, float y0, float y1, uint8_t id) {
                if (y1 <= y0) return;
                const glm::vec2 a = f.W(r.u0, r.v0), b = f.W(r.u1, r.v1);
                const FortRecord rec = FortBoxRecord(glm::min(a, b), glm::max(a, b), y0, y1, id, vs);
                m_Site.plan.records.push_back(rec);
                if (m_Site.plan.records.size() == 1) {
                    m_Site.min = rec.min;
                    m_Site.max = rec.max;
                } else {
                    m_Site.min = glm::min(m_Site.min, rec.min);
                    m_Site.max = glm::max(m_Site.max, rec.max);
                }
            }
            /// A landing: 1 m of granite with a bedrock core 0.5 m thick, inset 0.25 m from its edges, top at `h`.
            void Deck(float h, std::initializer_list<Rect> rects) {
                for (const Rect& r : rects) Slab(r, h - kDeck, h);
            }
            /// A granite slab or wall from h0 to h1 with a bedrock core `in` from every face.
            void Slab(const Rect& r, float h0, float h1, float in = 0.25f) {
                const uint8_t granite = landbuild::Or(m.granite, m.stone), core = landbuild::Or(m.bedrock, granite);
                const float F = f.floor;
                Box(r, F + h0, F + h1, granite);
                const bool tall = h1 - h0 > 2.0f;   // a wall: its core to the landing under it
                Box({r.u0 + in, r.v0 + in, r.u1 - in, r.v1 - in}, F + h0 + (tall ? 0.0f : in), F + h1 - (tall ? 0.0f : in), core);
            }
            /// `n` steps of kRun x kRise from `a` along u (`alongU`) or v in the direction `dir`, across from c0 to c1; the
            /// first step's top is `h + kRise`. Each step is a granite block 1 m deep under its top.
            void Flight(float a, float h, int n, bool alongU, float dir, float c0, float c1) {
                const uint8_t granite = landbuild::Or(m.granite, m.stone);
                for (int k = 0; k < n; ++k) {
                    const float s0 = a + dir * kRun * float(k), s1 = s0 + dir * kRun;
                    const float lo = std::min(s0, s1), hi = std::max(s0, s1);
                    const float y = h + kRise * float(k + 1);
                    Box(alongU ? Rect{lo, c0, hi, c1} : Rect{c0, lo, c1, hi}, f.floor + y - kDeck, f.floor + y, granite);
                }
            }
            /// A course a voxel proud round the outer faces from y0 to y1.
            void Course(float y0, float y1, uint8_t id) {
                const float o = -kWall - vs, e = kIn + kWall + vs;
                for (const Rect& r : {Rect{o, o, e, -kWall}, Rect{o, kIn + kWall, e, e}, Rect{o, -kWall, -kWall, kIn + kWall},
                                      Rect{kIn + kWall, -kWall, e, kIn + kWall}})
                    Box(r, y0, y1, id);
            }

            LandStructureSite& m_Site;
            const WorldMaterials& m;
            float vs;
            Frame f;
        };

        void BuildSummitTower(LandStructureSite& site, const WorldMaterials& materials, float vs, float footing) {
            TowerRecords(site, materials, vs).Build(footing);
            const glm::vec2 lo = glm::vec2(float(site.min.x), float(site.min.z)) * vs - site.at;
            const glm::vec2 hi = glm::vec2(float(site.max.x), float(site.max.z)) * vs - site.at;
            const glm::vec2 far = glm::max(glm::abs(lo), glm::abs(hi));
            site.radius = std::sqrt(far.x * far.x + far.y * far.y);
        }
    }

    const char* TowerMoveSpell(TowerMove move) {
        switch (move) {
        case TowerMove::Updraft: return "Updraft";
        case TowerMove::Dash: return "Dash";
        case TowerMove::SpireStairs: return "Rising Spire";
        case TowerMove::MeteorLeap: return "Meteor Leap";
        case TowerMove::SpireBridge: return "Rising Spire";
        case TowerMove::SlidingSlabs: return "Sliding Stair";
        }
        return "?";
    }

    int SummitTowerCourse::StageAt(const glm::vec3& feet) const {
        if (!placed) return -1;
        if (top.Contains(feet)) return kTop;
        for (size_t k = stages.size(); k-- > 0;)
            if (stages[k].zone.Contains(feet)) return int(k);
        return -1;
    }

    SummitTowerCourse SummitTowerCourseOf(const LandStructureSite& site) {
        SummitTowerCourse c;
        if (site.kind != LandStructureKind::SummitTower) return c;
        Frame f;
        f.at = site.at;
        f.turn = site.turn;
        f.floor = site.ground;
        c.placed = true;
        // A section: its zone (the hint shows), its goal on `goalFloor`, the widest gap or face it crosses.
        const auto section = [&](TowerMove move, bool trial, const Rect& zone, float z0, float z1, const Rect& goal, float floor, float goalFloor,
                                 float gap) {
            SummitTowerStage s;
            s.move = move;
            s.trial = trial;
            s.zone = f.Box(zone, z0, z1);
            s.goal = f.Box(goal, goalFloor - 0.3f, goalFloor + 2.0f);
            s.floor = f.floor + floor;
            s.goalFloor = f.floor + goalFloor;
            s.gap = gap;
            c.stages.push_back(s);
            return c.stages.size() - 1;
        };
        // A step's points: the feet where it starts, the cast's aim, the feet once it is done.
        const auto step = [&](size_t s, TowerMove move, glm::vec3 from, glm::vec3 aim, glm::vec3 onto) {
            c.stages[s].steps.push_back({move, f.P(from.x, from.y, from.z), f.P(aim.x, aim.y, aim.z), f.P(onto.x, onto.y, onto.z)});
        };
        const float eye = 1.62f;
        const float slabs = 6.0f;   // three slabs of 2 m

        // Turn 1.
        // 1: the sliding stair up the south wall: wait for the slabs to come out, walk over them.
        const size_t s1 = section(TowerMove::SlidingSlabs, false, {kSlotA.u0, 0.0f, 17.0f, kStair}, 0.2f, kSW1, {5.5f, 0.0f, kSlotA.u0, kStair}, kSlabsA,
                                  kSlabsA + kRise, slabs);
        step(s1, TowerMove::SlidingSlabs, {kSlotA.u1 + 0.5f, 0.9f, kSlabsA}, {kSlotA.u0 - 0.25f, 0.9f, kSlabsA + kRise},
             {kSlotA.u0 - 0.25f, 0.9f, kSlabsA + kRise});
        // 2: Dash from the west side's edge over its gap.
        const size_t s2 = section(TowerMove::Dash, false, {0.0f, 0.0f, kStair, kGapA1}, kSW1 - 0.3f, kDashA + 2.0f, {0.0f, kGapA1, kStair, 15.0f}, kDashA,
                                  kNW1, kGapA1 - kGapA0);
        step(s2, TowerMove::Dash, {1.5f, kGapA0 - 0.35f, kDashA}, {1.5f, kGapA1 + 1.5f, kDashA + 1.0f}, {1.5f, kGapA1 + 1.5f, kNW1});
        // 3: Updraft on the gold pad; step off onto the ledge.
        const size_t s3 = section(TowerMove::Updraft, false, {0.0f, kGapA1, kStair, kIn}, kNW1 - 0.3f, kNW1 + 10.0f, kLedgeR, kNW1, kLedge, kLedge - kNW1);
        step(s3, TowerMove::Updraft, {1.5f, 18.5f, kNW1}, {1.5f, 18.0f, kNW1}, {4.75f, 18.5f, kLedge});
        // 4: Rising Spire at the stairs' damp wall from the ledge: stairs to its top.
        const size_t s4 = section(TowerMove::SpireStairs, false, {kLedgeR.u0, 17.0f, kWallS.u1, kIn}, kLedge - 0.3f, kNE1 - 0.4f,
                                  {kWallS.u1, 17.0f, 14.0f, kIn}, kLedge, kNE1, kNE1 - kLedge);
        step(s4, TowerMove::SpireStairs, {4.0f, 18.5f, kLedge}, {kWallS.u0, 18.5f, kLedge + eye}, {12.0f, 18.5f, kNE1});
        // 5: a Rising Spire bridge drawn from the north-east corner's edge down the east side to the far side.
        const size_t s5 = section(TowerMove::SpireBridge, false, {14.0f, kBridge0, kIn, kIn}, kNE1 - 0.3f, kNE1 + 2.5f, {17.0f, kStair, kIn, kBridge0}, kNE1,
                                  kNE1, kBridge1 - kBridge0);
        step(s5, TowerMove::SpireBridge, {18.5f, kBridge1 + 0.2f, kNE1}, {18.5f, kBridge0 - 0.25f, kNE1}, {18.5f, kBridge0 - 2.0f, kNE1});

        // Turn 2: the trial line.
        // 6: the sliding stair as a wave: each slab comes out half a second after the one before it.
        const size_t s6 = section(TowerMove::SlidingSlabs, true, {kSlotB.u0, 0.0f, kIn, kStair}, kNE1 - 0.3f, kSW2, {6.5f, 0.0f, kSlotB.u0, kStair}, kSlabsB,
                                  kSlabsB + kRise, slabs);
        step(s6, TowerMove::SlidingSlabs, {kSlotB.u1 + 0.5f, 0.9f, kSlabsB}, {kSlotB.u0 - 0.25f, 0.9f, kSlabsB + kRise},
             {kSlotB.u0 - 0.25f, 0.9f, kSlabsB + kRise});
        // 7: Meteor Leap from the south-west corner's lip up the west side.
        const size_t s7 = section(TowerMove::MeteorLeap, true, {0.0f, 0.0f, kStair, kLeapLand}, kSW2 - 0.3f, kSW2 + 4.0f, {0.0f, kLeapLand, kStair, 17.0f},
                                  kSW2, kNW2, kLeapLand - kLip);
        step(s7, TowerMove::MeteorLeap, {1.5f, kLip - 0.35f, kSW2}, {1.5f, kLeapLand + 0.75f, kNW2}, {1.5f, kLeapLand + 1.5f, kNW2});
        // 8: Dash from the step over the first pit, and at once over the second to the north-east corner.
        const size_t s8 = section(TowerMove::Dash, true, {0.0f, 17.0f, kPitB1, kIn}, kNW2 - 0.3f, kNW2 + 2.5f, {kPitB1, 17.0f, kIn, kIn}, kNW2 + kStepUp,
                                  kNE2, kLeg);
        const float slabMid = 0.5f * (kPitA1 + kPitB0);
        step(s8, TowerMove::Dash, {kPitA0 - 0.35f, 18.5f, kNW2 + kStepUp}, {slabMid, 18.5f, kNW2 + 1.0f}, {slabMid, 18.5f, kNW2});
        step(s8, TowerMove::Dash, {slabMid, 18.5f, kNW2}, {19.0f, 18.5f, kNE2 + 1.0f}, {19.0f, 18.5f, kNE2});
        // 9: Updraft on the pad, hover under the walkway, step onto the ledge; Updraft on the ledge up past the walkway.
        const size_t s9 = section(TowerMove::Updraft, true, {17.0f, kLedge9R.v0, kIn, kIn}, kNE2 - 0.3f, kR - 1.0f,
                                  {17.0f, 5.5f, kIn, kLedge9R.v0}, kNE2, kR, kLedge9 - kNE2);
        const float v9 = 0.5f * (kPad9.v0 + kPad9.v1);
        step(s9, TowerMove::Updraft, {18.5f, v9, kNE2}, {18.5f, v9 - 0.5f, kNE2}, {18.5f, 9.5f, kLedge9});
        step(s9, TowerMove::Updraft, {18.5f, 9.5f, kLedge9}, {18.5f, 9.0f, kLedge9}, {18.5f, 7.0f, kR});

        // The sliding slabs, in the order they are walked over (each set along -u, the first nearest the start).
        const auto slabSet = [&](const Rect& slot, float h, std::array<uint16_t, 3> phases, uint16_t out) {
            for (int k = 0; k < 3; ++k) {
                const float u1 = slot.u1 - 2.0f * float(k), u0 = u1 - 2.0f;
                SummitTowerSlab s;
                s.box = f.Box({u0, 0.0f, u1, kSlabDepth}, h - kSlabThick, h);
                const glm::vec2 in = landbuild::Turned(f.turn, {0.0f, -1.0f});
                s.inward = glm::ivec3(int(std::lround(in.x)), 0, int(std::lround(in.y)));
                s.travel = kSlabDepth;
                s.phaseTicks = phases[size_t(k)];
                s.outTicks = out;
                c.slabs.push_back(s);
            }
        };
        slabSet(kSlotA, kSlabsA, {0, 0, 0}, 180);      // together, out 3 s of each 5
        slabSet(kSlotB, kSlabsB, {0, 30, 60}, 80);     // a wave: out 1.3 s each, half a second apart

        // [trap-1] The blades, the swing across the stair; the crumbling corners, four blocks each.
        const glm::vec2 along = landbuild::Turned(f.turn, {1.0f, 0.0f});
        for (const BladeAt& b : kBlades) {
            LandTrapBlade t;
            t.pivot = f.P(b.u, kBladeV, BladePivot(b));
            t.axis = glm::ivec3(int(std::lround(along.x)), 0, int(std::lround(along.y)));
            t.arm = kBladeArm;
            t.head = {kBladeLen, kBladeHead, kBladeThick};
            t.swing = kBladeSwing;
            t.periodTicks = b.period;
            t.phaseTicks = b.phase;
            t.floor = f.floor + FlightTop(b.a, b.h, b.u);
            t.spanHalf = 1.25f;   // from v 0.5 to v 3: the stair's width
            t.radius = 0.75f;
            c.traps.blades.push_back(t);
        }
        for (const glm::vec3 corner : {glm::vec3(0.0f, 0.0f, kSW1), glm::vec3(17.0f, 0.0f, kNE1)})
            for (int i = 0; i < 2; ++i)
                for (int j = 0; j < 2; ++j) {
                    LandTrapCrumble t;
                    const float u0 = corner.x + kCrumbleSide * float(i), v0 = corner.y + kCrumbleSide * float(j);
                    t.box = f.Box({u0, v0, u0 + kCrumbleSide, v0 + kCrumbleSide}, corner.z - kCrumble, corner.z);
                    t.drop = kCrumbleDrop;
                    c.traps.crumbles.push_back(t);
                }

        const float p = 0.75f;
        c.top = f.Box({-kWall + p, -kWall + p, kIn + kWall - p, kIn + kWall - p}, kR - 0.3f, kR + 6.0f);
        c.topFloor = f.floor + kR;
        c.door = f.P(kIn + kWall + 1.5f, 10.0f, 0.0f);
        c.centre = f.P(0.5f * kIn, 0.5f * kIn, 0.0f);
        return c;
    }

    LandStructureSite PlanSummitTower(const WorldMaterials& materials, float voxelSize, glm::vec2 at, int turn, float floor, float footing) {
        LandStructureSite site;
        site.kind = LandStructureKind::SummitTower;
        site.group = LandStructureGroup::Landmark;
        site.role = LandRole::Summit;
        site.at = glm::floor(at / voxelSize + 0.5f) * voxelSize;
        site.turn = turn & 3;
        site.ground = std::floor(floor / voxelSize + 0.5f) * voxelSize;
        BuildSummitTower(site, materials, voxelSize, std::floor(footing / voxelSize) * voxelSize);
        return site;
    }

    namespace landbuild {

        /// The summit tower on the map: its shaft's floor at the highest ground of the step out of its door (the summit's
        /// dome inside is cut down to it), its foundation 1.5 m under the lowest ground of its footprint.
        void Builder::SummitTower() {
            float lo = 0.0f, hi = 0.0f;
            Range(12.0f, -2.0f, 14.5f, 2.0f, lo, hi);
            m_Site.ground = std::ceil(hi / vs - 0.001f) * vs;
            float footLo = 0.0f, footHi = 0.0f;
            Range(-12.0f, -12.0f, 14.5f, 12.0f, footLo, footHi);
            BuildSummitTower(m_Site, m, vs, std::floor((std::min(footLo, m_Site.ground) - kFoundation) / vs) * vs);
        }
    }
}
