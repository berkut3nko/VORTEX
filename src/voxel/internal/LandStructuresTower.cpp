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

// The summit tower (engine/docs/design/summit-tower.md): a square keep of 24 x 24 m on the landmark with the movement
// course of the starter guide inside. Its frame: (u, v) in [0, 20] over the hall inside the walls, u to the front (the
// door), turned in quarter turns like every structure; heights over the ground floor. The records and the course come
// from the same constants, so the guide's boxes always match the stone.

namespace vortex::voxel {

    namespace {

        // The decks' tops over the ground floor (summit-tower.md "The course"): each stage is one spell's reach.
        constexpr float kF0 = 0.0f;
        // Every deck is at most 6.875 m over the deck under its openings: a fall, a jump's 1.08 m in, stays under the 8 m
        // of fall damage (fight.md).
        constexpr float kF1 = 6.875f;               // stage 1: Updraft through a hole
        constexpr float kB = kF1 - 0.375f;          // stage 2: the dash's landing, 3 voxels under deck 1
        constexpr float kClimb = 2.0f;              // one Permafrost wall: 2 ledges, none over the head
        constexpr float kF2 = kB + 2.0f * kClimb;   // stage 3: Permafrost Climb up a shelf and a wall of 2 m each
        constexpr float kF3 = kF2 + 3.375f;         // stage 4: Rising Spire stairs up a 3.375 m wall (at most 6 m)
        constexpr float kF4 = kF3 + 3.5f;           // stage 5: Meteor Leap 3.5 m up over a pit
        constexpr float kF5 = kF4 + 6.875f;         // stage 7: Updraft through a hole
        constexpr float kR = kF5 + 2.0f * kClimb;   // stage 8: Permafrost Climb up a shelf and a wall to the top
        constexpr float kDeck = 1.0f;               // a deck's thickness
        constexpr float kIn = 20.0f, kWall = 2.0f;  // the hall and the walls
        constexpr float kParapet = 1.5f, kMerlon = 0.75f, kTurret = 4.0f;

        struct Rect {
            float u0, v0, u1, v1;
        };

        // The openings and the course's boxes in the hall's frame.
        constexpr Rect kHole1{0.0f, 0.0f, 3.5f, 3.5f};        // deck 1 over the stage 1 pad
        constexpr Rect kPit2{6.5f, 0.0f, 13.5f, 3.0f};        // the dash's pit in deck 1
        constexpr Rect kCorridorCeiling{6.5f, 0.0f, 13.5f, 3.0f};
        constexpr Rect kLanding2{13.5f, 0.0f, kIn, 3.0f};     // the dash's landing (3 voxels lower)
        constexpr Rect kWall2{6.5f, 3.0f, kIn, 4.0f};         // the corridor's inner wall, deck 1 to deck 2
        constexpr Rect kShelf3{16.0f, 0.0f, kIn, 3.0f};       // stage 3's shelf (its face the first wall at u 16)
        constexpr Rect kWall3{18.0f, 0.0f, kIn, 3.0f};        // stage 3's second wall (face at u 18) under deck 2
        constexpr Rect kNotch3{13.5f, 0.0f, 18.0f, 3.0f};     // deck 2 open over the landing and the shelf
        constexpr Rect kWall4{12.0f, 16.0f, 18.0f, 17.0f};    // the stairs' wall, deck 2 to deck 3
        constexpr Rect kSlot4{13.0f, 8.0f, 17.0f, 16.0f};     // deck 3 over the stairs
        constexpr Rect kPit5{3.0f, 13.0f, 9.5f, kIn};         // the leap's pit in deck 3
        constexpr Rect kLanding5{0.0f, 13.0f, 3.0f, kIn};     // deck 4: the leap's landing
        constexpr Rect kFarSide6{0.0f, 0.0f, 3.0f, 3.0f};     // deck 4: the bridge's far side, the stage 7 pad
        constexpr Rect kHole7{0.0f, 0.0f, 3.0f, 3.0f};        // deck 5 over the stage 7 pad (the far side exactly)
        constexpr Rect kShelf8{16.0f, 8.0f, kIn, 12.0f};      // stage 8's shelf (its face the first wall at u 16)
        constexpr Rect kWall8{18.0f, 8.0f, kIn, 12.0f};       // stage 8's second wall (face at u 18) under the top
        constexpr Rect kNotch8{15.0f, 8.0f, 18.0f, 12.0f};    // the top open over the first wall's ledges and the shelf
        constexpr Rect kAll{0.0f, 0.0f, kIn, kIn};

