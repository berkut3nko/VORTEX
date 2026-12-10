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

// Hollowkeep's plan: the living rooms and the mage tower (castle-interiors.md), the lights and props, the spawns, the
// siege checks' data and the rooms (sections 12-14). FortPlanner::Plan (Fort.cpp) runs the steps in order.

namespace vortex::voxel::fortplan {

    void FortPlanner::LivingRooms() {
        // The living rooms (castle-interiors.md "The living rooms"): the keep's floors (the sanctum at 12, the guard hall at
        // 17.25, the king's and the queen's chambers at 23.25, the solar at 29.25; its spiral at (105.5, 43.5)), the
        // chapel and the servants' loft over the hall. The sanctum keeps its floor clear south of z 36.25, the guard hall
        // 1.5 m round D2, and no piece stands in the keep's stair shaft.
        {
            // The sanctum: 3 open strongboxes along the north wall, their lids raised against it.
            for (const float x : {98.5f, 100.625f, 102.75f}) {
                fbox(x, 35.25f, x + 0.75f, 36.0f, 12.0f, 12.75f, m.oakIron);
                fbox(x + 0.125f, 35.375f, x + 0.625f, 35.875f, 12.125f, 12.75f, 0);
                fbox(x, 35.0f, x + 0.75f, 35.25f, 12.75f, 13.5f, m.oakIron);
            }
            // The guard hall: a spear rack on the west wall (2 rails, 4 spears), a table with 2 benches.
            for (const float y : {17.75f, 18.75f}) fbox(97.0f, 36.0f, 97.125f, 39.25f, y, y + 0.125f, m.wood);
            for (const float z : {36.5f, 37.25f, 38.0f, 38.75f}) {
                fbox(97.125f, z, 97.25f, z + 0.125f, 17.25f, 19.5f, m.wood);
                fbox(97.125f, z, 97.25f, z + 0.125f, 19.5f, 19.75f, m.iron);
            }
            fbox(102.25f, 37.625f, 103.75f, 38.375f, 18.0f, 18.125f, m.planks);
            for (const float x : {102.25f, 103.625f})
                for (const float z : {37.625f, 38.25f}) fbox(x, z, x + 0.125f, z + 0.125f, 17.25f, 18.0f, m.wood);
            for (const float z : {36.875f, 38.75f}) {
                fbox(102.25f, z, 103.75f, z + 0.375f, 17.625f, 17.75f, m.wood);
                for (const float x : {102.25f, 103.625f}) fbox(x, z + 0.125f, x + 0.125f, z + 0.25f, 17.25f, 17.625f, m.wood);
            }
            // Floor 23: a plank partition at x 102 with a door 1 m wide and 2.25 m high.
            fbox(102.0f, 34.0f, 102.25f, 46.0f, 23.25f, 29.0f, m.planks);
            fbox(102.0f, 38.5f, 102.25f, 39.5f, 23.25f, 25.5f, 0);
            {
                FortOpening door;
                door.at = P(102.125f, 39.0f);
                door.across = Dir(0.0f, 1.0f);
                door.half = 0.5f;
                door.depth = 0.125f;
                door.sill = Yat(23.25f, 102.125f, 39.0f);
                door.head = Yat(25.5f, 102.125f, 39.0f);
                door.record = int(plan.records.size()) - 1;
                plan.openings.push_back(door);
            }
            // A 4-post bed against the north wall: a frame, a straw mattress, 4 posts, a canopy and curtains of cloth.
            const auto bed = [&](float x0, float x1, float z0, float z1, float floor, uint8_t cloth) {
                fbox(x0, z0, x1, z1, floor, floor + 0.375f, m.wood);
                fbox(x0 + 0.125f, z0 + 0.125f, x1 - 0.125f, z1 - 0.125f, floor + 0.375f, floor + 0.5f, m.thatch);
                for (const float x : {x0, x1 - 0.125f})
                    for (const float z : {z0, z1 - 0.125f}) fbox(x, z, x + 0.125f, z + 0.125f, floor, floor + 2.0f, m.wood);
                fbox(x0, z0, x1, z1, floor + 2.0f, floor + 2.125f, cloth);
                fbox(x0 + 0.125f, z1 - 0.125f, x1 - 0.125f, z1, floor + 1.25f, floor + 2.0f, cloth);
            };
            // A chest: an oak box 0.5 m high with an iron band.
            const auto chest = [&](float x0, float z0, float x1, float z1, float floor) {
                fbox(x0, z0, x1, z1, floor, floor + 0.5f, m.wood);
                fbox(x0, z0, x1, z1, floor + 0.375f, floor + 0.5f, m.oakIron);
            };
            // The king's bedchamber: the bed with crimson curtains, 2 chests at its foot, the desk with the letter and a stool,
            // the wardrobe, the empty crown stand (beat 7).
            bed(96.5f, 98.75f, 34.0f, 36.25f, 23.25f, m.clothCrimson);
            chest(96.75f, 36.5f, 97.5f, 37.0f, 23.25f);
            chest(97.875f, 36.5f, 98.625f, 37.0f, 23.25f);
            fbox(99.875f, 34.0f, 101.125f, 34.75f, 23.875f, 24.0f, m.planks);
            for (const float x : {99.875f, 101.0f}) fbox(x, 34.0f, x + 0.125f, 34.75f, 23.25f, 23.875f, m.wood);
            fbox(100.3125f, 35.0625f, 100.6875f, 35.4375f, 23.25f, 23.75f, m.wood);
            fbox(96.0f, 40.0f, 96.75f, 41.75f, 23.25f, 25.25f, m.wood);
            fbox(96.75f, 40.875f, 96.875f, 41.0f, 24.25f, 24.375f, m.iron);
            fbox(100.375f, 44.375f, 100.625f, 44.625f, 23.25f, 24.25f, m.wood);
            fbox(100.25f, 44.25f, 100.75f, 44.75f, 24.25f, 24.375f, m.clothCrimson);
            // The queen's chamber: the bed with indigo curtains, a cradle, a chest.
            bed(105.5f, 107.75f, 34.0f, 36.25f, 23.25f, m.clothIndigo);
            fbox(103.625f, 35.25f, 104.375f, 35.75f, 23.25f, 23.625f, m.wood);
            fbox(103.75f, 35.375f, 104.25f, 35.625f, 23.375f, 23.625f, m.thatch);
            chest(106.0f, 36.5f, 107.25f, 37.0f, 23.25f);
            // The solar: a long table along z with 6 chairs, a loom by the west window, the tapestry on the north wall.
            fbox(102.75f, 37.5f, 103.75f, 42.0f, 30.0f, 30.125f, m.planks);
            for (const float x : {102.75f, 103.625f})
                for (const float z : {37.5f, 41.875f}) fbox(x, z, x + 0.125f, z + 0.125f, 29.25f, 30.0f, m.wood);
            for (const float z : {38.0f, 39.5f, 41.0f})
                for (const float x : {102.125f, 104.0f}) {
                    fbox(x, z, x + 0.375f, z + 0.375f, 29.25f, 29.75f, m.wood);
                    const float back = x < 103.0f ? x : x + 0.25f;   // the back away from the table
                    fbox(back, z, back + 0.125f, z + 0.375f, 29.75f, 30.5f, m.wood);
                }
            for (const float z : {36.75f, 38.25f}) fbox(97.0f, z, 97.125f, z + 0.125f, 29.25f, 31.0f, m.wood);
            for (const float y : {29.75f, 30.875f}) fbox(97.0f, 36.75f, 97.125f, 38.375f, y, y + 0.125f, m.wood);
            fbox(97.0f, 36.875f, 97.125f, 38.25f, 29.875f, 30.875f, m.clothOchre);
            fbox(97.5f, 37.0f, 97.875f, 38.125f, 29.25f, 29.625f, m.wood);
            fbox(100.5f, 34.0f, 103.5f, 34.125f, 30.0f, 32.0f, m.clothIndigo);
            fbox(100.375f, 34.0f, 103.625f, 34.125f, 32.0f, 32.125f, m.wood);
            // The chapel: an ashlar altar under the east window with a crimson cloth and 2 candles, the window glazed,
            // 2 benches by the aisle, and the queen's slab in the floor with "ELSA" carved flush (beat 9).
            fbox(78.5f, 39.75f, 79.25f, 41.25f, 4.0f, 5.0f, m.ashlar);
            fbox(78.5f, 40.0f, 79.25f, 41.0f, 5.0f, 5.125f, m.clothCrimson);
            fbox(78.375f, 40.0f, 78.5f, 41.0f, 4.5f, 5.125f, m.clothCrimson);
            for (const float z : {39.875f, 41.0f}) fbox(78.875f, z, 79.0f, z + 0.125f, 5.0f, 5.125f, m.torch);
            fbox(79.5f, 40.125f, 79.625f, 40.875f, 5.5f, 7.75f, m.glass);
            for (const float z : {38.75f, 41.875f}) {
                fbox(75.5f, z, 77.0f, z + 0.375f, 4.375f, 4.5f, m.wood);
                for (const float x : {75.5f, 76.875f}) fbox(x, z + 0.125f, x + 0.125f, z + 0.25f, 4.0f, 4.375f, m.wood);
            }
            fbox(75.875f, 40.125f, 78.0f, 41.0f, 3.75f, 4.0f, m.ashlar);
            {
                FortRecord r;
                r.shape = FortShape::Carve;
                r.id = m.ashlarDark;
                r.a = glm::round(P(76.0f, 40.25f) / vs) * vs;
                r.b = Dir(1.0f, 0.0f);
                r.out = Dir(0.0f, 1.0f);
                r.hi = std::round(Yat(4.0f, 76.0f, 40.25f) / vs) * vs;
                r.text = uint8_t(plan.texts.size());
                plan.texts.emplace_back("ELSA");
                const glm::vec2 a = P(75.875f, 40.125f), b = P(78.0f, 41.0f);
                const glm::vec2 lo = glm::min(a, b), hi = glm::max(a, b);
                r.min = glm::ivec3(C(lo.x), C(r.hi) - 2, C(lo.y));
                r.max = glm::ivec3(C(hi.x), C(r.hi) + 1, C(hi.y));
                plan.records.push_back(r);
            }
            // The servants' quarters in the hall's loft: 4 straw pallets along its south wall, 2 chests, a peg rail. The
            // way from the loft's stair to the gallery (x 60-62.25, z 36.75-40.5) stays clear.
            for (int k = 0; k < 4; ++k) fbox(58.75f + 0.875f * float(k), 41.625f, 59.375f + 0.875f * float(k), 43.25f, 8.0f, 8.25f, m.thatch);
            chest(60.25f, 40.75f, 61.0f, 41.25f, 8.0f);   // at the pallets' feet, clear of the way from the stair to the gallery
            chest(61.25f, 40.75f, 62.0f, 41.25f, 8.0f);
            fbox(58.75f, 41.25f, 58.875f, 43.25f, 9.5f, 9.625f, m.wood);
            for (const float z : {41.5f, 42.125f, 42.75f}) fbox(58.875f, z, 59.0f, z + 0.125f, 9.5f, 9.625f, m.wood);
            plan.walkTargets.push_back(P3(99.0f, 23.25f, 40.0f));    // the bedchamber
            plan.walkTargets.push_back(P3(104.0f, 23.25f, 38.0f));   // the queen's chamber
            plan.walkTargets.push_back(P3(101.0f, 29.25f, 40.0f));   // the solar
            plan.walkTargets.push_back(P3(77.0f, 4.0f, 40.5f));      // the chapel
        }
        mark(FortPart::Interiors);
    }

