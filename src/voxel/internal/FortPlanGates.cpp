module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module vortex.voxel;

import :fortplanner;

// Hollowkeep's plan, sections 5-11: the gates, the keep, its stairs, the Horn walkway, the hall and the chapel, the
// lean-tos. FortPlanner::Plan (Fort.cpp) runs the steps in order.

namespace vortex::voxel::fortplan {

    void FortPlanner::Gatehouse() {
        // 5. G2, the gatehouse (castle-siege.md "Room list"): 10 x 10 m on the curtain's line, its passage 4 m wide along x
        // from the barbican's court into the outer ward; the murder room over the vault (floor 5 m) and the winch room at
        // the walks' level (8.8 m) with doors onto the barbican's north and east walks and the curtain.
        pinLiftOf(plan.terraces[kFortWardOuter]);
        // The barbican's court lies `drop` under the outer ward (castle-siege.md "The castle on its hill" 4).
        const float drop = plan.terraces[kFortWardOuter] - plan.terraces[kFortWardBarbican];
        {
            fbox(14.0f, -1.25f, 24.0f, 9.0f, -1.5f, 4.0f, m.granite);
            fbox(14.0f, -1.25f, 24.0f, 9.0f, 4.0f, 14.0f, m.ashlar);
            // The crown: a parapet 0.5 m thick with merlons round the flat top.
            for (int side = 0; side < 4; ++side) {
                const float x0 = side == 1 ? 23.5f : 14.0f, x1 = side == 0 ? 14.5f : 24.0f;
                const float z0 = side == 3 ? 8.5f : -1.25f, z1 = side == 2 ? -0.75f : 9.0f;
                fbox(x0, z0, x1, z1, 14.0f, 14.0f + kParapet, m.ashlar);
                const bool alongX = side >= 2;
                const float from = alongX ? 14.0f : -1.25f, to = alongX ? 24.0f : 9.0f;
                for (float a = from; a < to; a += 2.75f) {
                    const float b = std::min(to, a + 2.0f);
                    if (alongX) fbox(a, z0, b, z1, 14.0f + kParapet, 14.0f + kParapet + kMerlon, m.ashlar);
                    else fbox(x0, a, x1, b, 14.0f + kParapet, 14.0f + kParapet + kMerlon, m.ashlar);
                }
            }
            // The passage: walls to 2.5 m and a barrel vault to 4.5 m.
            fbox(14.0f, 3.0f, 24.0f, 7.0f, 0.0f, 2.5f, 0);
            {
                FortRecord v;
                v.shape = FortShape::Vault;
                const glm::vec2 a = P(14.0f, 3.0f), b = P(24.0f, 7.0f);
                v.a = glm::min(a, b);
                v.b = glm::max(a, b);
                v.id = std::abs(E.x) > 0.5f ? 0 : 1;   // along the passage (plan x)
                v.lo = Yat(2.5f, 19.0f, 5.0f);
                v.half = 2.0f;
                SetFortBounds(v, vs, v.a, v.b, v.lo, v.lo + v.half);
                plan.records.push_back(v);
            }
            // The outer portcullis' groove across the passage at x = 15, and its slot up into the murder room.
            fbox(14.75f, 2.75f, 15.25f, 7.25f, 0.0f, 8.55f, 0);
            // Steps from the barbican's court up to the passage, 0.25 m each, as long as the court leaves room (x 8.5-14).
            {
                const int steps = std::max(1, int(std::lround(drop / 0.25f)) - 1);
                const float run = std::min(0.75f, 5.5f / float(steps));
                for (int k = 0; k < steps; ++k)
                    fbox(14.0f - run * float(steps - k), 3.0f, 14.0f, 7.0f, -drop - 0.5f, -drop + 0.25f * float(k + 1), m.ashlar);
            }
            // The rooms: the murder room (5-8.55 m) and the winch room (8.8-13 m) over it.
            fbox(15.0f, 0.0f, 23.0f, 8.0f, 4.5f, 5.0f, m.planks);
            fbox(15.0f, 0.0f, 23.0f, 8.0f, 5.0f, 8.55f, 0);
            fbox(15.0f, 0.0f, 23.0f, 8.0f, 8.55f, 8.8f, m.planks);
            fbox(15.0f, 0.0f, 23.0f, 8.0f, 8.8f, 13.0f, 0);
            // A stone stair along the east wall from the murder room up to the winch room (16 steps), its well open.
            fbox(21.5f, 4.0f, 23.0f, 8.0f, 8.55f, 8.8f, 0);
            for (int k = 0; k < 16; ++k) {
                const float z1 = 8.0f - 0.25f * float(k), top = 5.0f + 3.8f * float(k + 1) / 16.0f;
                fbox(21.5f, z1 - 0.25f, 23.0f, z1, 5.0f, top, m.ashlar);
            }
            fbox(14.75f, 2.75f, 15.25f, 7.25f, 4.5f, 5.0f, 0);   // the slot through the murder room's floor
            // The inner portcullis' groove 6 m further in (x = 21) and its slot; 5 murder holes between the grooves through
            // the vault's crown into the murder room (castle-siege.md "Gates and doors").
            fbox(20.75f, 2.75f, 21.25f, 7.25f, 0.0f, 8.55f, 0);
            for (const float x : {16.0f, 17.0f, 18.0f, 19.0f, 20.0f}) fbox(x - 0.25f, 4.75f, x + 0.25f, 5.25f, 4.0f, 5.0f, 0);
            plan.gates.push_back({P3(15.0f, 0.0f, 3.0f), P3(15.0f, 0.0f, 7.0f), 4.0f, P3(19.25f, 5.0f, 1.0f)});
            plan.gates.push_back({P3(21.0f, 0.0f, 3.0f), P3(21.0f, 0.0f, 7.0f), 4.0f, P3(17.5f, kWalk, 1.0f)});
            // The doors onto the walks: the barbican's north walk (west), the curtain's (east), the barbican's east walk
            // (south).
            fbox(14.0f, -0.25f, 15.0f, 0.75f, kWalk, kWalk + 2.25f, 0);
            fbox(23.0f, -0.25f, 24.25f, 0.75f, kWalk, kWalk + 2.25f, 0);
            fbox(15.25f, 8.0f, 16.25f, 9.25f, kWalk, kWalk + 2.25f, 0);
            // The lever stands by the north wall, 4 m from the outer portcullis (fortress.md: 3 m and more).
            plan.guardLever = P3(19.25f, 5.0f, 1.0f);
        }
        mark(FortPart::Gatehouse);
        unpin();
    }

