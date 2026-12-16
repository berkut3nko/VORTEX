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
// open shaft from its floor to the gallery under the arena, and a spiral stair along its inner walls, two turns to the walkway on the walls'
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
        constexpr float kParapet = 1.5f, kMerlon = 0.75f;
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

        // [tower-5] The gallery and the arena over the walkway (summit-tower.md "The arena"). Arena places are (x, y) from
        // the shaft's middle, x to the front.
        constexpr float kGallery = 4.5f;            // the gallery's clear height under the crown
        constexpr float kArenaUp = 6.0f;            // the arena's floor over the walkway: 24 steps
        constexpr float kArena = kR + kArenaUp;
        constexpr float kCrown = 22.0f, kCrownIn = 18.0f;   // the crown's radius, and its thicker middle's
        constexpr float kClear = 12.0f;             // the landing floor's radius: nothing on it stands over the floor
        constexpr float kEyeR = 3.0f;               // the barred opening over the shaft
        constexpr float kStepsV0 = 8.75f, kStepsV1 = 11.25f;   // the last stair, out through the back wall's middle
        constexpr float kStepsU0 = 2.5f;            //    ... its first step's edge
        constexpr int kStepsN = 24;
        constexpr int kStepsCut = 6;               //    ... from this step on it cuts into the crown
        constexpr Rect kFore{3.0f, 6.0f, 5.5f, 14.0f};         // the landing before its portal, out over the shaft
        constexpr float kSealDown = 2.5f;           // a seal in the portal slides this far down into its pocket
        constexpr float kWell0 = -kWall - 0.5f;     // the stair's well in the arena's floor begins here (headroom 2 m)
        constexpr float kThrone0 = 14.5f, kThrone1 = 23.5f, kThroneHalf = 4.0f, kThroneUp = 4.0f;   // the perch over the door
        constexpr float kHorn = 15.0f, kHornUp = 11.0f, kHornDown = 9.0f;
        constexpr float kMerlonUp = 1.625f, kGapUp = 1.125f;   // the parapet: over a jump, under a player's eye (1.62 m)
        // The dragon's 4 cling places at (+-kClingX, +-kClingY): a bedrock sill in a breach of the parapet.
        constexpr float kClingX = 7.5f, kClingHalf = 3.0f, kClingY = 20.75f;
        // The catch ledges under the two sides with breaches, and a stair from each back up along the rim.
        constexpr float kLedgeDown = 4.25f, kLedgeR = 29.0f, kLedgeY = 17.5f, kLedgeX = 12.5f;
        constexpr float kBackY = 22.5f, kBackX = 4.25f;

        /// An island: a block that stands out of a fire over the floor, (x, y) its middle.
        struct Island {
            float x, y, hx, hy;
        };
        constexpr float kIslandUp = 3.5f;           // its top: no jump reaches it (1.08 m), a Lift, a leap or stairs do
        constexpr std::array<Island, 7> kIslands = {{
            {12.0f, 10.5f, 2.0f, 2.0f}, {-12.0f, 10.5f, 2.0f, 2.0f}, {-12.0f, -10.5f, 2.0f, 2.0f}, {12.0f, -10.5f, 2.0f, 2.0f},
            {0.0f, 15.5f, 3.0f, 2.0f}, {0.0f, -15.5f, 3.0f, 2.0f},
            {-15.75f, 0.0f, 3.75f, 2.75f},          // the gatehouse over the last stair's well
        }};

        // The boxes in the shaft's frame.
        constexpr Rect kAll{0.0f, 0.0f, kIn, kIn};
        constexpr Rect kSlotA{7.5f, -kSlabDepth, 13.5f, 0.0f};     // the wall's slot the first slabs slide into
        constexpr Rect kSlotB{9.0f, -kSlabDepth, 15.0f, 0.0f};
        constexpr float kGapA0 = 4.0f, kGapA1 = 11.5f;             // the first Dash's gap along v
        constexpr Rect kPad{0.75f, 17.75f, 2.25f, 19.25f};         // the Updraft's gold pad, the north-west corner
        constexpr Rect kLedge3R{3.25f, 17.0f, 10.0f, kIn};          // the ledge over it, the stairs' run
        constexpr Rect kWallS{10.0f, 17.0f, 11.0f, kIn};           // the stairs' sheer wall (face at u 10)
        constexpr float kBridge0 = 9.0f, kBridge1 = 17.0f;         // the bridge's gap along v on the east side
        constexpr float kLip = 3.0f, kLeapLand = 12.75f;           // the leap: from v 3 to v 12.75
        constexpr float kLeg = 8.0f, kLegB = 7.0f;                // the double dash: two pits, a 0.875 m slab between
        constexpr float kPitA0 = 2.5f,  kPitA1 = kPitA0 + kLeg, kPitB0 = kPitA1 + 0.875f, kPitB1 = kPitB0 + kLegB;
        constexpr Rect kPad9{17.0f, 12.5f, kIn, 15.5f};            // the last Updraft's pad, the walkway over it
        constexpr Rect kLedge9R{17.0f, 8.0f, kIn, 11.0f};          // the ledge beside it, 1.5 m off; open to the gallery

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
        constexpr std::array<Sconce, 17> kSconces = {{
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
            {0.0f, 6.75f, kR + 2.5f, 1.0f, 0.0f},      // the gallery's piers
            {13.25f, kIn, kR + 2.5f, 0.0f, -1.0f},
            {6.75f, 0.0f, kR + 2.5f, 0.0f, 1.0f},
            {kIn, 6.75f, kR + 2.5f, -1.0f, 0.0f},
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
                // The shaft's air: the summit's ground inside is cut down to the floor, open to the gallery.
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
                Deck(kLedge, {kLedge3R});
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

                Gallery(granite, core, trim);
                Crown(granite, core, trim);
                LastStair(granite, core, trim);
                Throne(granite, core, trim);
                Horns(granite, core, trim);
                Islands(granite, core, trim);
                // The floor's plate, through the skins of all that stands on it: one piece of bedrock with their cores.
                Struts(0, core);
                Disc(kCrown - 0.5f, kArena - 0.75f, kArena - 0.25f, core, 0.0f, true);
                for (const float side : {1.0f, -1.0f}) CatchLedge(side, granite, core, trim);
                for (const glm::vec2 at : {glm::vec2(17.5f, 6.5f), glm::vec2(17.5f, -6.5f), glm::vec2(-17.5f, 4.5f), glm::vec2(-17.5f, -4.5f),
                                           glm::vec2(0.0f, 18.5f), glm::vec2(0.0f, -18.5f)})
                    FireBowl(at, granite, iron, flame);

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
            // --- [tower-5] The gallery and the arena -----------------------------------------------------------------------

            /// A box at arena place (x, y), half sizes hx and hy, heights over the shaft's floor.
            void At(float x, float y, float hx, float hy, float h0, float h1, uint8_t id) {
                Box({10.0f + x - hx, 10.0f + y - hy, 10.0f + x + hx, 10.0f + y + hy}, f.floor + h0, f.floor + h1, id);
            }
            /// Half the width at `y` of a circle of radius r, on the voxel grid; 0 outside it.
            static float Reach(float r, float y) { return r > y ? std::floor(std::sqrt(r * r - y * y) * 8.0f + 0.5f) / 8.0f : 0.0f; }
            /// A disc (or a ring from `inner`) round the shaft's axis in strips of 0.5 m. `open`: cut at the eye and over
            /// the last stair, from `cut` along u (its well; under the plate, where its headroom begins).
            void Disc(float radius, float h0, float h1, uint8_t id, float inner = 0.0f, bool open = false, float cut = kWell0) {
                constexpr float kStrip = 0.5f;
                const int n = int(std::ceil(radius / kStrip));
                for (int i = -n; i < n; ++i) {
                    const float y = (float(i) + 0.5f) * kStrip;
                    const float out = Reach(radius, std::abs(y)), in = std::max(Reach(inner, std::abs(y)), open ? Reach(kEyeR, std::abs(y)) : 0.0f);
                    if (out <= in) continue;
                    const auto strip = [&](float x0, float x1) {
                        if (x1 > x0) At(0.5f * (x0 + x1), y, 0.5f * (x1 - x0), 0.5f * kStrip, h0, h1, id);
                    };
                    if (in <= 0.0f) {
                        strip(-out, out);
                    } else if (open && std::abs(y) < 1.5f) {   // the stair's own walls close the well's sides
                        strip(in, out);
                        strip(std::max(cut - 10.0f, -out), -in);
                        strip(-out, kStepsU0 - kRun * float(kStepsN) - 10.0f);
                    } else {
                        strip(in, out);
                        strip(-out, -in);
                    }
                }
            }
            /// The storey over the walkway: piers on the walls that carry the crown, a sill between them (higher than a jump),
            /// open to the wind: the shaft's daylight comes through it.
            void Gallery(uint8_t granite, uint8_t core, uint8_t trim) {
                const float o = -kWall, e = kIn + kWall, F = f.floor, under = kR + kGallery;
                for (const Rect& r : {Rect{o, o, e, o + 0.75f}, Rect{o, e - 0.75f, e, e}, Rect{o, o, o + 0.75f, e}, Rect{e - 0.75f, o, e, e}})
                    Box(r, F + kR, F + kR + 1.25f, granite);
                const auto pier = [&](const Rect& r) {
                    Box(r, F + kR, F + under + 0.25f, granite);
                    Box({r.u0 - 0.25f, r.v0 - 0.25f, r.u1 + 0.25f, r.v1 + 0.25f}, F + under - 0.5f, F + under, trim);
                    Box({r.u0 + 0.25f, r.v0 + 0.25f, r.u1 - 0.25f, r.v1 - 0.25f}, F + kR - 0.5f, F + under + 0.5f, core);
                };
                for (const float a : {o, e - 3.0f})
                    for (const float b : {o, e - 3.0f}) pier({a, b, a + 3.0f, b + 3.0f});
                for (const float a : {6.0f, 12.5f}) {
                    pier({a, o, a + 1.5f, 0.0f});
                    pier({a, kIn, a + 1.5f, e});
                    pier({o, a, 0.0f, a + 1.5f});
                    pier({kIn, a, e, a + 1.5f});
                }
                // Bars of bedrock in the openings, 0.5 m apart (a player is 0.6 m wide), from the walls' core to the crown: no
                // way out to the catch ledges, with the sill and the piers' skins broken too.
                for (const float a0 : {1.0f, 7.5f, 14.0f})
                    for (float a = a0; a < a0 + 4.75f; a += 0.75f) {
                        for (const float b : {-0.75f, kIn + 0.5f}) {
                            Box({a, b, a + 0.25f, b + 0.25f}, F + kR - 0.5f, F + under + 0.25f, core);
                            Box({b, a, b + 0.25f, a + 0.25f}, F + kR - 0.5f, F + under + 0.25f, core);
                        }
                    }
            }
            /// The 8 sloped struts from the keep's walls to the crown's edge, each under a post that meets the plate: their
            /// granite (`granite` not 0), then, once all that passes through them stands, their bedrock.
            void Struts(uint8_t granite, uint8_t core) {
                const float y1 = f.floor + kR - 4.0f;
                for (int side = 0; side < 4; ++side)
                    for (const float s : {-1.0f, 1.0f}) {
                        // On the sides with the cling places each strut stands under one.
                        const float y = s * (side < 2 ? 3.25f : kClingX + 0.75f);
                        const bool along = side < 2;
                        const float sign = (side & 1) ? -1.0f : 1.0f;
                        const auto p = [&](float x) { return along ? f.W(10.0f + sign * x, 10.0f + y) : f.W(10.0f + y, 10.0f + sign * x); };
                        const float px = along ? sign * 19.25f : y, py = along ? y : sign * 19.25f;
                        if (granite != 0) {
                            m_Site.plan.records.push_back(FortBeamRecord(p(11.5f), p(20.75f), 0.75f, y1 - 1.75f, y1, granite, 9.25f, vs));
                            Grow(1);
                            At(px, py, 0.5f, 0.5f, kArena - 2.75f, kArena - 1.0f, granite);
                        }
                        if (core != 0) {
                            m_Site.plan.records.push_back(FortBeamRecord(p(11.5f), p(20.5f), 0.375f, y1 - 1.25f, y1 - 0.5f, core, 9.25f, vs));
                            Grow(1);
                            At(px, py, 0.25f, 0.25f, kArena - 3.0f, kArena - 0.5f, core);
                        }
                    }
            }
            /// The round floor over the gallery: granite skins round a bedrock plate, the barred eye over the shaft, the
            /// landing circle's ring, a broken parapet, and the struts that carry its edge from the walls.
            void Crown(uint8_t granite, uint8_t core, uint8_t trim) {
                const float edge = kArena - 1.0f;   // the plate's underside past its thicker middle
                constexpr float kCut = kStepsU0 - kRun * float(kStepsCut);
                Struts(granite, 0);
                Disc(kCrownIn, kArena - 1.5f, edge, granite, 0.0f, true, kCut);
                Disc(kCrown + 0.25f, kArena - 0.5f, kArena - 0.25f, trim, kEyeR + 1.5f, true);   // the rim's moulding, proud of the disc
                Disc(kCrown, edge, kArena, granite, 0.0f, true, kCut);
                Box({kWell0, 8.5f, kCut, 11.5f}, f.floor + kArena - 0.75f, f.floor + kArena, granite);   // the floor over the stair
                Disc(kCrownIn - 0.25f, kArena - 1.25f, kArena - 0.75f, core, 0.0f, true, kCut);
                Disc(kClear + 0.25f, kArena - vs, kArena, trim, kClear - 0.25f);
                // Burnt stone where it landed and breathed before, a voxel deep.
                const uint8_t burnt = landbuild::Or(m.basalt, trim);
                struct Burn {
                    float x, y, r;
                };
                for (const Burn& b : {Burn{7.5f, -5.0f, 2.75f}, Burn{9.0f, -2.5f, 1.75f}, Burn{-5.5f, 6.5f, 2.25f}, Burn{-8.5f, 8.0f, 1.25f}, Burn{4.0f, 12.0f, 2.0f},
                                      Burn{-9.0f, -9.5f, 2.5f}, Burn{-3.0f, -13.5f, 1.5f}, Burn{13.0f, 11.0f, 1.5f}})
                    for (float y = -b.r + 0.125f; y < b.r; y += 0.25f) {
                        const float half = std::floor(std::sqrt(b.r * b.r - y * y) * 4.0f) / 4.0f;
                        const float skew = 0.25f * float(int(std::floor(y * 4.0f)) & 1);
                        if (half > 0.0f) At(b.x + skew, b.y + y, half, 0.125f, kArena - vs, kArena, burnt);
                    }
                // Furrows of its claws, two voxels deep.
                for (int k = 0; k < 3; ++k) {
                    At(6.0f, 4.0f + 0.75f * float(k), 1.75f - 0.25f * float(k), 0.125f, kArena - 0.25f, kArena, 0);
                    At(-6.5f, -3.5f - 0.75f * float(k), 1.5f + 0.25f * float(k), 0.125f, kArena - 0.25f, kArena, 0);
                }
                // The eye: bars of bedrock, 0.25 m wide and 0.25 m apart (no one fits through), on cross bars.
                Disc(kEyeR + 0.75f, kArena - 0.25f, kArena, trim, kEyeR);
                for (int i = -2; i <= 2; ++i) At(1.125f * float(i), 0.0f, 0.125f, kEyeR, kArena - 0.75f, kArena - 0.25f, core);
                for (int i = -6; i < 6; ++i) At(0.0f, 0.5f * float(i) + 0.125f, kEyeR, 0.125f, kArena - 0.25f, kArena, core);
                // The sills the dragon's claws hold: bare bedrock, a step high, so no blast takes the edge away.
                for (const float sx : {-1.0f, 1.0f})
                    for (const float sy : {-1.0f, 1.0f})
                        for (float x = kClingX - kClingHalf + 0.25f; x < kClingX + kClingHalf; x += 0.5f) {
                            const float rim = std::floor(std::sqrt(kCrown * kCrown - x * x) * 4.0f) / 4.0f;
                            At(sx * x, sy * (rim - 0.75f), 0.25f, 0.75f, kArena - 0.5f, kArena + 0.25f, core);
                        }
                // The parapet on the rim: merlons by steps along the nearer axis, none at the cling places and the perch.
                constexpr float kCell = 0.25f;
                const int n = int(kCrown / kCell);
                const auto high = [](float x, float y) {
                    const float r2 = x * x + y * y;
                    if (r2 > kCrown * kCrown || r2 < 21.25f * 21.25f) return 0.0f;
                    if (x > 0.0f && std::abs(y) < kThroneHalf + 1.5f) return 0.0f;
                    if (std::min(std::abs(x), std::abs(y)) > kHorn - 1.75f) return 0.0f;   // a horn stands there
                    if (std::abs(y) > 15.0f && std::abs(std::abs(x) - kClingX) < kClingHalf) return 0.0f;
                    const float t = std::abs(x) < std::abs(y) ? x : y;
                    return (int(std::floor(t / 1.25f)) & 1) ? kGapUp : kMerlonUp;
                };
                struct Run {
                    float x0, x1, y0, h;
                };
                std::vector<Run> open, row;   // the runs of cells that the next row may carry on as one box
                for (int j = -n; j <= n; ++j) {
                    const float y0 = float(j) * kCell;
                    row.clear();
                    float run = 0.0f, from = 0.0f;
                    for (int i = -n; j < n && i <= n; ++i) {
                        const float h = i == n ? 0.0f : high((float(i) + 0.5f) * kCell, y0 + 0.5f * kCell);
                        if (h == run) continue;
                        const float x = float(i) * kCell;
                        if (run > 0.0f) row.push_back({from, x, y0, run});
                        run = h;
                        from = x;
                    }
                    for (const Run& o : open) {
                        const auto same = std::find_if(row.begin(), row.end(), [&](const Run& r) { return r.x0 == o.x0 && r.x1 == o.x1 && r.h == o.h; });
                        if (same != row.end()) same->y0 = o.y0;
                        else At(0.5f * (o.x0 + o.x1), 0.5f * (o.y0 + y0), 0.5f * (o.x1 - o.x0), 0.5f * (y0 - o.y0), kArena, kArena + o.h, granite);
                    }
                    open.swap(row);
                }
            }
            /// The stair from the gallery to the arena: closed in stone from its portal (a seal's place) to its well in the floor.
            void LastStair(uint8_t granite, uint8_t core, uint8_t trim) {
                const float F = f.floor, v0 = kStepsV0 - 0.5f, v1 = kStepsV1 + 0.5f;
                // The landing before the portal, its core carried on into the wall's.
                Box(kFore, F + kR - kDeck, F + kR, granite);
                Box({-0.5f, kFore.v0 + 0.25f, kFore.u1 - 0.25f, kFore.v1 - 0.25f}, F + kR - 0.75f, F + kR - 0.25f, core);
                // The seal's pocket under the portal: a hanging block with a bedrock shell, filled until a seal is in it.
                Box({kStepsU0 - 0.5f, v0 - 0.25f, kStepsU0 + 1.0f, v1 + 0.25f}, F + kR - kSealDown - 0.5f, F + kR - 0.25f, granite);
                Box({kStepsU0 - 0.25f, v0, kStepsU0 + 0.75f, v1}, F + kR - kSealDown - 0.25f, F + kR - 0.25f, core);
                Box({kStepsU0, kStepsV0, kStepsU0 + 0.5f, kStepsV1}, F + kR - kSealDown, F + kR, granite);
                for (int k = 0; k < kStepsN; ++k) {
                    const float u1 = kStepsU0 - kRun * float(k), u0 = u1 - kRun, y = kR + kRise * float(k + 1);
                    // Under the crown's edge the stair cuts into it up to the plate: a step up needs 0.35 m over the head.
                    const float roof = u1 <= kWell0 ? kArena : k >= kStepsCut ? kArena - 0.75f : kR + kGallery;
                    const float under = u1 > kWell0 ? kR : std::max(y - 1.5f, kR - 1.0f);
                    Box({u0, v0, u1, v1}, F + under, F + roof, granite);
                    Box({u0, v0 + 0.25f, u1, v1 - 0.25f}, F + std::min(under + 0.25f, y - 0.5f), F + roof - 0.25f, core);
                    Box({u0, kStepsV0, u1, kStepsV1}, F + y - 0.25f, F + y, granite);
                    Box({u0, kStepsV0, u1, kStepsV1}, F + y, F + roof, 0);
                }
                // The bar beside it in the back opening, where its side takes the place of one of the row.
                Box({-0.75f, v0 - 0.25f, -0.5f, v0}, F + kR - 0.5f, F + kR + kGallery + 0.25f, core);
                // The portal: a frame round an opening of 2.5 x 2.5 m.
                Box({kStepsU0, v0 - 0.25f, kStepsU0 + 0.5f, v1 + 0.25f}, F + kR, F + kR + kGallery, trim);
                Box({kStepsU0, v0, kStepsU0 + 0.375f, v1}, F + kR, F + kR + kGallery + 0.25f, core);
                Box({kStepsU0, kStepsV0, kStepsU0 + 0.5f, kStepsV1}, F + kR, F + kR + 2.5f, 0);
                // The gatehouse over the well: an island whose roof the stair comes out under, at its open end.
                const float end = kStepsU0 - kRun * float(kStepsN), out = kIslands[6].hy;
                Box({end - vs, 10.0f - out - vs, kWell0 + 0.5f, 10.0f + out + vs}, F + kArena + 2.5f, F + kArena + 2.75f, trim);
                const auto wall = [&](const Rect& r, float h0, float h1) {
                    Box(r, F + kArena + h0, F + kArena + h1, granite);
                    Box({r.u0 + 0.125f, r.v0 + 0.25f, r.u1 - 0.125f, r.v1 - 0.25f}, F + kArena + (h0 > 0.0f ? h0 + 0.25f : -0.5f), F + kArena + h1 - 0.25f, core);
                };
                wall({end, 10.0f - out, kWell0 + 0.5f, 10.0f + out}, 2.5f, kIslandUp);   // the roof; the walls' cores go up into its own
                wall({end, 10.0f - out, kWell0 + 0.5f, kStepsV0}, 0.0f, kIslandUp);
                wall({end, kStepsV1, kWell0 + 0.5f, 10.0f + out}, 0.0f, kIslandUp);
                wall({kWell0, 10.0f - out, kWell0 + 0.5f, 10.0f + out}, 0.0f, kIslandUp);
            }
            /// The perch over the tower's door: a block on the rim, its top flat, broken steps at its sides.
            void Throne(uint8_t granite, uint8_t core, uint8_t trim) {
                const float mid = 0.5f * (kThrone0 + kThrone1), half = 0.5f * (kThrone1 - kThrone0);
                for (int k = 0; k < 4; ++k)   // the corbel under its end past the rim
                    At(mid - 0.5f * float(k + 1), 0.0f, half - 0.5f * float(k + 1), kThroneHalf - 0.5f * float(k), kArena - 1.0f - 0.5f * float(k + 1), kArena - 1.0f - 0.5f * float(k), granite);
                At(mid, 0.0f, half, kThroneHalf, kArena - 1.0f, kArena + kThroneUp, granite);
                At(mid, 0.0f, half + vs, kThroneHalf + vs, kArena + kThroneUp - 0.75f, kArena + kThroneUp - 0.5f, trim);
                At(mid, 0.0f, half - 0.25f, kThroneHalf - 0.25f, kArena - 0.75f, kArena + kThroneUp - 0.25f, core);
                for (const float s : {-1.0f, 1.0f}) {
                    At(18.5f, s * (kThroneHalf + 0.75f), 2.5f, 0.75f, kArena, kArena + 1.875f, granite);
                    At(16.0f, s * (kThroneHalf + 0.5f), 1.25f, 0.5f, kArena, kArena + 1.0f, granite);
                }
            }
            /// Four stone horns that grow from the keep's corners, hold the crown and lean in over its rim; one is broken.
            void Horns(uint8_t granite, uint8_t core, uint8_t trim) {
                constexpr float kLayer = 0.5f;
                for (const float sx : {-1.0f, 1.0f})
                    for (const float sy : {-1.0f, 1.0f}) {
                        const float tip = sx > 0.0f && sy < 0.0f ? 5.5f : kHornUp;
                        for (float h = -kHornDown; h < tip; h += kLayer) {
                            float d, w;
                            if (h < 0.0f) {
                                const float t = (h + kHornDown) / kHornDown;
                                d = 10.75f + (kHorn - 10.75f) * t * (2.0f - t);
                                w = 2.0f + 1.0f * t;
                            } else {
                                const float t = h / kHornUp;
                                d = kHorn + 4.0f * t * (1.0f - t) - 1.5f * t * t;
                                w = 3.0f - 2.5f * t;
                            }
                            const float hw = std::floor(0.5f * w * 8.0f + 0.5f) / 8.0f, at = std::floor(d * 8.0f + 0.5f) / 8.0f;
                            At(sx * at, sy * at, hw, hw, kArena + h, kArena + h + kLayer, h > kHornUp - 3.0f ? trim : granite);
                            if (hw > 0.5f) At(sx * at, sy * at, hw - 0.25f, hw - 0.25f, kArena + h, kArena + h + (h + kLayer < tip ? kLayer : 0.25f), core);
                        }
                    }
            }
            /// The islands in the fire: blocks round bedrock; on each a broken wall of ashlar (cover from a breath, it breaks),
            /// and beside each corner island three fallen drums, a way up by jumps until a blast takes them (the highest at the
            /// wall's free end).
            void Islands(uint8_t granite, uint8_t core, uint8_t trim) {
                const uint8_t ashlar = landbuild::Or(m.ashlarDark, granite);
                for (size_t k = 0; k < 6; ++k) {
                    const Island& i = kIslands[k];
                    At(i.x, i.y, i.hx, i.hy, kArena, kArena + kIslandUp, granite);
                    At(i.x, i.y, i.hx + 0.125f, i.hy + 0.125f, kArena + kIslandUp - 0.5f, kArena + kIslandUp - 0.25f, trim);
                    At(i.x, i.y, i.hx + 0.125f, i.hy + 0.125f, kArena, kArena + 0.25f, trim);
                    At(i.x, i.y, i.hx - 0.25f, i.hy - 0.25f, kArena - 0.5f, kArena + kIslandUp - 0.25f, core);
                    const float sx = i.x > 0.0f ? 1.0f : -1.0f, sy = i.y > 0.0f ? 1.0f : -1.0f, top = kArena + kIslandUp;
                    if (k < 4) {
                        At(i.x + sx * 1.5f, i.y + sy * 0.75f, 0.5f, 1.25f, top, top + 1.75f, ashlar);
                        At(i.x + sx * 1.5f, i.y + sy * 1.25f, 0.5f, 0.5f, top + 1.75f, top + 2.5f, ashlar);
                        for (int d = 0; d < 3; ++d)
                            At(i.x + sx * 2.75f, i.y + sy * (1.0f - float(d)), 0.75f, 0.5f, kArena, kArena + 0.875f * float(d + 1), ashlar);
                    } else {
                        for (const float x : {-2.0f, 2.0f}) At(x, i.y + sy * 1.5f, 0.75f, 0.5f, top, top + (x > 0.0f ? 1.75f : 2.25f), ashlar);
                    }
                }
            }
            /// The ledge under the rim at the side `side` of y: it catches a fall of 4.25 m (no damage), a rail round it, a
            /// stair along the rim back up to the arena, and struts from the keep's wall.
            void CatchLedge(float side, uint8_t granite, uint8_t core, uint8_t trim) {
                constexpr float kTop = kArena - kLedgeDown, kCell = 0.5f;
                for (const float s : {-1.0f, 1.0f}) {
                    const float x = s * (kClingX + 0.75f), low = f.floor + kTop - 10.5f;
                    const glm::vec2 a = f.W(10.0f + x, 10.0f + side * 11.5f), b = f.W(10.0f + x, 10.0f + side * 25.0f);
                    m_Site.plan.records.push_back(FortBeamRecord(a, b, 0.75f, low - 1.5f, low, granite, 10.0f, vs));
                    m_Site.plan.records.push_back(FortBeamRecord(a, b, 0.375f, low - 1.0f, low - 0.5f, core, 10.0f, vs));
                    Grow(2);
                }
                for (float y = kLedgeY + 0.5f * kCell; y < kLedgeR; y += kCell) {
                    const auto half = [&](float r) { return y < r ? std::min(kLedgeX, std::floor(std::sqrt(r * r - y * y) * 4.0f) / 4.0f) : 0.0f; };
                    const float out = half(kLedgeR), in = half(kLedgeR - 0.75f);
                    if (out <= 0.0f) continue;
                    At(0.0f, side * y, out, 0.5f * kCell, kTop - 1.0f, kTop, granite);
                    if (out > 0.5f) At(0.0f, side * y, out - 0.25f, 0.5f * kCell, kTop - 0.75f, kTop - 0.25f, core);
                    // The rail: the ring's cells, and both ends past the crown's edge.
                    const float from = out >= kLedgeX ? kLedgeX - 0.5f : in;
                    for (const float s : {-1.0f, 1.0f})
                        if (out > from && (y > 18.0f || out < kLedgeX)) At(s * 0.5f * (from + out), side * y, 0.5f * (out - from), 0.5f * kCell, kTop, kTop + 1.125f, granite);
                }
                // The stair: from (side * kBackX) down -x * side, a solid block under each step; its landing beside the sill.
                const int n = int(kLedgeDown / kRise);
                for (int k = 0; k < n; ++k) {
                    const float x = side * (kBackX - kRun * (float(k) + 0.5f)), h = kTop + kRise * float(k + 1);
                    At(x, side * kBackY, 0.5f * kRun, 0.75f, kTop - 0.25f, h, granite);
                    if (h - kTop > 0.75f) At(x, side * kBackY, 0.5f * kRun, 0.5f, kTop - 0.5f, h - 0.25f, core);
                }
                const float x = side * (kBackX - kRun * float(n) - 0.75f);
                At(x, side * (kBackY - 0.5f), 0.75f, 1.25f, kTop - 0.25f, kArena, granite);
                At(x, side * (kBackY - 0.5f), 0.5f, 1.0f, kTop - 0.5f, kArena - 0.25f, core);
                At(side * (kBackX + 0.125f), side * kBackY, 0.125f, 0.75f, kTop - vs, kTop, trim);
            }
            /// A fire bowl on a post at arena place `at`, and its light.
            void FireBowl(glm::vec2 at, uint8_t granite, uint8_t iron, uint8_t flame) {
                At(at.x, at.y, 0.375f, 0.375f, kArena, kArena + 1.0f, granite);
                At(at.x, at.y, 0.625f, 0.625f, kArena + 1.0f, kArena + 1.375f, iron);
                At(at.x, at.y, 0.375f, 0.375f, kArena + 1.25f, kArena + 1.625f, flame);
                FortLight l;
                l.at = f.P(10.0f + at.x, 10.0f + at.y, kArena + 2.5f);
                l.color = glm::vec3(1.0f, 0.62f, 0.32f);
                l.intensity = 9.0f;
                l.radius = 14.0f;
                m_Site.plan.lights.push_back(l);
            }
            /// The site's bounds take in the last `n` records (a Beam's are its own).
            void Grow(size_t n) {
                for (size_t k = m_Site.plan.records.size() - n; k < m_Site.plan.records.size(); ++k) {
                    m_Site.min = glm::min(m_Site.min, m_Site.plan.records[k].min);
                    m_Site.max = glm::max(m_Site.max, m_Site.plan.records[k].max);
                }
            }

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
        const size_t s3 = section(TowerMove::Updraft, false, {0.0f, kGapA1, kStair, kIn}, kNW1 - 0.3f, kNW1 + 10.0f, kLedge3R, kNW1, kLedge, kLedge - kNW1);
        step(s3, TowerMove::Updraft, {1.5f, 18.5f, kNW1}, {1.5f, 18.0f, kNW1}, {4.75f, 18.5f, kLedge});
        // 4: Rising Spire at the stairs' damp wall from the ledge: stairs to its top.
        const size_t s4 = section(TowerMove::SpireStairs, false, {kLedge3R.u0, 17.0f, kWallS.u1, kIn}, kLedge - 0.3f, kNE1 - 0.4f,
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
        c.top = f.Box({-kWall + p, -kWall + p, kIn + kWall - p, kIn + kWall - p}, kR - 0.3f, kR + kGallery);
        c.topFloor = f.floor + kR;
        c.arena.floor = f.floor + kArena;
        c.arena.centre = f.P(10.0f, 10.0f, kArena);
        c.arena.radius = kCrown;
        c.arena.clear = kClear;
        c.arena.perch = f.P(10.0f + 0.5f * (kThrone0 + kThrone1), 10.0f, kArena + kThroneUp);
        c.arena.entrance = f.P(kStepsU0 - kRun * float(kStepsN) - 0.75f, 10.0f, kArena);
        for (const glm::vec2 at : {glm::vec2(kClingX, kClingY), glm::vec2(kClingX, -kClingY), glm::vec2(-kClingX, kClingY), glm::vec2(-kClingX, -kClingY)})
            c.arena.clings.push_back(f.P(10.0f + at.x, 10.0f + at.y, kArena + 0.25f));
        for (const Island& i : kIslands)
            c.arena.islands.push_back(f.Box({10.0f + i.x - i.hx, 10.0f + i.y - i.hy, 10.0f + i.x + i.hx, 10.0f + i.y + i.hy}, kArena, kArena + kIslandUp));
        c.arena.ledgeFloor = f.floor + kArena - kLedgeDown;
        c.arena.portal = f.Box({kStepsU0, kStepsV0, kStepsU0 + 0.5f, kStepsV1}, kR, kR + 2.5f);
        c.arena.pocket = f.Box({kStepsU0, kStepsV0, kStepsU0 + 0.5f, kStepsV1}, kR - kSealDown, kR);
        c.arena.gather = f.P(1.5f, 2.5f, kR);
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