        // The trial lines (summit-tower.md "Trial lines", puzzles.md "The Ascent"): each beside its floor's learn line.
        // Floor 1, Updraft twice under a ceiling: the pad's Lift stops under deck 1, the feet hover 0.7 m over the ledge
        // beside it; the ledge's Lift rises through a hole in deck 1.
        constexpr float kLedgeT1 = 3.375f;                     // the ledge's top: over a jump's reach, under the hover
        constexpr Rect kPadT1{0.0f, 7.5f, 3.0f, 10.5f};        // ground floor, deck 1 over it; 1.5 m short of the ledge
        constexpr Rect kLedgeRectT1{0.0f, 12.0f, 3.0f, 15.0f}; // the ledge, and the hole in deck 1 over it
        // Floor 2, Dash twice: a corridor along -v from the lobby to the dash's landing, two pits of 7.125 m in deck 1 with a
        // 0.875 m slab between them; its walls go from deck 1 to deck 2. A dash drops 0.44 m: each leg lands 3 voxels lower
        // than it starts (a step 3 voxels high at the start, the slab at deck 1, the landing at the learn line's).
        constexpr float kLegT2 = 7.125f;                       // each pit: a dash and its carry reach about 1.14 x
        constexpr Rect kWestT2{12.5f, 3.0f, 13.5f, 18.5f};     // between it and the learn line; the lobby comes in north of it
        constexpr Rect kEastT2{16.0f, 3.0f, 17.0f, kIn};
        constexpr Rect kPitAT2{13.5f, 11.75f, 16.0f, 11.75f + kLegT2};
        constexpr Rect kPitBT2{13.5f, 3.75f, 16.0f, 3.75f + kLegT2};
        constexpr Rect kDoorT2{13.5f, 3.0f, 16.0f, 4.0f};      // the learn line's inner wall open onto the dash's landing
        constexpr Rect kStepT2{13.5f, 11.75f + kLegT2, 16.0f, kIn};
        constexpr float kStepUpT2 = 0.375f;
        // Floor 3, Permafrost Climb up three walls of 2 m (the climb's ledges stand on walls up to 2.25 m: 1.125 x) from
        // deck 1 to 1 m under deck 3, beside the leap's pit; a hole in deck 2 over the first wall's ledges and its top.
        // Deck 3 closes the leap's pit over that hole (a fall from deck 4 there stays under 8 m).
        constexpr std::array<float, 3> kWallT3 = {3.5f, 5.5f, 7.5f};   // the faces (the walls run to u 9.5)
        constexpr float kVT3 = 17.0f;                          // the walls from v 17 to the north wall
        constexpr Rect kHoleT3{1.5f, kVT3, 5.5f, kIn};
        constexpr Rect kCoverT3{kPit5.u0, kVT3, 5.5f, kIn};
        // Floor 5, Meteor Leap from deck 3 over a pit to the far side of the bridge (deck 4): 9.75 m and 3.5 m up.
        constexpr float kLipT5 = 12.75f;
        constexpr Rect kPitT5{0.0f, 0.0f, kLipT5, kLipT5};

        /// The hall's frame turned into the world: (u, v) in metres, heights over the floor.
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
                const float top = kR;   // the walls' top: the platform's floor
                // The plinth under the ground floor, a bedrock core in it.
                Box({0.0f, 0.0f, kIn, kIn}, footing, F, granite);
                Box({0.5f, 0.5f, kIn - 0.5f, kIn - 0.5f}, footing, F - 0.5f, core);
                // The walls: 0.5 m of granite on each face round 1 m of bedrock, from the footing to the top.
                for (const Rect& r : WallRing(0.0f)) Box(r, footing, F + top, granite);
                for (const Rect& r : WallRing(0.5f)) Box(r, footing, F + top - 0.5f, core);
                // The hall's air: the summit's ground inside is cut down to the floor.
                Box(kAll, F + kF0, F + top - kDeck, 0);
                // The step out of the door onto the trail, the ground over it cut away.
                Box({kIn + kWall, 8.0f, kIn + kWall + 2.5f, 12.0f}, footing, F, granite);
                Box({kIn + kWall, 8.0f, kIn + kWall + 3.0f, 12.0f}, F, F + 3.5f, 0);
                // String courses a voxel proud at each deck's level: the storeys read from outside.
                for (const float h : {kF1, kF3, kF5}) Course(F + h - 0.375f, F + h - 0.125f, trim);