    void FortPlanner::Gates() {
        const auto lift = [&](int w) { return plan.terraces[size_t(w)] - kFortWardDesign[w]; };
        pinLiftOf(lift(kFortWardOuter));
        // The jambs beside G2's grooves are ashlar, not the batter's granite: the gate by force bores or blasts a way round
        // a dropped portcullis there (castle-siege.md R1). They reach the passage's face (z 3): a jamb that stopped 0.25 m
        // short left granite between the notch and the passage, open only in the groove. The groove (cut before) stays open.
        // Past the groove they reach 1.5 m in: a body (0.6 m) that came round the bars turns back into the passage there,
        // clear of the bars and of the granite beyond the notch.
        for (const float x : {15.0f, 21.0f}) {
            fbox(x - 1.0f, 1.75f, x + 1.5f, 2.75f, 0.0f, 2.25f, m.ashlar);
            fbox(x - 1.0f, 2.75f, x - 0.25f, 3.0f, 0.0f, 2.25f, m.ashlar);
            fbox(x + 0.25f, 2.75f, x + 1.5f, 3.0f, 0.0f, 2.25f, m.ashlar);
        }
        // 6. G1: the passage through the barbican's west wall between its gate towers, 4 m wide and 4 m high, a lintel and
        // the parapet over it; the drawbridge's deck over the ditch on 2 trestles (a fixed bridge until [mech-3]).
        pinLiftOf(lift(kFortWardBarbican));
        {
            fbox(-1.25f, 10.0f, 1.25f, 14.0f, 3.0f, kWalk, m.ashlar);
            fbox(-1.25f, 10.0f, -0.75f, 14.0f, kWalk, kWalk + kParapet, m.ashlar);
            fbox(-1.25f, 10.0f, 1.25f, 14.0f, -1.5f, -1.0f, m.granite);
            fbox(-3.0f, 10.0f, 1.25f, 14.0f, -1.0f, 3.0f, 0);   // the passage cut down to the barbican's floor
            fbox(-10.0f, 10.0f, -1.25f, 14.0f, -1.25f, -1.0f, m.planks);
            for (const float x : {-7.0f, -4.0f})
                for (const float z : {10.25f, 13.75f}) fbox(x - 0.25f, z - 0.25f, x + 0.25f, z + 0.25f, -6.5f, -1.25f, m.wood);
            for (const float x : {-7.0f, -4.0f}) fbox(x - 0.25f, 10.0f, x + 0.25f, 14.0f, -1.5f, -1.25f, m.wood);
        }
        // 7. G3, the inner gate (castle-siege.md "Room list"): a square gate tower 8 x 10 m at the core's corner; its passage
        // 3 m wide enters from the ramp going east and turns south into the core (the dog-leg). It is the core's: its
        // heights are over the core's terrace, its foot down on the outer ward's.
        pinLiftOf(lift(kFortWardCore));
        {
            fbox(84.0f, 21.0f, 92.0f, 31.0f, -1.5f - (lift(kFortWardCore) - lift(kFortWardOuter)), 6.0f, m.granite);
            fbox(84.0f, 21.0f, 92.0f, 31.0f, 6.0f, 18.0f, m.ashlar);
            for (int side = 0; side < 4; ++side) {
                const float x0 = side == 1 ? 91.5f : 84.0f, x1 = side == 0 ? 84.5f : 92.0f;
                const float z0 = side == 3 ? 30.5f : 21.0f, z1 = side == 2 ? 21.5f : 31.0f;
                fbox(x0, z0, x1, z1, 18.0f, 18.0f + kParapet, m.ashlar);
                const bool alongX = side >= 2;
                const float from = alongX ? 84.0f : 21.0f, to = alongX ? 92.0f : 31.0f;
                for (float a = from; a < to; a += 2.75f) {
                    const float b = std::min(to, a + 2.0f);
                    if (alongX) fbox(a, z0, b, z1, 18.0f + kParapet, 18.0f + kParapet + kMerlon, m.ashlar);
                    else fbox(x0, a, x1, b, 18.0f + kParapet, 18.0f + kParapet + kMerlon, m.ashlar);
                }
            }
            fbox(84.0f, 23.5f, 88.5f, 26.5f, 4.0f, 7.5f, 0);
            fbox(85.5f, 23.5f, 88.5f, 31.0f, 4.0f, 7.5f, 0);
            // The upper room at the core's walk (12.8 m), its door onto the core's north walk.
            fbox(85.0f, 22.0f, 91.0f, 30.0f, 12.8f, 17.0f, 0);
            // The portcullis' groove before the turn (x = 85) and its slot; the murder room over the passage (8 m) with 2 holes
            // over the turn and a stair up to the upper room; its lever 3.5 m from the portcullis.
            fbox(85.0f, 22.0f, 91.0f, 30.0f, 8.0f, 12.3f, 0);
            fbox(84.75f, 23.25f, 85.25f, 26.75f, 4.0f, 11.5f, 0);
            for (const float z : {25.0f, 28.5f}) fbox(86.75f, z - 0.25f, 87.25f, z + 0.25f, 7.5f, 8.0f, 0);
            fbox(89.75f, 24.75f, 91.0f, 29.75f, 12.3f, 12.8f, 0);
            for (int k = 0; k < 19; ++k) {
                const float z1 = 29.75f - 0.25f * float(k), top = 8.0f + 4.8f * float(k + 1) / 19.0f;
                fbox(89.75f, z1 - 0.25f, 91.0f, z1, 8.0f, top, m.ashlar);
            }
            plan.gates.push_back({P3(85.0f, 4.0f, 23.5f), P3(85.0f, 4.0f, 26.5f), 3.5f, P3(88.5f, 8.0f, 23.5f)});
            // The defenders' way in from the core: a stair up the passage's east side to the murder room.
            fbox(88.5f, 26.5f, 89.5f, 30.5f, 4.0f, 10.5f, 0);
            for (int k = 0; k < 16; ++k) {
                const float z1 = 30.5f - 0.25f * float(k), top = 4.0f + 0.25f * float(k + 1);
                fbox(88.5f, z1 - 0.25f, 89.5f, z1, 3.5f, top, m.ashlar);
            }
            fbox(84.0f, 28.75f, 85.0f, 29.75f, kCoreWalk, kCoreWalk + 2.25f, 0);
        }
        mark(FortPart::Gatehouse);

        // G3's jamb beside its groove, ashlar as G2's, to the passage's face (z 23.5) on both sides of the groove (stamped
        // after it).
        fbox(84.0f, 22.25f, 86.0f, 23.25f, 4.0f, 6.25f, m.ashlar);
        fbox(84.0f, 23.25f, 84.75f, 23.5f, 4.0f, 6.25f, m.ashlar);
        fbox(85.25f, 23.25f, 86.0f, 23.5f, 4.0f, 6.25f, m.ashlar);
        unpin();
    }