    void FortPlanner::MageTower() {
        // The mage tower (castle-interiors.md "The mage tower"): an octagon on the core's floor west of the well, its stair
        // on its west side, 4 floors (the alchemy floor, the library, the study, the observatory's deck) under an open
        // cupola. Its ground door faces south into the core; its north door opens at the walks' level onto a plank bridge
        // to the core's north walk. The shored bay's lane, the lane by the stone stair and the well stay clear.
        {
            constexpr float kTowerX = 41.0f, kTowerZ = 37.0f, kTowerHalf = 4.5f, kDeck = 17.2f;
            const size_t tower = block(FortBlock::MageTower, {kTowerX, kTowerZ}, north, kTowerHalf, 4.0f, kDeck);
            walkDoor(tower, {kTowerX, kTowerZ}, north, kCoreWalk);
            // The bridge from the north walk's inner edge (the core's north wall: 2 m thick on z 29) to the north door: planks
            // on 2 stringers, an oak rail on 2 posts each side.
            fbox(40.25f, 30.0f, 41.75f, 32.5f, 12.55f, kCoreWalk, m.planks);
            for (const float x : {40.25f, 41.5f}) fbox(x, 30.0f, x + 0.25f, 32.5f, 12.3f, 12.55f, m.wood);
            for (const float x : {40.25f, 41.625f}) {
                for (const float z : {30.0f, 32.375f}) fbox(x, z, x + 0.125f, z + 0.125f, kCoreWalk, kCoreWalk + 1.0f, m.wood);
                fbox(x, 30.0f, x + 0.125f, 32.5f, kCoreWalk + 0.875f, kCoreWalk + 1.0f, m.wood);
            }
            plan.walkTargets.push_back(P3(41.0f, kCoreWalk, 31.5f));   // the bridge
            // Alchemy (4.0): the athanor, a brick cone with its fire mouth to the west and embers in it, its flue up the shell
            // through every floor to over the deck; a stone bench on the east wall with alembics and jars; a brick scar.
            fbox(42.75f, 34.25f, 44.25f, 35.75f, 4.0f, 4.75f, m.brick);
            fbox(42.875f, 34.375f, 44.125f, 35.625f, 4.75f, 5.5f, m.brick);
            fbox(43.0f, 34.5f, 44.0f, 35.5f, 5.5f, 6.0f, m.brick);
            fbox(43.0f, 34.5f, 44.0f, 35.5f, 4.0f, 4.625f, 0);       // its chamber
            fbox(42.75f, 34.75f, 43.0f, 35.25f, 4.0f, 4.5f, 0);      // its mouth
            fbox(43.25f, 34.75f, 43.75f, 35.25f, 4.0f, 4.125f, m.torch);
            fbox(43.25f, 34.75f, 43.75f, 35.25f, 6.0f, 18.5f, m.brick);
            fbox(43.25f, 34.75f, 43.75f, 35.25f, 18.25f, 18.5f, m.soot);
            fbox(43.375f, 34.875f, 43.625f, 35.125f, 4.625f, 18.5f, 0);   // the flue's draught
            fbox(43.75f, 36.0f, 44.25f, 38.25f, 4.0f, 4.875f, m.ashlar);   // the bench
            for (const float z : {36.125f, 37.875f}) fbox(43.875f, z, 44.125f, z + 0.25f, 4.875f, 5.25f, m.glass);   // alembics
            fbox(43.875f, 37.0f, 44.125f, 37.25f, 4.875f, 5.375f, m.glass);
            for (const float z : {36.625f, 37.5f}) fbox(43.875f, z, 44.0f, z + 0.125f, 4.875f, 5.125f, m.stoneDark);   // jars
            fbox(41.25f, 35.25f, 42.25f, 36.0f, 3.875f, 4.0f, m.brick);   // the scar in the floor
            plan.walkTargets.push_back(P3(43.5f, 4.0f, 37.0f));   // alchemy
            // The library (8.4): shelves on 5 walls (north, east, south-east, south, south-west; the stair and the flue have
            // the others) with book spines in 3 cloths and wood, a lectern, a table with a lamp.
            const float library = 4.0f + kMageTowerStorey, study = library + kMageTowerStorey;
            const auto shelf = [&](glm::vec2 a, glm::vec2 b, glm::vec2 in) {
                const float len = Length(b - a);
                const glm::vec2 d = (b - a) / len, s = a + d * 0.1875f + in * 0.1875f;
                const float run = len - 0.375f, slot = run / 4.0f;
                for (const float y : {0.0f, 0.75f, 1.5f, 2.125f}) beam(s, s + d * run, 0.1875f, library + y, library + y + 0.125f, m.wood, 0.0f);
                const uint8_t spines[4] = {m.clothCrimson, m.clothOchre, m.clothIndigo, m.wood};
                for (int k = 0; k < 3; ++k)
                    for (int j = 0; j < 4; ++j) {
                        if ((j + k) % 4 == 3) continue;   // an empty slot
                        const float base = library + 0.75f * float(k) + 0.125f, h = 0.375f + 0.125f * float((j * 3 + k) % 2);
                        beam(s + d * (slot * float(j)), s + d * (slot * float(j + 1)), 0.125f, base, base + h, spines[(j + 2 * k) % 4], 0.0f);
                    }
            };
            const float face = 3.25f * 0.41421356f;   // half an inner face
            shelf({kTowerX - face, 33.75f}, {kTowerX + face, 33.75f}, {0.0f, 1.0f});
            shelf({44.25f, kTowerZ - face}, {44.25f, kTowerZ + face}, {-1.0f, 0.0f});
            shelf({44.25f, kTowerZ + face}, {kTowerX + face, 40.25f}, {-0.70710678f, -0.70710678f});
            shelf({kTowerX + face, 40.25f}, {kTowerX - face, 40.25f}, {0.0f, -1.0f});
            shelf({kTowerX - face, 40.25f}, {37.75f, kTowerZ + face}, {0.70710678f, -0.70710678f});
            fbox(40.875f, 34.875f, 41.125f, 35.125f, library, library + 0.975f, m.wood);   // the lectern and its open book
            fbox(40.75f, 34.75f, 41.25f, 35.25f, library + 0.975f, library + 1.1f, m.wood);
            fbox(40.875f, 34.875f, 41.125f, 35.125f, library + 1.1f, library + 1.225f, m.clothCrimson);
            fbox(40.625f, 38.875f, 41.625f, 39.5f, library + 0.75f, library + 0.875f, m.wood);   // the table
            for (const float x : {40.625f, 41.5f})
                for (const float z : {38.875f, 39.375f}) fbox(x, z, x + 0.125f, z + 0.125f, library, library + 0.75f, m.wood);
            fbox(41.0f, 39.125f, 41.125f, 39.25f, library + 0.875f, library + 1.0f, m.torch);   // the lamp
            plan.walkTargets.push_back(P3(43.5f, library, 37.0f));   // the library
            // The study (12.8): Ysolde's desk with her journal and a stool; the half-knit ring standing on an oak cradle, a
            // vertical ring of radius 1 m and 1 voxel, its west half plain iron, its east half crystal with gaps (never a
            // conjured id: nothing expires it); 2 crystal focus stones on oak stands.
            fbox(42.5f, 38.375f, 43.5f, 38.875f, study + 0.625f, study + 0.75f, m.wood);
            for (const float x : {42.5f, 43.375f})
                for (const float z : {38.375f, 38.75f}) fbox(x, z, x + 0.125f, z + 0.125f, study, study + 0.625f, m.wood);
            fbox(43.0f, 38.5f, 43.25f, 38.75f, study + 0.75f, study + 0.875f, m.clothCrimson);   // the journal
            fbox(42.625f, 38.5f, 42.75f, 38.625f, study + 0.75f, study + 0.875f, m.iron);          // an inkwell
            fbox(42.8125f, 37.75f, 43.1875f, 38.125f, study, study + 0.5f, m.wood);              // the stool
            {
                // Each row spans every x the ring has inside its band, on the voxel grid: rows overlap their neighbours, so
                // the ring is one piece, and the 2 halves mirror each other voxel for voxel. The gaps are in its south layer.
                constexpr float kRingX = 42.5f, kRingZ = 35.625f, kRingY = 14.0f, kOut = 1.0625f, kIn = 0.9375f;
                fbox(kRingX - 0.25f, kRingZ - 0.125f, kRingX + 0.25f, kRingZ + 0.125f, study, kRingY - kOut, m.wood);
                for (int k = 0; k < 17; ++k) {
                    const float y0 = kRingY - kOut + vs * float(k), d0 = y0 - kRingY, d1 = d0 + vs;
                    const float nearDy = d0 * d1 <= 0.0f ? 0.0f : std::min(std::abs(d0), std::abs(d1)), farDy = std::max(std::abs(d0), std::abs(d1));
                    const float outer = std::ceil(std::sqrt(std::max(0.0f, kOut * kOut - nearDy * nearDy)) / vs) * vs;
                    const float inner = std::floor(std::sqrt(std::max(0.0f, kIn * kIn - farDy * farDy)) / vs) * vs;
                    fbox(kRingX - outer, kRingZ - vs, kRingX - inner, kRingZ + vs, y0, y0 + vs, m.iron);
                    fbox(kRingX + inner, kRingZ - vs, kRingX + outer, kRingZ + vs, y0, y0 + vs, m.crystal);
                    if (k % 4 == 1) fbox(kRingX + inner, kRingZ, kRingX + outer, kRingZ + vs, y0, y0 + vs, 0);
                }
            }
            for (const glm::vec2 c : {glm::vec2(40.75f, 39.5f), glm::vec2(44.0f, 36.25f)}) {
                fbox(c.x - 0.0625f, c.y - 0.0625f, c.x + 0.0625f, c.y + 0.0625f, study, study + 1.0f, m.wood);
                fbox(c.x - 0.125f, c.y - 0.125f, c.x + 0.125f, c.y + 0.125f, study + 1.0f, study + 1.25f, m.crystal);
            }
            fbox(40.6875f, 39.4375f, 40.8125f, 39.5625f, study + 1.25f, study + 1.375f, m.torch);   // the west stone's glow
            plan.walkTargets.push_back(P3(43.5f, study, 37.0f));   // the study
            // The observatory (17.2): 8 oak posts on the parapet's corners carry a slate cone to about 21.75; an armillary
            // sphere of 2 standing iron rings (octagons of 0.75 m) on a stone post; a gold telescope 1.5 m long on an oak tripod,
            // pointing north-east and up.
            for (int k = 0; k < 8; ++k) {
                const float c = k < 4 ? 4.25f : 1.76f, s = k < 4 ? 1.76f : 4.25f;
                const float u = (k & 1) != 0 ? -c : c, v = (k & 2) != 0 ? -s : s;   // u north, v east
                fbox(kTowerX + v - 0.125f, kTowerZ - u - 0.125f, kTowerX + v + 0.125f, kTowerZ - u + 0.125f, kDeck + 1.0f, kDeck + 2.55f, m.wood);
            }
            {
                const FortRecord& t = plan.records[tower];
                const float reach = 4.75f * (std::abs(t.b.x) + std::abs(t.b.y)) + 0.5f + vs;
                const FortRecord r = FortConeRecord(t.a, t.b, FortBlock::MageTower, 4.75f, Yat(kDeck + 2.55f, kTowerX, kTowerZ), 0.42f, m.slate, reach, vs);
                plan.records.push_back(r);
            }
            // An octagonal ring of apothem `a` round c, 1 voxel thick: plane 0 stands across z, 1 across x, 2 lies level.
            const auto ring = [&](glm::vec3 c, float a, int plane, uint8_t id) {
                const float k = a * 0.41421356f, t = 0.5f * vs;
                const glm::vec2 corner[8] = {{k, a}, {a, k}, {a, -k}, {k, -a}, {-k, -a}, {-a, -k}, {-a, k}, {-k, a}};
                const glm::vec2 along = plane == 0 ? glm::vec2(1.0f, 0.0f) : glm::vec2(0.0f, 1.0f), base(c.x, c.z);
                for (int i = 0; i < 8; ++i) {
                    const glm::vec2 p = corner[i], q = corner[(i + 1) % 8];
                    // A diagonal side is about 2 voxels across (level) or 2 voxels high (standing), so its voxels meet face to face.
                    const bool diagonal = p.x != q.x && p.y != q.y;
                    if (plane == 2) {
                        beam(base + p, base + q, diagonal ? 2.25f * t : t, c.y - t, c.y + t, id, 0.0f);
                    } else if (p.x == q.x) {
                        const glm::vec2 m0 = base + along * p.x - (glm::vec2(1.0f) - along) * t - along * t, m1 = base + along * p.x + glm::vec2(t);
                        fbox(m0.x, m0.y, m1.x, m1.y, c.y + std::min(p.y, q.y), c.y + std::max(p.y, q.y), id);
                    } else {
                        const float thick = diagonal ? 2.0f * t : t;
                        beam(base + along * p.x, base + along * q.x, t, c.y + p.y - thick, c.y + p.y + thick, id, q.y - p.y);
                    }
                }
            };
            {
                // The middle on a voxel's centre: each ring's 1-voxel sides then fall on one voxel row whatever their shape.
                const glm::vec3 c(42.3125f, kDeck + 1.3f, 38.8125f);
                // The post reaches 2 voxels into the rings and 0.25 m into the deck, so it holds both rings whatever the
                // frame's height and turn.
                fbox(c.x - 0.25f, c.z - 0.25f, c.x + 0.25f, c.z + 0.25f, kDeck - 0.25f, c.y - 0.75f + 2.0f * vs, m.ashlar);
                // The 2 standing rings on the post (a level ring would rest on them only where the frame's turn lets its
                // voxels meet theirs).
                for (int plane = 0; plane < 2; ++plane) ring(c, 0.75f, plane, m.iron);
            }
            fbox(41.1875f, 35.1875f, 41.3125f, 35.3125f, kDeck, kDeck + 1.25f, m.wood);   // the tripod
            fbox(41.0f, 35.1875f, 41.5f, 35.3125f, kDeck, kDeck + 0.125f, m.wood);
            fbox(41.1875f, 35.0f, 41.3125f, 35.5f, kDeck, kDeck + 0.125f, m.wood);
            // The telescope in 2 parts that meet over the tripod: the draw tube and the main tube, each under 1 m.
            beam({40.875f, 35.625f}, {41.25f, 35.25f}, 0.09375f, kDeck + 0.9f, kDeck + 1.0875f, m.gold, 0.2f);
            beam({41.25f, 35.25f}, {41.9375f, 34.5625f}, 0.125f, kDeck + 1.1f, kDeck + 1.35f, m.gold, 0.367f);
            plan.walkTargets.push_back(P3(43.5f, kDeck, 37.0f));   // the deck
        }
        mark(FortPart::Interiors);
    }