                // The decks.
                Deck(kF1, {kAll});
                Box(kHole1, F + kF1 - kDeck, F + kF1, 0);
                Box(kPit2, F + kF1 - kDeck, F + kF1, 0);
                Box(kLanding2, F + kB, F + kF1, 0);
                Box(kLanding2, F + kB - 0.25f, F + kB, granite);
                Slab(kCorridorCeiling, kF1 + 2.25f, kF1 + 3.0f);
                Slab(kWall2, kF1, kF2 - kDeck, 0.25f);
                Deck(kF2, {kAll});
                Box(kNotch3, F + kF2 - kDeck, F + kF2, 0);
                Slab(kShelf3, kB, kB + kClimb);
                Slab(kWall3, kB + kClimb, kF2 - kDeck, 0.25f);
                Slab(kWall4, kF2, kF3 - kDeck, 0.25f);
                Deck(kF3, {kAll});
                Box(kSlot4, F + kF3 - kDeck, F + kF3, 0);
                Box(kPit5, F + kF3 - kDeck, F + kF3, 0);
                Deck(kF4, {kLanding5, kFarSide6});
                Deck(kF5, {kAll});
                Box(kHole7, F + kF5 - kDeck, F + kF5, 0);
                Deck(kR, {kAll});
                Box(kNotch8, F + kR - kDeck, F + kR, 0);
                Slab(kShelf8, kF5, kF5 + kClimb);
                Slab(kWall8, kF5 + kClimb, kR - kDeck, 0.25f);

                // The trial lines.
                Slab(kLedgeRectT1, kLedgeT1 - 0.5f, kLedgeT1);
                Box(kLedgeRectT1, F + kF1 - kDeck, F + kF1, 0);
                Slab(kWestT2, kF1, kF2 - kDeck, 0.25f);
                Slab(kEastT2, kF1, kF2 - kDeck, 0.25f);
                Box(kDoorT2, F + kF1, F + kF2 - kDeck, 0);
                Box(kPitAT2, F + kF1 - kDeck, F + kF1, 0);
                Box(kPitBT2, F + kF1 - kDeck, F + kF1, 0);
                Box(kStepT2, F + kF1, F + kF1 + kStepUpT2, granite);
                for (size_t k = 0; k < kWallT3.size(); ++k)
                    Slab({kWallT3[k], kVT3, k + 1 < kWallT3.size() ? kWallT3[k + 1] : 9.5f, kIn}, kF1, kF1 + float(k + 1) * kClimb, 0.25f);
                Box(kHoleT3, F + kF2 - kDeck, F + kF2, 0);
                Deck(kF3, {kCoverT3});
                Box(kPitT5, F + kF3 - kDeck, F + kF3, 0);

                // The marks: gold pads under the Updraft holes, damp granite on the faces to climb or to stair.
                Box({0.75f, 0.75f, 2.75f, 2.75f}, F + kF0 - vs, F + kF0, pad);
                Box({0.5f, 0.5f, 2.5f, 2.5f}, F + kF4 - vs, F + kF4, pad);
                Box({kShelf3.u0, 0.5f, kShelf3.u0 + vs, 2.5f}, F + kB, F + kB + kClimb, marker);
                Box({kWall3.u0, 0.5f, kWall3.u0 + vs, 2.5f}, F + kB + kClimb, F + kF2, marker);
                Box({kShelf8.u0, 9.0f, kShelf8.u0 + vs, 11.0f}, F + kF5, F + kF5 + kClimb, marker);
                Box({kWall8.u0, 9.0f, kWall8.u0 + vs, 11.0f}, F + kF5 + kClimb, F + kR, marker);
                Box({13.0f, 16.0f, 17.0f, 16.0f + vs}, F + kF2, F + kF3 - kDeck, marker);
                // The edges to jump from: a trim line at the dash's pit and the leap's pit.
                Box({kPit2.u0 - 0.25f, 0.0f, kPit2.u0, 3.0f}, F + kF1 - vs, F + kF1, trim);
                Box({kPit5.u1, kPit5.v0, kPit5.u1 + 0.25f, kIn}, F + kF3 - vs, F + kF3, trim);
                // The trials' marks: a pad, damp faces, and trim at the edges to dash and leap from.
                Box({0.75f, kPadT1.v0 + 0.75f, 2.25f, kPadT1.v1 - 0.75f}, F + kF0 - vs, F + kF0, pad);
                for (size_t k = 0; k < kWallT3.size(); ++k)
                    Box({kWallT3[k], kVT3 + 0.5f, kWallT3[k] + vs, kIn - 0.5f}, F + kF1 + float(k) * kClimb, F + kF1 + float(k + 1) * kClimb, marker);
                Box({kPitAT2.u0, kPitAT2.v1, kPitAT2.u1, kPitAT2.v1 + 0.25f}, F + kF1 - vs, F + kF1, trim);
                Box({kLipT5, 0.0f, kLipT5 + 0.25f, kLipT5}, F + kF3 - vs, F + kF3, trim);