    void FortPlanner::Keep() {
        // 8. The keep (fortress.md "Towers") on the Anvil, 16 x 16 m and 22 m high, its door west towards the core; the
        // sanctum is its ground floor (fight.md "Siege").
        const size_t keepBlock = block(FortBlock::Keep, {kKeepX, kKeepZ}, west, 8.0f, 12.0f, 34.0f);
        plan.records[keepBlock].trim = FortTrim_Machicolations;
        {
            const glm::vec2 axis = plan.records[keepBlock].b, side(-axis.y, axis.x);
            const float top = Yat(34.0f, kKeepX, kKeepZ);
            const auto roof = [&](glm::vec2 c, float half, float eave, float pitch) {
                const float reach = half * (std::abs(axis.x) + std::abs(axis.y)) + 0.5f + vs;
                plan.records.push_back(FortConeRecord(c, axis, FortBlock::Keep, half, eave, pitch, m.slate, reach, vs));
            };
            // The middle spire stays clear of the stair's shaft, so the stair comes out onto the roof walk.
            roof(plan.keep, 2.25f, top, 2.75f);
            for (const float du : {-6.75f, 6.75f})
                for (const float dv : {-6.75f, 6.75f}) roof(plan.keep + axis * du + side * dv, 1.5f, top + 2.5f + kMerlon, 2.0f);
        }
        mark(FortPart::Keep);
    }