    void FortPlanner::LightsAndProps() {
        // 12. Lights and props (fortress.md "Movable props"; castle-siege.md "Interactions"): torches on iron brackets in
        // the gate passages, braziers in the murder room, the hall's torches; crates, barrels, beams and planks where the
        // design keeps them.
        {
            const glm::vec3 kFlame(1.0f, 0.6f, 0.28f), kEmbers(1.0f, 0.42f, 0.16f);
            const auto cell = [&](glm::vec3 at, uint8_t id) {   // the one voxel holding `at`
                FortRecord r = FortBoxRecord(glm::vec2(at.x, at.z), glm::vec2(at.x, at.z), at.y, at.y, id, vs);
                // The bounds are the voxel that holds `at`, not the box's edge rule (which would give no voxel).
                r.min = glm::ivec3(V(at.x), V(at.y), V(at.z));
                r.max = r.min + 1;
                plan.records.push_back(r);
            };
            // A torch on an iron bracket 2 voxels out of a face at plan (x, z), `n` out of it (plan), its flame at height y.
            const auto torch = [&](float x, float z, glm::vec2 n, float y) {
                const glm::vec2 face = P(x, z), nw = Dir(n.x, n.y);
                const glm::vec2 p1 = face + nw * (0.5f * vs), p2 = face + nw * (1.5f * vs);
                cell(glm::vec3(p1.x, Yat(y, x, z) - vs * 0.5f, p1.y), m.iron);
                cell(glm::vec3(p2.x, Yat(y, x, z) - vs * 0.5f, p2.y), m.iron);
                cell(glm::vec3(p2.x, Yat(y, x, z) + vs * 0.5f, p2.y), m.torch);
                const glm::vec2 l = p2 + nw * 0.3f;
                plan.lights.push_back({glm::vec3(l.x, Yat(y, x, z) + 0.35f, l.y), kFlame, 3.0f, 6.0f});
            };
            const auto brazier = [&](float x, float z, float floor, float radius = 7.0f) {
                fbox(x - 0.125f, z - 0.125f, x + 0.125f, z + 0.125f, floor, floor + 0.5f, m.iron);
                fbox(x - 0.25f, z - 0.25f, x + 0.25f, z + 0.25f, floor + 0.5f, floor + 0.75f, m.iron);
                fbox(x - 0.125f, z - 0.125f, x + 0.125f, z + 0.125f, floor + 0.75f, floor + 0.875f, m.torch);
                plan.lights.push_back({P3(x, floor + 1.4f, z), kEmbers, 3.5f, radius});
            };
            torch(-1.0f, 10.0f, {0.0f, 1.0f}, 1.25f);      // G1, both sides, outside its leaves
            torch(-1.0f, 14.0f, {0.0f, -1.0f}, 1.25f);
            torch(23.5f, 3.0f, {0.0f, 1.0f}, 2.0f);       // G2's passage, past its leaves
            torch(23.5f, 7.0f, {0.0f, -1.0f}, 2.0f);
            for (const TunnelTorch& tt : tunnelTorches) {   // the tunnel's 2 turns: a blast or a spell puts them out
                plan.fragileLights.push_back(uint32_t(plan.lights.size()));
                torch(tt.x, tt.z, tt.n, tt.floor + 1.5f);
            }
            brazier(16.0f, 1.0f, 5.0f);                   // the murder room
            brazier(19.5f, 7.5f, 5.0f);
            torch(84.75f, 26.5f, {0.0f, -1.0f}, 6.0f);     // G3's passage at its turn
            torch(85.5f, 29.0f, {1.0f, 0.0f}, 6.0f);
            // The hall: its fireplace's embers (castle-interiors.md "The king's hall"), a torch on the east gable south of the law.
            plan.lights.push_back({P3(65.0f, 4.75f, 43.0f), kEmbers, 3.5f, 6.0f});
            torch(69.25f, 42.75f, {-1.0f, 0.0f}, 10.0f);
            plan.lights.push_back({P3(64.875f, 1.0f, 42.875f), kEmbers, 3.0f, 5.0f});   // the kitchen's hearth
            brazier(98.25f, 41.0f, 7.0f);                  // the jail's guard room
            torch(106.5f, 40.25f, {-1.0f, 0.0f}, 8.5f);    // the jail's corridor
            plan.lights.push_back({P3(83.75f, 1.25f, 2.875f), kEmbers, 3.0f, 5.0f});   // the armory's forge
            // The living rooms (castle-interiors.md "The living rooms"): the sanctum's, the bedchamber's and the solar's
            // braziers and the chapel's candles, each radius 5 m. The guard hall has none (open question 13).
            brazier(106.0f, 36.0f, 12.0f, 5.0f);
            brazier(97.0f, 39.0f, 23.25f, 5.0f);
            brazier(98.0f, 44.0f, 29.25f, 5.0f);
            plan.lights.push_back({P3(78.75f, 5.5f, 40.5f), kFlame, 2.0f, 5.0f});
            // The mage tower: the athanor's embers, the library's lamp, the study's focus stones (blue-violet).
            plan.lights.push_back({P3(42.875f, 4.375f, 35.0f), kEmbers, 3.0f, 5.0f});
            plan.lights.push_back({P3(41.0625f, 9.75f, 39.1875f), glm::vec3(1.0f, 0.72f, 0.42f), 3.0f, 5.0f});
            plan.lights.push_back({P3(40.75f, 14.4f, 39.5f), glm::vec3(0.6f, 0.45f, 1.0f), 2.5f, 5.0f});
            torch(94.0f, 37.0f, {-1.0f, 0.0f}, 15.5f);    // the keep's door
            torch(58.0f, 40.0f, {-1.0f, 0.0f}, 6.5f);     // the core's west side, by the hall
            const auto prop = [&](FortProp kind, float x, float z, float floor, bool planX) {
                if (plan.props.size() >= 48) return;
                const glm::vec2 d = Dir(planX ? 1.0f : 0.0f, planX ? 0.0f : 1.0f);
                plan.props.push_back({kind, P3(x, floor, z), std::abs(d.x) > 0.5f});
            };
            // The barbican: 2 beams and 2 barrels by the spur wall's gap.
            prop(FortProp::Beam, 4.0f, 3.0f, -1.0f, true);
            prop(FortProp::Beam, 4.0f, 4.0f, -1.0f, true);
            prop(FortProp::Barrel, 11.5f, 17.5f, -1.0f, true);
            prop(FortProp::Barrel, 10.5f, 17.5f, -1.0f, true);
            // The outer ward's supply stacks by the lean-tos.
            for (int k = 0; k < 6; ++k) prop(FortProp::Crate, 52.0f + 1.0f * float(k % 3), 9.0f + 1.0f * float(k / 3), 0.0f, true);
            for (int k = 0; k < 5; ++k) prop(FortProp::Barrel, 73.0f + 0.875f * float(k), 7.0f, 0.0f, true);   // behind the cooper's stall
            for (int k = 0; k < 6; ++k) prop(FortProp::Plank, 98.0f, 10.0f + 0.5f * float(k), 0.0f, true);
            for (int k = 0; k < 3; ++k) prop(FortProp::Beam, 98.0f, 14.0f + 0.5f * float(k), 0.0f, true);
            for (int k = 0; k < 3; ++k) prop(FortProp::Ladder, 104.0f, 10.0f + 0.75f * float(k), 0.0f, false);
            prop(FortProp::Cart, 42.0f, 12.0f, 0.0f, true);
            prop(FortProp::HayWagon, 46.0f, 12.0f, 0.0f, true);
            // The core: crates and barrels by the hall, 2 tables in it.
            for (int k = 0; k < 4; ++k) prop(FortProp::Crate, 52.0f + 1.0f * float(k), 33.0f, 4.0f, true);
            for (int k = 0; k < 3; ++k) prop(FortProp::Barrel, 76.0f + 0.875f * float(k), 33.5f, 4.0f, true);
            prop(FortProp::Table, 64.0f, 38.75f, 4.0f, true);
            prop(FortProp::Table, 64.0f, 41.5f, 4.0f, true);
            // The cauldrons (castle-siege.md "Other interactions"): 2 in G2's murder room beside the holes at x 17 and 19 (z 5,
            // through the vault's crown), 1 in G3's beside its hole over the turn at z 25.
            plan.cauldrons.push_back({P3(17.0f, 5.0f, 6.0f), P3(17.0f, 5.0f, 5.0f), P3(17.0f, 0.0f, 5.0f)});
            plan.cauldrons.push_back({P3(19.0f, 5.0f, 6.0f), P3(19.0f, 5.0f, 5.0f), P3(19.0f, 0.0f, 5.0f)});
            plan.cauldrons.push_back({P3(88.0f, 8.0f, 25.0f), P3(87.0f, 8.0f, 25.0f), P3(87.0f, 4.0f, 25.0f)});
            // Stones for the murder holes (crates of them) in G2's murder room, barrels by G3, crates by the postern.
            for (int k = 0; k < 4; ++k) prop(FortProp::Crate, 16.5f + 1.0f * float(k), 4.0f, 5.0f, true);
            prop(FortProp::Barrel, 80.0f, 26.0f, 4.0f, true);
            prop(FortProp::Barrel, 80.0f, 27.0f, 4.0f, true);
            prop(FortProp::Crate, 108.0f, 22.0f, 0.0f, true);
            prop(FortProp::Crate, 108.0f, 26.0f, 0.0f, true);
            // The keep's upper hall: 2 crates.
            prop(FortProp::Crate, 99.0f, 37.0f, 17.25f, true);
            prop(FortProp::Crate, 99.0f, 43.0f, 17.25f, true);
        }
        mark(FortPart::Rooms);
    }