                // The door to the trail and the arrow slits (0.375 m: no one fits through).
                Box({kIn - 0.25f, 8.5f, kIn + kWall + 0.25f, 11.5f}, F + kF0, F + kF0 + 3.5f, 0);
                Box({kIn, 8.25f, kIn + kWall, 8.5f}, F + kF0, F + kF0 + 3.75f, trim);
                Box({kIn, 11.5f, kIn + kWall, 11.75f}, F + kF0, F + kF0 + 3.75f, trim);
                Box({kIn, 8.25f, kIn + kWall, 11.75f}, F + kF0 + 3.5f, F + kF0 + 3.75f, trim);
                const std::array<std::array<float, 2>, 6> slits = {{{kF0 + 2.5f, kF0 + 4.5f}, {kF1 + 0.75f, kF1 + 2.25f},
                                                                     {kF2 + 1.5f, kF2 + 3.5f}, {kF3 + 1.0f, kF3 + 2.5f},
                                                                     {kF4 + 2.0f, kF4 + 4.0f}, {kF5 + 0.75f, kF5 + 2.25f}}};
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

                // A light at each stage's and each trial's start (FortPlan::lights; the game makes a scene light of it).
                const glm::vec3 warm(1.0f, 0.72f, 0.42f);
                const SummitTowerCourse course = SummitTowerCourseOf(m_Site);
                std::vector<glm::vec3> starts;
                for (const SummitTowerStage& s : course.stages) starts.push_back(s.start);
                for (const SummitTowerTrial& t : course.trials) starts.push_back(t.steps.front().from);
                for (const glm::vec3& start : starts) {
                    FortLight l;
                    l.at = start + glm::vec3(0.0f, 2.75f, 0.0f);
                    l.color = warm;
                    l.intensity = 5.0f;
                    l.radius = 11.0f;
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
            /// A deck: 1 m of granite with a bedrock core 0.5 m thick, inset 0.25 m from its edges, top at `h`.
            void Deck(float h, std::initializer_list<Rect> rects) {
                for (const Rect& r : rects) Slab(r, h - kDeck, h);
            }
            /// A granite slab or wall from h0 to h1 with a bedrock core `in` from every face.
            void Slab(const Rect& r, float h0, float h1, float in = 0.25f) {
                const uint8_t granite = landbuild::Or(m.granite, m.stone), core = landbuild::Or(m.bedrock, granite);
                const float F = f.floor;
                Box(r, F + h0, F + h1, granite);
                const bool tall = h1 - h0 > 2.0f;   // a wall: its core to the deck over and under it
                Box({r.u0 + in, r.v0 + in, r.u1 - in, r.v1 - in}, F + h0 + (tall ? 0.0f : in), F + h1 - (tall ? 0.0f : in), core);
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
        case TowerMove::PermafrostClimb: return "Permafrost Climb";
        case TowerMove::SpireStairs: return "Rising Spire";
        case TowerMove::MeteorLeap: return "Meteor Leap";
        case TowerMove::SpireBridge: return "Rising Spire";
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

    int SummitTowerCourse::TrialAt(const glm::vec3& feet) const {
        if (!placed) return -1;
        for (size_t k = 0; k < trials.size(); ++k)
            if (trials[k].zone.Contains(feet)) return int(k);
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
        const auto stage = [&](TowerMove move, const Rect& zone, float z0, float z1, glm::vec3 start, glm::vec3 aim, glm::vec3 exit, float floor,
                               float goalFloor) {
            SummitTowerStage s;
            s.move = move;
            s.zone = f.Box(zone, z0, z1);
            s.start = f.P(start.x, start.y, start.z);
            s.aim = f.P(aim.x, aim.y, aim.z);
            s.from = s.aim;
            s.exit = f.P(exit.x, exit.y, exit.z);
            s.shelf = s.aim2 = s.exit;
            s.floor = f.floor + floor;
            s.goalFloor = f.floor + goalFloor;
            c.stages.push_back(s);
            return c.stages.size() - 1;
        };
        const float eye = 1.62f;
        // 1: Updraft on the pad under the hole in deck 1; step off over the deck.
        stage(TowerMove::Updraft, kAll, kF0 - 0.5f, kF0 + 6.0f, {1.75f, 1.75f, kF0}, {1.75f, 2.5f, kF0}, {1.75f, 5.5f, kF1}, kF0, kF1);
        // 2: Dash from the pit's edge along the corridor to the landing.
        stage(TowerMove::Dash, kAll, kF1 - 0.3f, kF1 + 2.5f, {kPit2.u0 - 0.35f, 1.5f, kF1}, {kPit2.u1 + 1.0f, 1.5f, kF1 + 1.0f}, {16.5f, 1.5f, kB}, kF1, kB);
        // 3: Permafrost Climb up the shelf's damp face, then up the wall's to deck 2.
        const size_t climb3 = stage(TowerMove::PermafrostClimb, kLanding2, kB - 0.5f, kF2 - 0.3f, {kShelf3.u0 - 1.4f, 1.5f, kB},
                                    {kShelf3.u0, 1.5f, kB + eye}, {kIn - 1.0f, 1.5f, kF2}, kB, kF2);
        c.stages[climb3].shelf = f.P(kShelf3.u0 + 1.0f, 1.5f, kB + kClimb);
        c.stages[climb3].aim2 = f.P(kWall3.u0, 1.5f, kB + kClimb + eye);
        // 4: Rising Spire at the stairs' wall: stairs from deck 2 to its top, deck 3.
        stage(TowerMove::SpireStairs, kAll, kF2 - 0.3f, kF3 - 0.4f, {15.0f, 6.5f, kF2}, {15.0f, kWall4.v0, kF2 + eye}, {15.0f, 18.25f, kF3}, kF2, kF3);
        // 5: Meteor Leap from the pit's edge to deck 4.
        stage(TowerMove::MeteorLeap, kAll, kF3 - 0.3f, kF3 + 3.0f, {kPit5.u1 + 0.35f, 16.5f, kF3}, {1.75f, 16.5f, kF4}, {1.75f, 16.5f, kF4}, kF3, kF4);
        // 6: Rising Spire drawn from the landing's edge across the chasm to the far side.
        const size_t bridge =
            stage(TowerMove::SpireBridge, {0.0f, kFarSide6.v1, 3.0f, kIn}, kF4 - 0.3f, kF4 + 3.0f, {1.5f, kLanding5.v0 + 0.4f, kF4},
                  {1.5f, kFarSide6.v1 - 0.25f, kF4}, {1.5f, 1.5f, kF4}, kF4, kF4);
        c.stages[bridge].from = f.P(1.5f, kLanding5.v0 + 0.2f, kF4);
        // 7: Updraft on the far side's pad through the hole in deck 5.
        stage(TowerMove::Updraft, {0.0f, 0.0f, 3.5f, kFarSide6.v1}, kF4 - 0.3f, kF4 + 3.0f, {1.5f, 1.5f, kF4}, {1.5f, 2.25f, kF4}, {1.75f, 5.5f, kF5},
              kF4, kF5);
        // 8: Permafrost Climb up the shelf's damp face, then up the wall's through the notch to the top.
        const size_t climb8 = stage(TowerMove::PermafrostClimb, kAll, kF5 - 0.3f, kF5 + 3.0f, {kShelf8.u0 - 1.4f, 10.0f, kF5},
                                    {kShelf8.u0, 10.0f, kF5 + eye}, {kIn - 1.0f, 10.0f, kR}, kF5, kR);
        c.stages[climb8].shelf = f.P(kShelf8.u0 + 1.0f, 10.0f, kF5 + kClimb);
        c.stages[climb8].aim2 = f.P(kWall8.u0, 10.0f, kF5 + kClimb + eye);

        // The trial lines, in the Ascent's floor order. A step's points: the feet where it starts, the cast's aim, the
        // feet once it is done.
        const auto trial = [&](int floor, TowerMove move, const Rect& zone, float z0, float z1, const Rect& goal, float goalFloor, float gap) {
            SummitTowerTrial t;
            t.floor = floor;
            t.move = move;
            t.zone = f.Box(zone, z0, z1);
            t.goal = f.Box(goal, goalFloor - 0.3f, goalFloor + 2.0f);
            t.gap = gap;
            c.trials.push_back(t);
            return c.trials.size() - 1;
        };
        const auto step = [&](size_t t, TowerMove move, glm::vec3 from, glm::vec3 aim, glm::vec3 onto) {
            c.trials[t].steps.push_back({move, f.P(from.x, from.y, from.z), f.P(aim.x, aim.y, aim.z), f.P(onto.x, onto.y, onto.z)});
        };
        // Floor 1: Updraft on the pad, hover under deck 1, step onto the ledge; Updraft on the ledge through the hole.
        const size_t t1 = trial(1, TowerMove::Updraft, {0.0f, kPadT1.v0, 3.0f, kLedgeRectT1.v1}, kF0 - 0.5f, kF1 - kDeck, {0.0f, 15.0f, 3.5f, 17.0f},
                                kF1, kLedgeT1);
        const float v1 = 0.5f * (kPadT1.v0 + kPadT1.v1);
        step(t1, TowerMove::Updraft, {1.5f, v1, kF0}, {1.5f, v1 + 0.5f, kF0}, {1.5f, 13.5f, kLedgeT1});
        step(t1, TowerMove::Updraft, {1.5f, 13.5f, kLedgeT1}, {1.5f, 14.0f, kLedgeT1}, {1.5f, 16.0f, kF1});
        // Floor 2: Dash from the corridor's edge over the first pit, and at once over the second to the dash's landing.
        const size_t t2 = trial(2, TowerMove::Dash, {kPitBT2.u0, kPitBT2.v0, kPitBT2.u1, kIn}, kF1 - 0.3f, kF1 + 2.5f,
                                {kPitBT2.u0, 0.0f, kPitBT2.u1, kPitBT2.v0}, kB, kLegT2);
        const float u2 = 0.5f * (kPitAT2.u0 + kPitAT2.u1);
        step(t2, TowerMove::Dash, {u2, kPitAT2.v1 + 0.35f, kF1 + kStepUpT2}, {u2, kPitAT2.v0 - 0.5f, kF1 + 1.0f}, {u2, kPitAT2.v0 - 0.5f, kF1});
        step(t2, TowerMove::Dash, {u2, kPitAT2.v0 - 0.5f, kF1}, {u2, 1.5f, kB + 1.0f}, {u2, 1.5f, kB});
        // Floor 3: Permafrost Climb up each wall's damp face onto its top; from the last, a jump onto deck 3.
        const size_t t3 = trial(3, TowerMove::PermafrostClimb, {0.0f, kVT3, 9.5f, kIn}, kF1 - 0.3f, kF3 - 0.3f, {9.5f, kVT3, 12.5f, kIn}, kF3, kClimb);
        const float v3 = 18.5f;
        for (size_t k = 0; k < kWallT3.size(); ++k) {
            const float floor = kF1 + float(k) * kClimb;
            step(t3, TowerMove::PermafrostClimb, {kWallT3[k] - 1.4f, v3, floor}, {kWallT3[k], v3, floor + eye}, {kWallT3[k] + 1.0f, v3, floor + kClimb});
        }
        // Floor 5: Meteor Leap from the pit's lip to the far side of the bridge, 3.5 m up.
        const size_t t5 = trial(5, TowerMove::MeteorLeap, {kLipT5, 0.0f, 17.0f, 8.0f}, kF3 - 0.3f, kF3 + 3.0f, kFarSide6, kF4, kLipT5 - kFarSide6.u1);
        step(t5, TowerMove::MeteorLeap, {kLipT5 + 0.35f, 1.5f, kF3}, {2.25f, 1.5f, kF4}, {1.5f, 1.5f, kF4});

        const float p = 0.75f;
        c.top = f.Box({-kWall + p, -kWall + p, kIn + kWall - p, kIn + kWall - p}, kR - 0.3f, kR + 6.0f);
        c.topFloor = f.floor + kR;
        c.door = f.P(kIn + kWall + 1.5f, 10.0f, kF0);
        c.centre = f.P(0.5f * kIn, 0.5f * kIn, kF0);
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

        /// The summit tower on the map: its ground floor at the highest ground of the step out of its door (the summit's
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