    void FortPlanner::KeepStairs() {
        // 9. The keep's timber stair (castle-siege.md "Room list", fortress.md N5): 1.5 m wide from the core's floor up the
        // Anvil's face to a landing at the keep's door; posts under each 2 m. It is a joint (castle-siege.md "The castle on
        // its hill" 4): its rise is the keep's terrace over the core's, a step of 0.25 m a 0.25 m. Up to 8 m it is one
        // flight north from z 46; higher it turns west of the landing's crib (x 86.25-89, which a flight under it would
        // run into): a flight north on x 84.5-86 to a landing at zTurn, a flight back south on x 82.75-84.25 to the
        // keep's landing at z 40. The heights below are the frame's (no lift).
        const float core = plan.terraces[kFortWardCore], keep = plan.terraces[kFortWardKeep], rise = keep - core;
        pinLiftOf(0.0f);
        {
            // A step: a timber crib from the core's floor, planks on top.
            const auto step = [&](float x0, float x1, float z0, float z1, float top) {
                fbox(x0, z0, x1, z1, core - 0.5f, top - 0.25f, m.wood);
                fbox(x0, z0, x1, z1, top - 0.25f, top, m.planks);
            };
            const int count = int(std::lround(rise / 0.25f));
            if (rise <= 8.0f + 1.0e-3f) {
                for (int k = 0; k < count; ++k) {
                    const float z1 = 46.0f - 0.25f * float(k);
                    step(86.25f, 87.75f, z1 - 0.25f, z1, core + 0.25f * float(k + 1));
                }
                fbox(86.25f, 37.0f, 89.0f, 41.0f, core - 0.5f, keep - 0.25f, m.wood);
                fbox(86.25f, 37.0f, 93.0f, 41.0f, keep - 0.25f, keep, m.planks);
            } else {
                const float zTurn = std::floor((86.0f - rise) * 2.0f) * 0.25f;   // runs 46 - zTurn and 40 - zTurn
                const int north = int(std::lround((46.0f - zTurn) / 0.25f));
                for (int k = 0; k < north; ++k) {
                    const float z1 = 46.0f - 0.25f * float(k);
                    step(84.5f, 86.0f, z1 - 0.25f, z1, core + 0.25f * float(k + 1));
                }
                const float turn = core + 0.25f * float(north);
                fbox(82.75f, zTurn - 1.5f, 86.0f, zTurn, core - 0.5f, turn - 0.25f, m.wood);
                fbox(82.75f, zTurn - 1.5f, 86.0f, zTurn, turn - 0.25f, turn, m.planks);
                const int south = count - north;
                for (int k = 0; k < south; ++k) {
                    const float z0 = zTurn + 0.25f * float(k);
                    step(82.75f, 84.25f, z0, z0 + 0.25f, turn + 0.25f * float(k + 1));
                }
                // The landing: from the south flight's top east over the north flight (2.25 m or more over its steps
                // there) to the keep's door; it starts where the south flight ends (z 40, or 0.25 m short of it when the
                // rise is no whole half metre).
                const float zEnd = zTurn + 0.25f * float(south);
                fbox(82.75f, zEnd, 86.25f, 41.0f, keep - 0.5f, keep, m.planks);
                fbox(86.25f, 37.0f, 89.0f, 41.0f, keep - 2.5f, keep - 0.25f, m.wood);
                fbox(86.25f, 37.0f, 93.0f, 41.0f, keep - 0.25f, keep, m.planks);
            }
        }
        // A stone stair against the core's west wall from its floor north up to the wall walk (8.8 m in 35 steps); from
        // the walk a plank deck crosses the Horn crag to the Horn tower's door at its first floor (13 m).
        pinLiftOf(plan.terraces[kFortWardCore] - 4.0f);
        {
            for (int k = 0; k < 35; ++k) {
                const float z1 = 45.75f - 0.25f * float(k), top = 4.0f + kWalk * float(k + 1) / 35.0f;
                fbox(32.0f, z1 - 0.25f, 33.5f, z1, 3.5f, top, m.ashlar);
            }
            fbox(30.0f, 38.75f, 30.75f, 40.25f, kCoreWalk, kCoreWalk + 2.25f, 0);
            // The deck to the Horn's door (13 m over the Horn's terrace) from the core's walk: level when they meet,
            // else sloping (a joint).
            const float door = 13.0f + (plan.terraces[kFortWardHorn] - 10.0f) - (plan.terraces[kFortWardCore] - 4.0f);
            beam({24.5f, 39.5f}, {30.75f, 39.5f}, 0.75f, door - 0.25f, door, m.planks, kCoreWalk - door);
        }
        // The rock stair (castle-siege.md "Room list"): cut into the Anvil's west face from the core's floor by G3 up to
        // the crag's top. Up to 8 m it is a straight cut, 1 m wide, south; higher a spiral cut in the rock, its door west
        // to the core at its foot, its top out onto the Anvil.
        pinLiftOf(0.0f);
        if (rise <= 8.0f + 1.0e-3f) {
            fbox(87.5f, 31.25f, 90.5f, 32.75f, core, core + 2.25f, 0);
            const int count = int(std::lround(rise / 0.25f));
            for (int k = 0; k < count; ++k) {
                const float z0 = 32.75f + 12.25f * float(k) / float(count), z1 = 32.75f + 12.25f * float(k + 1) / float(count);
                fbox(89.5f, z0, 90.5f, z1, core + 0.25f * float(k + 1), keep + 3.0f, 0);
            }
        } else {
            fbox(87.5f, 32.5f, 90.0f, 34.0f, core, core + 2.25f, 0);
            spiral({90.75f, 33.25f}, core, keep, 2.25f, {0.0f, 1.0f});
        }
        fbox(86.25f, 37.0f, 93.0f, 41.0f, keep - 0.25f, keep, m.planks);
        unpin();
        mark(FortPart::Stairs);
    }