    void FortPlanner::Spawns() {
        // 13. The spawns and the reach check (land.md "Structure bench"): from D1 every ward, the gates' passages, the
        // walks and the sanctum.
        plan.defenderSpawn = P3(64.0f, 4.0f, 40.0f);
        plan.fallbackSpawn = P3(kKeepX - 2.0f, 17.25f, kKeepZ + 2.0f);
        plan.camp = P3(campX, campLevel, 74.0f);
        plan.arrive = P3(-12.0f, plan.terraces[kFortWardBarbican], 12.0f);   // on the bridge's apron
        plan.walkFrom = plan.defenderSpawn;
        // G3's walk (north of the core's terrace, read in the outer ward's lift) is built in the core's lift.
        const float g3Lift = plan.terraces[kFortWardCore] - kFortWardDesign[kFortWardCore];
        for (const glm::vec3 t : {glm::vec3(kKeepX, 12.0f, kKeepZ), glm::vec3(60.0f, 0.0f, 12.0f), glm::vec3(6.0f, -1.0f, 5.0f), glm::vec3(-12.0f, plan.terraces[kFortWardBarbican], 12.0f),
                                  glm::vec3(campX, campLevel, 74.0f), glm::vec3(19.0f, 5.0f, 4.0f), glm::vec3(19.0f, 8.8f, 4.0f), glm::vec3(47.0f, 4.0f, 36.0f),
                                  glm::vec3(87.0f, 12.8f + g3Lift, 25.0f), glm::vec3(21.0f, 13.0f, 39.5f), glm::vec3(90.0f, 12.0f, 44.5f), glm::vec3(88.0f, 8.0f, 27.0f)})
            plan.walkTargets.push_back(P3(t.x, t.y, t.z));
        // Each block's roof (an unfinished tower has none) and the keep's floors, beside the stair's step that comes up to
        // them: a stair that stops short or opens into a roof leaves them out of reach.
        for (const FortRecord& r : plan.records) {
            if (r.shape != FortShape::Block || (r.trim & FortTrim_Unfinished) != 0) continue;
            const FortStair st = FortStairOf(r);
            const glm::vec2 side(-r.b.y, r.b.x);
            std::vector<float> levels;
            if (r.block == FortBlock::Keep)
                for (float f = r.lo + 5.25f; f < r.hi - 2.5f; f += 6.0f) levels.push_back(f);
            levels.push_back(r.hi);
            for (const float level : levels) {
                const int rank = (int(std::floor((level - r.lo) / 0.25f + 1.0e-3f)) - 1) % 12;
                const int s = ((rank - st.phase) % 12 + 12) % 12;
                const glm::vec2 mid(kTurn[s][0] + kTurn[(s + 1) % 12][0], kTurn[s][1] + kTurn[(s + 1) % 12][1]), d = mid / Length(mid);
                const glm::vec2 p = st.centre + (r.b * d.x + side * d.y) * (st.radius + 0.5f);
                plan.walkTargets.push_back(glm::vec3(p.x, level, p.y));
            }
        }
    }