    void FortPlanner::Walkway() {
        // The Horn walkway (castle-siege.md "Weak spots on walls", fortress.md "Collapse-to-ramp set pieces"): a timber deck
        // 1.5 m wide from the Horn tower's north door (13 m) down to the barbican's walk at its south-east corner. It touches
        // nothing but its 2 struts: 0.375 m clear of the tower, a voxel over the walk with a plank step beyond its end.
        {
            walkDoor(horn, {21.0f, 39.5f}, {0.0f, -1.0f}, 13.0f);
            // A joint (castle-siege.md "The castle on its hill" 4): from the Horn's lift to the wall's, in frame heights.
            const float landing = 13.0f + liftAt(21.0f, 39.5f),
                        walk = kWalk + plan.terraces[kFortWardBarbican] - kFortWardDesign[kFortWardBarbican], deckTop = walk + 0.25f + vs;
            pinLiftOf(0.0f);
            // A level piece straight out of the door (its end parallel to the tower's face), then the slope to the walk.
            const glm::vec2 door(21.0f, 36.0f - 0.375f), from(21.0f, 34.0f), edge(16.0f, 21.75f), to(16.0f, 19.5f);
            const float span = Length(edge - from), slope = (deckTop - landing) / span;
            const glm::vec2 dir = (edge - from) / span, side(-dir.y, dir.x);
            fbox(14.875f, 20.0f, 17.125f, 21.5f, walk, walk + 2.25f, 0);   // the doorway through the south wall's parapet, clear of the deck
            beam({16.0f, 19.25f}, {16.0f, 18.75f}, 0.75f, walk, walk + vs, m.planks, 0.0f);
            beam(door, from - glm::vec2(0.0f, 0.375f), 0.75f, landing - 0.25f, landing, m.planks, 0.0f);
            plan.records.back().trim |= FortTrim_Free;
            beam(from, edge, 0.75f, landing - 0.25f, landing, m.planks, deckTop - landing);
            plan.records.back().trim |= FortTrim_Free;
            beam(edge, to, 0.75f, deckTop - 0.25f, deckTop, m.planks, 0.0f);
            plan.records.back().trim |= FortTrim_Free;
            const glm::vec2 beamEnd = edge - dir * 0.5f;
            const float beamRise = slope * Length(beamEnd - from);
            for (const float s : {-0.625f, 0.625f}) beam(from + side * s, beamEnd + side * s, 0.125f, landing - 0.5f, landing - 0.25f, m.wood, beamRise);
            // The struts at the span's middle: the island search floods 12 m round a cut, so the whole deck lies in reach.
            const float along = span * 0.5f;
            const glm::vec2 strut = from + dir * along;
            const float foot = std::min(ground(P(strut.x + side.x * 0.625f, strut.y + side.y * 0.625f)), ground(P(strut.x - side.x * 0.625f, strut.y - side.y * 0.625f))) - H0;
            const float under = landing + slope * along - 0.25f;
            for (const float s : {-0.625f, 0.625f})
                beam(strut + side * s - dir * 0.1875f, strut + side * s + dir * 0.1875f, 0.1875f, foot - 0.5f, under, m.wood, 0.0f);
            plan.walkway = true;
            plan.walkwayStrut = P(strut.x, strut.y);
            plan.walkwayGround = Y(foot);
            plan.walkwayDeck = Y(under + 0.25f);
            plan.walkTargets.push_back(P3((from.x + edge.x) * 0.5f, (landing + deckTop) * 0.5f, (from.y + edge.y) * 0.5f));
            unpin();
        }
        mark(FortPart::Walkway);
    }

    void FortPlanner::Hall() {
        // Letters carved 1 voxel deep into the inner face of an east wall at plan x `face` (castle-interiors.md "Data"), a
        // line of glyphs centred on z `cz` with its top at `top`, reading south. The start and the top lie on voxel edges.
        const auto carve = [&](const char* text, float face, float cz, float top, uint8_t id) {
            const int columns = int(std::string_view(text).size()) * kFortGlyphAdvance - 1;
            const float z0 = cz - float(columns / 2) * vs;
            FortRecord r;
            r.shape = FortShape::Carve;
            r.id = id;
            r.a = glm::round(P(face, z0) / vs) * vs;
            r.b = Dir(0.0f, 1.0f);
            r.hi = std::round(Yat(top, face, cz) / vs) * vs;
            r.text = uint8_t(plan.texts.size());
            plan.texts.emplace_back(text);
            const glm::vec2 lo = glm::min(P(face, z0 - vs), P(face + vs, z0 + float(columns + 1) * vs));
            const glm::vec2 hi = glm::max(P(face, z0 - vs), P(face + vs, z0 + float(columns + 1) * vs));
            r.min = glm::ivec3(C(lo.x), C(r.hi) - kFortGlyphHeight - 1, C(lo.y));
            r.max = glm::ivec3(C(hi.x), C(r.hi) + 1, C(hi.y));
            plan.records.push_back(r);
        };
        // 10. The core's buildings: the hall (D1, 12 x 8 m, 2 storeys) and the chapel, ashlar shells under slate gables.
        const auto gable = [&](float cx, float cz, bool alongX, float half, float length, float eave) {
            // The slopes fall 1 m per metre, so the ridge stands `half` over the eaves.
            const float reach = std::max(half, length + 0.25f) * 2.0f + 0.5f + vs;
            const glm::vec2 ridge = glm::abs(alongX ? Dir(1.0f, 0.0f) : Dir(0.0f, 1.0f));
            plan.records.push_back(FortGableRecord(P(cx, cz), ridge, half, length, Yat(eave, cx, cz), 1.0f, m.slate, reach, vs));
        };
        const auto hallShell = [&](float x0, float z0, float x1, float z1, float floor, float wallTop) {
            fbox(x0, z0, x1, z1, floor - 1.0f, wallTop, m.ashlar);
            fbox(x0 + 0.75f, z0 + 0.75f, x1 - 0.75f, z1 - 0.75f, floor - 0.25f, floor, m.planks);
            fbox(x0 + 0.75f, z0 + 0.75f, x1 - 0.75f, z1 - 0.75f, floor, wallTop, 0);
        };
        hallShell(58.0f, 36.0f, 70.0f, 44.0f, 4.0f, 12.0f);
        // The upper floor (castle-interiors.md "The king's hall"): the servants' loft over the west end and the north
        // gallery; the rest of the hall is open to the roof.
        fbox(58.75f, 36.75f, 62.25f, 43.25f, 7.75f, 8.0f, m.planks);   // the loft
        fbox(62.25f, 36.75f, 69.25f, 38.25f, 7.75f, 8.0f, m.planks);   // the gallery
        fbox(58.75f, 36.75f, 60.0f, 41.0f, 7.75f, 8.0f, 0);             // the loft's stair well
        for (int k = 0; k < 15; ++k) {
            const float z0 = 41.0f - 0.25f * float(k + 1), top = 4.0f + 0.25f * float(k + 1);
            fbox(58.75f, z0, 60.0f, z0 + 0.25f, 4.0f, std::min(top, 7.75f), m.planks);
        }
        fbox(63.25f, 35.5f, 64.75f, 37.0f, 4.0f, 6.25f, 0);   // the door to the core, north
        for (const float x : {60.5f, 67.5f})
            for (const float y : {5.25f, 9.0f}) fbox(x - 0.375f, 35.5f, x + 0.375f, 37.0f, y, y + 1.5f, 0);   // windows
        gable(64.0f, 40.0f, true, 4.75f, 6.25f, 11.25f);
        mark(FortPart::Rooms);
        // The hall's fit-out (castle-interiors.md "The king's hall"): the gallery's rail, the dais and the throne under
        // its canopy, the law on the east gable, the fireplace and its stack, the banners and the benches. The aisle
        // z 39.5-40.75 from the north door to the dais and 1.5 m round D1 stay clear.
        {
            for (int k = 0; k < 5; ++k) {   // the rail: oak posts 1.75 m apart and 2 rails, 1 m high
                const float x = 62.25f + 1.75f * float(k);
                fbox(std::min(x, 69.125f), 38.125f, std::min(x, 69.125f) + 0.125f, 38.25f, 8.0f, 8.875f, m.wood);
            }
            fbox(62.25f, 38.125f, 69.25f, 38.25f, 8.875f, 9.0f, m.wood);
            fbox(62.25f, 38.125f, 69.25f, 38.25f, 8.375f, 8.5f, m.wood);
            fbox(66.75f, 37.75f, 69.25f, 42.25f, 4.0f, 4.25f, m.ashlar);   // the dais: 2 steps of 0.25 m
            fbox(67.25f, 37.75f, 69.25f, 42.25f, 4.25f, 4.5f, m.ashlar);
            fbox(68.125f, 39.625f, 68.875f, 40.375f, 4.5f, 5.0f, m.wood);   // the throne's seat, facing west
            fbox(68.875f, 39.625f, 69.125f, 40.375f, 4.5f, 6.25f, m.wood);   // its back
            fbox(68.75f, 39.875f, 68.875f, 40.25f, 6.0f, 6.125f, m.gold);   // the crest: a gold anvil of 3 x 3 voxels
            fbox(68.75f, 40.0f, 68.875f, 40.125f, 5.875f, 6.0f, m.gold);
            fbox(68.75f, 39.875f, 68.875f, 40.25f, 5.75f, 5.875f, m.gold);
            for (const float z : {39.25f, 40.625f}) fbox(67.75f, z, 67.875f, z + 0.125f, 4.5f, 7.125f, m.wood);   // the canopy's posts
            fbox(67.75f, 39.25f, 69.25f, 40.75f, 7.125f, 7.25f, m.clothCrimson);
            // The fireplace on the south wall: jambs and a hood of ashlar, a soot back cut 0.25 m into the wall, a stone
            // hearth flush with the floor, embers; its stack leaves the roof at 17.25.
            for (const float x : {63.5f, 66.25f}) fbox(x, 42.5f, x + 0.25f, 43.25f, 4.0f, 5.5f, m.ashlar);
            fbox(63.5f, 42.5f, 66.5f, 43.25f, 5.5f, 7.0f, m.ashlar);
            fbox(63.75f, 43.25f, 66.25f, 43.5f, 4.0f, 6.0f, m.soot);
            fbox(63.75f, 42.5f, 66.25f, 43.25f, 3.875f, 4.0f, m.ashlarDark);
            fbox(64.625f, 42.75f, 65.375f, 43.25f, 4.0f, 4.125f, m.torch);
            fbox(64.5f, 43.25f, 65.5f, 44.25f, 12.0f, 17.25f, m.brick);
            // 3 banners hanging from the rail, each with a gold anvil.
            for (const float x : {63.5f, 65.5f, 67.5f}) {
                fbox(x - 0.375f, 38.25f, x + 0.375f, 38.375f, 6.5f, 8.875f, m.clothCrimson);
                fbox(x - 0.125f, 38.375f, x + 0.25f, 38.5f, 7.875f, 8.0f, m.gold);
                fbox(x, 38.375f, x + 0.125f, 38.5f, 7.75f, 7.875f, m.gold);
                fbox(x - 0.125f, 38.375f, x + 0.25f, 38.5f, 7.625f, 7.75f, m.gold);
            }
            // 2 oak benches on 2 legs each; the north one in 2 halves, so the way from the north door stays open.
            const auto bench = [&](float x0, float x1, float z0) {
                fbox(x0, z0, x1, z0 + 0.375f, 4.375f, 4.5f, m.wood);
                for (const float x : {x0, x1 - 0.125f}) fbox(x, z0 + 0.125f, x + 0.125f, z0 + 0.25f, 4.0f, 4.375f, m.wood);
            };
            bench(62.0f, 63.125f, 37.5f);
            bench(64.875f, 66.0f, 37.5f);
            bench(62.0f, 66.0f, 42.125f);
            // The law of the ridge over the throne (beat 1): 4 lines carved into the east gable's inner face, centred
            // on z 40, reading south (left to right for a player facing the throne).
            int line = 0;
            for (const char* text : {"WHO HOLDS", "THE HALL", "HOLDS", "THE RIDGE"}) {
                const float top = 11.875f - 0.75f * float(line++);   // the last line clears the gallery rail (9.0)
                carve(text, 69.25f, 40.0f, top, m.ashlarDark);
            }
            plan.walkTargets.push_back(P3(68.0f, 4.5f, 40.0f));    // the dais
            plan.walkTargets.push_back(P3(65.5f, 8.0f, 37.5f));    // the gallery
            plan.walkTargets.push_back(P3(60.5f, 8.0f, 39.0f));    // the loft
        }
        mark(FortPart::Interiors);
        hallShell(74.0f, 38.0f, 80.0f, 43.0f, 4.0f, 9.0f);
        fbox(73.5f, 39.75f, 75.0f, 41.25f, 4.0f, 6.5f, 0);   // the chapel's door, west
        fbox(79.0f, 40.125f, 80.5f, 40.875f, 5.5f, 7.75f, 0);   // its east window
        gable(77.0f, 40.5f, true, 3.25f, 3.25f, 8.25f);
        // The bell (castle-siege.md "Other interactions") on a frame of 2 posts between the hall and the chapel.
        for (const float z : {33.0f, 35.0f}) fbox(71.75f, z - 0.125f, 72.25f, z + 0.125f, 4.0f, 7.5f, m.wood);
        fbox(71.75f, 32.875f, 72.25f, 35.125f, 7.5f, 7.75f, m.wood);
        fbox(71.625f, 33.625f, 72.375f, 34.375f, 6.5f, 7.5f, m.iron);
        plan.bellRope = P3(72.0f, 4.0f, 34.0f);   // its rope (a mechanism of the template) hangs under it
        mark(FortPart::Rooms);
    }