    void FortPlanner::SiegeChecks() {
        // 13. The siege checks' data (castle-siege.md "Static checks first (the structure bench)"): what shuts, the wards,
        // the attacker routes the bench can walk (R1 the gates, R2 the old gate, R3 the climb, R4 the mine, R5 the tunnel;
        // R6's chute needs the Updraft, no walk) and the defence points.
        {
            const auto wbox = [&](float x0, float z0, float x1, float z1, float y0, float y1) {
                // One lift for the whole box: the lift at its middle.
                const float l = liftAt(0.5f * (x0 + x1), 0.5f * (z0 + z1));
                const glm::vec2 pa = P(x0, z0), pb = P(x1, z1);
                const glm::vec3 a(pa.x, H0 + l + y0, pa.y), b(pb.x, H0 + l + y1, pb.y);
                return FortBox{glm::min(a, b), glm::max(a, b)};
            };
            // A spell stair (Rising Spire's) down and out from (x, z) at height y along (dx, dz), 1 step of 0.25 m a 0.25 m.
            const auto stair = [&](float x, float z, float y, float dx, float dz, float half) {
                std::vector<FortBox> out;
                for (int k = 0; k < 48; ++k) {
                    const float a = 0.25f * float(k), b = 0.25f * float(k + 1);
                    const float x0 = x + dx * a - std::abs(dz) * half, x1 = x + dx * b + std::abs(dz) * half;
                    const float z0 = z + dz * a - std::abs(dx) * half, z1 = z + dz * b + std::abs(dx) * half;
                    out.push_back(wbox(std::min(x0, x1), std::min(z0, z1), std::max(x0, x1), std::max(z0, z1), y - b - 40.0f, y - a));
                }
                return out;
            };
            // G3 stands north of the core's terrace but is built in the core's lift (FortPlanGates): its box takes it too.
            pinLiftOf(plan.terraces[kFortWardCore] - kFortWardDesign[kFortWardCore]);
            const FortBox g3Closed = wbox(84.75f, 23.25f, 85.25f, 26.75f, 4.0f, 7.5f);
            unpin();
            plan.closed = {wbox(-1.25f, 10.0f, 1.25f, 14.0f, -1.0f, 3.0f), wbox(14.75f, 2.75f, 15.25f, 7.25f, 0.0f, 4.5f),
                           wbox(20.75f, 2.75f, 21.25f, 7.25f, 0.0f, 4.5f), g3Closed,
                           wbox(110.75f, 23.5f, 113.25f, 24.5f, 0.0f, 2.25f)};
            const glm::vec3 sanctum = P3(kKeepX, 12.0f, kKeepZ), ward = P3(60.0f, 0.0f, 12.0f);
            plan.wards = {ward, P3(6.0f, -1.0f, 5.0f), P3(47.0f, 4.0f, 36.0f), sanctum};
            // The land on every side: the north slope, past the road's west leg, under the Horn, the summit south and east of
            // the Anvil, the east hill.
            for (const glm::vec2 o : {glm::vec2(56.0f, -14.0f), glm::vec2(-18.0f, 36.0f), glm::vec2(20.0f, 62.0f), glm::vec2(92.0f, 56.0f), glm::vec2(92.0f, 66.0f), glm::vec2(100.0f, 60.0f),
                                      glm::vec2(122.0f, 34.0f), glm::vec2(126.0f, 8.0f)})
                plan.outside.push_back(P3(o.x, 0.0f, o.y));
            plan.routes.push_back({"R1 gates", {}, {}, plan.camp, sanctum});
            plan.routes.push_back({"R2 old gate", {wbox(66.75f, -2.25f, 69.25f, 0.5f, 0.0f, 3.5f)}, stair(68.0f, -2.25f, 0.0f, 0.0f, -1.0f, 1.25f),
                                   P3(68.0f, -3.0f, -5.375f), ward});
            {
                // The climb starts on its stair 4 m out over the scarp's top (a spire's stair from the land below).
                const int k = 16;
                plan.routes.push_back({"R3 climb", {}, stair(113.25f, 9.0f, kWalk, 1.0f, 0.0f, 0.75f), P3(113.375f + 0.25f * float(k), kWalk - 0.25f * float(k), 9.0f),
                                       P3(100.0f, 0.0f, 12.0f)});
            }
            {
                std::vector<FortBox> ramp;
                for (int k = 0; k < 16; ++k) ramp.push_back(wbox(39.0f, 1.5f + 0.25f * float(k), 41.0f, 1.75f + 0.25f * float(k), -4.5f, -4.0f + 0.25f * float(k + 1)));
                // On a terraced site the land north of the curtain may lie under the mine's floor: the diggers' floor under
                // the mouth and a spell stair from it down north to the land.
                ramp.push_back(wbox(39.25f, -9.0f, 40.75f, -2.5f, -44.0f, -4.0f));
                for (const FortBox& b : stair(40.0f, -9.0f, -4.0f, 0.0f, -1.0f, 0.75f)) ramp.push_back(b);
                plan.routes.push_back({"R4 mine", {wbox(39.25f, -9.0f, 40.75f, -2.5f, -4.0f, -1.75f), wbox(39.0f, -2.5f, 41.0f, 1.5f, -4.0f, 12.0f), wbox(39.0f, 1.5f, 41.0f, 5.75f, -4.0f, 3.0f)}, ramp,
                                       P3(40.0f, -4.0f, -6.0f), P3(40.0f, 0.0f, 8.0f)});
            }
            {
                const glm::vec3 mouth = plan.tunnelMouth;
                const glm::vec2 o = glm::vec2(mouth.x, mouth.z) - plan.frameOrigin;
                const float mz = Dot(o, S), foot = mouth.y - Yat(0.0f, 92.0f, mz - 0.75f);
                plan.routes.push_back({"R5 tunnel", {wbox(91.5f, mz - 1.5f, 92.5f, mz, foot, foot + 2.25f)}, {}, plan.cleftTop, sanctum});
            }
            // R6b the slop drain (castle-interiors.md "The kitchen"): an attacker lifted up the chute stands on a ledge at
            // the duct's level, carves the duct out to a passage and comes into the kitchen; the barred door ends it there.
            plan.routes.push_back({"R6b slop drain", {wbox(60.5f, 45.25f, 63.75f, 46.25f, 0.5f, 2.5f), wbox(62.75f, 43.25f, 63.75f, 46.25f, 0.5f, 2.5f)},
                                   {wbox(59.5f, 45.5f, 60.5f, 46.5f, 0.25f, 0.5f)}, P3(60.0f, 0.5f, 46.0f), P3(63.0f, 0.5f, 40.5f)});
            // The times of "Defender routes"; G2's winch room (12 s there), the barbican's walk (10 s) and the postern (8 s) take
            // this layout's walk: the core reaches the barbican over the Horn walkway, the outer ward by G3's ramp.
            // The barbican's north walk climbs from its own terrace at x 0 to the curtain's walk at x 14: x 7 is half way.
            const float barbicanRise = (plan.terraces[kFortWardOuter] - kFortWardDesign[kFortWardOuter]) -
                                       (plan.terraces[kFortWardBarbican] - kFortWardDesign[kFortWardBarbican]);
            pinLiftOf(plan.terraces[kFortWardCore] - kFortWardDesign[kFortWardCore]);   // G3's lift (FortPlanGates)
            const glm::vec3 g3Murder = P3(88.5f, 8.0f, 24.0f);
            unpin();
            plan.defences = {{"G2's winch room", P3(19.0f, kWalk, 4.0f), 16.0f},
                             {"the barbican's walk", P3(7.0f, kWalk + 0.5f * barbicanRise, 0.25f), 17.0f},
                             {"G3's murder room", g3Murder, 5.0f}, {"the north walk at T2", P3(60.0f, kWalk, 0.25f), 13.0f},
                             {"the postern", P3(110.0f, 0.0f, 24.0f), 10.0f}, {"the sanctum", sanctum, 9.0f}};
        }
    }