    void FortPlanner::LeanTos() {
        // 11. The outer ward's lean-tos against the curtain's inner face, between the towers' skirts.
        {
            struct Span {
                float x0, x1;
                FortBuilding kind;
            };
            for (const Span s : {Span{43.0f, 49.25f, FortBuilding::Forge}, Span{58.75f, 64.75f, FortBuilding::Stables},
                                 Span{82.75f, 95.25f, FortBuilding::Armory}}) {
                FortRecord r;
                r.shape = FortShape::LeanTo;
                r.building = s.kind;
                r.a = P(s.x0, 1.25f);
                r.b = P(s.x1, 1.25f);
                r.out = Dir(0.0f, 1.0f);
                r.half = 4.5f;
                r.lo = Yat(0.0f, 0.5f * (s.x0 + s.x1), 3.5f);
                r.hi = Yat(kWalk - 1.75f, 0.5f * (s.x0 + s.x1), 3.5f);
                r.height = s.kind == FortBuilding::Barracks ? 2.0f : 1.0f;
                r.id = s.kind == FortBuilding::Stables ? m.thatch : s.kind == FortBuilding::Forge ? m.roofTile : m.planks;
                const glm::vec2 lo = glm::min(P(s.x0, 0.75f), P(s.x1, 6.25f)), hi = glm::max(P(s.x0, 0.75f), P(s.x1, 6.25f));
                SetFortBounds(r, vs, lo - 0.5f, hi + 0.5f, r.lo - 1.5f, r.hi + 2.0f);
                plan.records.push_back(r);
            }
        }
        mark(FortPart::LeanTos);
    }
}