    void FortPlanner::Rooms() {
        // 14. The rooms (castle-interiors.md "Data"): each room's air, a camera's eye and the point it looks at, its floor.
        {
            const auto room = [&](const char* name, glm::vec3 lo, glm::vec3 hi, glm::vec3 eye, glm::vec3 look) {
                const glm::vec3 a = P3(lo.x, lo.y, lo.z), b = P3(hi.x, hi.y, hi.z);
                // The floor is the box's floor, lifted with it (its ward's terrace).
                const FortBox box{glm::min(a, b), glm::max(a, b)};
                plan.rooms.push_back({name, box, P3(eye.x, eye.y, eye.z), P3(look.x, look.y, look.z), box.min.y});
            };
            room("hall", {58.75f, 4.0f, 36.75f}, {69.25f, 12.0f, 43.25f}, {61.75f, 9.25f, 42.75f}, {68.5f, 7.0f, 39.5f});
            room("market", {56.0f, 0.0f, 8.0f}, {80.0f, 6.0f, 21.0f}, {78.75f, 5.0f, 12.0f}, {62.0f, 0.5f, 17.0f});
            room("chapel", {74.75f, 4.0f, 38.75f}, {79.25f, 9.0f, 42.25f}, {75.0f, 6.0f, 42.0f}, {79.0f, 5.0f, 40.0f});
            room("sanctum", {97.0f, 12.0f, 35.0f}, {107.0f, 17.0f, 45.0f}, {98.0f, 14.75f, 44.0f}, {104.5f, 12.5f, 36.5f});
            room("kitchen", {58.75f, 0.5f, 36.75f}, {69.25f, 3.0f, 43.25f}, {63.5f, 2.375f, 37.375f}, {65.5f, 1.0f, 43.0f});
            room("jail", {97.5f, 7.0f, 35.5f}, {106.5f, 9.5f, 41.75f}, {106.0f, 8.75f, 40.5f}, {99.0f, 7.75f, 37.0f});
            room("armory", {83.0f, 0.0f, 1.5f}, {95.0f, 4.75f, 5.5f}, {94.25f, 2.5f, 5.0f}, {85.0f, 1.0f, 2.5f});
            room("guard-hall", {97.0f, 17.25f, 35.0f}, {107.0f, 22.75f, 45.0f}, {98.0f, 19.5f, 44.25f}, {103.0f, 17.75f, 37.0f});
            room("bedchamber", {96.0f, 23.25f, 34.0f}, {102.0f, 28.75f, 46.0f}, {101.5f, 25.5f, 45.5f}, {97.75f, 24.0f, 35.5f});
            room("queen", {102.25f, 23.25f, 34.0f}, {108.0f, 28.75f, 46.0f}, {102.75f, 25.5f, 41.5f}, {106.5f, 24.0f, 35.0f});
            room("solar", {96.0f, 29.25f, 34.0f}, {108.0f, 33.5f, 46.0f}, {99.0f, 31.75f, 45.5f}, {102.0f, 30.25f, 34.5f});
            room("tower-alchemy", {37.75f, 4.0f, 33.75f}, {44.25f, 8.15f, 40.25f}, {39.5f, 6.0f, 39.5f}, {43.5f, 4.75f, 35.0f});
            room("tower-library", {37.75f, 8.4f, 33.75f}, {44.25f, 12.55f, 40.25f}, {39.75f, 10.75f, 39.5f}, {43.5f, 9.25f, 35.5f});
            room("tower-study", {37.75f, 12.8f, 33.75f}, {44.25f, 16.7f, 40.25f}, {39.75f, 14.75f, 39.5f}, {42.5f, 14.0f, 35.5f});
            room("tower-deck", {36.5f, 17.2f, 32.5f}, {45.5f, 21.75f, 41.5f}, {38.5f, 19.25f, 39.25f}, {43.0f, 17.75f, 35.5f});
            // The readable notes (castle-interiors.md "Readable notes") whose room exists.
            const auto readable = [&](const char* id, const char* in, glm::vec3 at) {
                if (FindFortRoom(plan, in) != nullptr) plan.readables.push_back({id, P3(at.x, at.y, at.z)});
            };
            readable("kitchen_list", "kitchen", {65.5f, 0.5f, 42.75f});
            readable("ysolde_journal", "tower-study", {43.5f, 12.8f, 39.0f});
            readable("king_letter", "bedchamber", {100.5f, 23.25f, 35.0f});
            readable("armory_tally", "armory", {88.0f, 0.0f, 4.5f});
            readable("market_board", "market", {65.75f, 0.0f, 18.25f});
        }
    }
}
