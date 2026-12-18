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
            use(keepPad);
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
                door.sill = Y(23.25f);
                door.head = Y(25.5f);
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
            use(chapelPad);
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
                r.hi = std::round(Y(4.0f) / vs) * vs;
                r.text = uint8_t(plan.texts.size());
                plan.texts.emplace_back("ELSA");
                const glm::vec2 a = P(75.875f, 40.125f), b = P(78.0f, 41.0f);
                const glm::vec2 lo = glm::min(a, b), hi = glm::max(a, b);
                r.min = glm::ivec3(C(lo.x), C(r.hi) - 2, C(lo.y));
                r.max = glm::ivec3(C(hi.x), C(r.hi) + 1, C(hi.y));
                plan.records.push_back(r);
            }
            plan.walkTargets.push_back(P3(77.0f, 4.0f, 40.5f));      // the chapel
            use(hallPad);
            // The servants' quarters in the hall's loft: 4 straw pallets along its south wall, 2 chests, a peg rail. The
            // way from the loft's stair to the gallery (x 60-62.25, z 36.75-40.5) stays clear.
            for (int k = 0; k < 4; ++k) fbox(58.75f + 0.875f * float(k), 41.625f, 59.375f + 0.875f * float(k), 43.25f, 8.0f, 8.25f, m.thatch);
            chest(60.25f, 40.75f, 61.0f, 41.25f, 8.0f);   // at the pallets' feet, clear of the way from the stair to the gallery
            chest(61.25f, 40.75f, 62.0f, 41.25f, 8.0f);
            fbox(58.75f, 41.25f, 58.875f, 43.25f, 9.5f, 9.625f, m.wood);
            for (const float z : {41.5f, 42.125f, 42.75f}) fbox(58.875f, z, 59.0f, z + 0.125f, 9.5f, 9.625f, m.wood);
            use(keepPad);
            plan.walkTargets.push_back(P3(99.0f, 23.25f, 40.0f));    // the bedchamber
            plan.walkTargets.push_back(P3(104.0f, 23.25f, 38.0f));   // the queen's chamber
            plan.walkTargets.push_back(P3(101.0f, 29.25f, 40.0f));   // the solar
            plain();
        }
        mark(FortPart::Interiors);
    }

    void FortPlanner::MageTower() {
        // The mage tower (castle-interiors.md "The mage tower"): an octagon on the terrace under the keep, 4 floors (the
        // alchemy floor, the library, the study, the observatory's deck) under an open cupola. Its ground door faces down
        // the hill; its upper door opens onto a timber bridge to the keep's terrace.
        {
            use(magePad);
            constexpr float kTowerX = 41.0f, kTowerZ = 37.0f, kTowerHalf = 4.5f, kDeck = 17.2f;
            const size_t tower = block(FortBlock::MageTower, {kTowerX, kTowerZ}, north, kTowerHalf, 4.0f, kDeck);
            walkDoor(tower, {kTowerX, kTowerZ}, north, kTowerBridge);
            // The bridge falls from the upper door to the edge of the keep's terrace: planks on 2 stringers, a trestle under
            // its middle, an oak rail each side.
            {
                const float planZ = pad.to.y;
                const std::vector<glm::vec2>& e = edges[5];
                size_t j = 0;
                while (j + 2 < e.size() && e[j + 1].y <= planZ) ++j;
                const float slope = (e[j + 1].x - e[j].x) / (e[j + 1].y - e[j].y), edgeX = e[j].x + slope * (planZ - e[j].y);
                const float edge = std::round((kTowerZ + edgeX - pad.to.x) * 8.0f) * 0.125f, floor = plan.levels[6] - pad.lift, skew = std::abs(slope) * 0.75f;
                const glm::vec2 from(kTowerX, kTowerZ - kTowerHalf), to(kTowerX, edge - 0.5f);
                const float fall = floor - kTowerBridge, middle = 0.5f * (from.y + to.y);
                fbox(kTowerX - 0.75f, edge - 0.75f - skew, kTowerX + 0.75f, edge + 0.75f + skew, floor, floor + 2.25f, 0);   // the way through the parapet
                beam(from, to, 0.75f, kTowerBridge - 0.25f, kTowerBridge, m.planks, fall);
                const float railEnd = edge + 0.75f + skew;
                const auto deckAt = [&](float z) { return kTowerBridge + fall * (from.y - z) / (from.y - to.y); };
                for (const float s : {-0.625f, 0.625f}) {
                    const glm::vec2 side(s, 0.0f);
                    beam(from + side, to + side, 0.125f, kTowerBridge - 0.5f, kTowerBridge - 0.25f, m.wood, fall);
                    const float x = kTowerX + (s < 0.0f ? -0.75f : 0.625f);
                    beam({x + 0.0625f, from.y}, {x + 0.0625f, railEnd}, 0.0625f, kTowerBridge + 0.75f, kTowerBridge + 1.0f, m.wood, deckAt(railEnd) - kTowerBridge);
                    for (const float z : {from.y - 0.125f, middle, railEnd}) fbox(x, z, x + 0.125f, z + 0.125f, deckAt(z) - 0.25f, deckAt(z) + 0.875f, m.wood);
                    fbox(kTowerX + s - 0.125f, middle - 0.125f, kTowerX + s + 0.125f, middle + 0.125f, 3.5f, deckAt(middle) - 0.25f, m.wood);
                }
                plan.walkTargets.push_back(P3(kTowerX, deckAt(middle), middle));   // the bridge
            }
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
                const FortRecord r = FortConeRecord(t.a, t.b, FortBlock::MageTower, 4.75f, Y(kDeck + 2.55f), 0.42f, m.slate, reach, vs);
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
            leaf("mage tower door", {41.5f, 4.0f, 40.5f}, {40.5f, 4.0f, 40.5f}, 2.25f, {41.0f, 4.0f, 39.5f});   // barred from inside
            bar({40.125f, 4.0f, 39.875f});
            leaf("mage tower bridge door", {41.5f, kTowerBridge, 33.5f}, {40.5f, kTowerBridge, 33.5f}, 2.25f, {41.0f, kTowerBridge, 34.5f});
            plain();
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
                cell(glm::vec3(p1.x, Y(y) - vs * 0.5f, p1.y), m.iron);
                cell(glm::vec3(p2.x, Y(y) - vs * 0.5f, p2.y), m.iron);
                cell(glm::vec3(p2.x, Y(y) + vs * 0.5f, p2.y), m.torch);
                const glm::vec2 l = p2 + nw * 0.3f;
                plan.lights.push_back({glm::vec3(l.x, Y(y) + 0.35f, l.y), kFlame, 3.0f, 6.0f});
            };
            const auto brazier = [&](float x, float z, float floor, float radius = 7.0f) {
                fbox(x - 0.125f, z - 0.125f, x + 0.125f, z + 0.125f, floor, floor + 0.5f, m.iron);
                fbox(x - 0.25f, z - 0.25f, x + 0.25f, z + 0.25f, floor + 0.5f, floor + 0.75f, m.iron);
                fbox(x - 0.125f, z - 0.125f, x + 0.125f, z + 0.125f, floor + 0.75f, floor + 0.875f, m.torch);
                plan.lights.push_back({P3(x, floor + 1.4f, z), kEmbers, 3.5f, radius});
            };
            for (const float s : {-1.0f, 1.0f}) torch(gateAt.x + 1.0f, gateAt.y + s * 1.75f, {0.0f, -s}, gateLevel + 2.0f);   // G1, outside its leaves
            for (int w = 0; w < 2; ++w) {
                // G2 and G3: a torch each side of the passage's inner end, one in the chamber.
                const glm::vec2 c = wardGate[size_t(w)];
                const float top = plan.levels[size_t(w == 0 ? kWardEdgeA : kWardEdgeB)], back = c.x - (w == 0 ? 7.75f : 5.0f);
                for (const float s : {-2.125f, 2.125f}) torch(back, c.y + s, {-1.0f, 0.0f}, top + 2.25f);
                torch(c.x - 4.0f, c.y, {1.0f, 0.0f}, top + kWardWalk + 1.5f);
            }
            for (const TunnelTorch& tt : tunnelTorches) {
                plan.fragileLights.push_back(uint32_t(plan.lights.size()));
                torch(tt.x, tt.z, tt.n, tt.floor + 1.5f);
            }
            use(hallPad);
            // The hall: its fireplace's embers (castle-interiors.md "The king's hall"), a torch on the east gable south of the law.
            plan.lights.push_back({P3(65.0f, 4.75f, 43.0f), kEmbers, 3.5f, 6.0f});
            torch(69.25f, 42.75f, {-1.0f, 0.0f}, 10.0f);
            plan.lights.push_back({P3(64.875f, 1.0f, 42.875f), kEmbers, 3.0f, 5.0f});   // the kitchen's hearth
            torch(58.0f, 40.0f, {-1.0f, 0.0f}, 6.5f);     // the upper ward, by the hall
            use(keepPad);
            brazier(98.25f, 41.0f, 7.0f);                  // the jail's guard room
            torch(106.5f, 40.25f, {-1.0f, 0.0f}, 8.5f);    // the jail's corridor
            // The living rooms (castle-interiors.md "The living rooms"): the sanctum's, the bedchamber's and the solar's
            // braziers and the chapel's candles, each radius 5 m. The guard hall has none (open question 13).
            brazier(106.0f, 36.0f, 12.0f, 5.0f);
            brazier(97.0f, 39.0f, 23.25f, 5.0f);
            brazier(98.0f, 44.0f, 29.25f, 5.0f);
            torch(94.0f, 37.0f, {-1.0f, 0.0f}, 15.5f);    // the keep's door
            use(armoryPad);
            plan.lights.push_back({P3(83.75f, 1.25f, 2.875f), kEmbers, 3.0f, 5.0f});   // the armory's forge
            use(chapelPad);
            plan.lights.push_back({P3(78.75f, 5.5f, 40.5f), kFlame, 2.0f, 5.0f});
            // The mage tower: the athanor's embers, the library's lamp, the study's focus stones (blue-violet).
            use(magePad);
            plan.lights.push_back({P3(42.875f, 4.375f, 35.0f), kEmbers, 3.0f, 5.0f});
            plan.lights.push_back({P3(41.0625f, 9.75f, 39.1875f), glm::vec3(1.0f, 0.72f, 0.42f), 3.0f, 5.0f});
            plan.lights.push_back({P3(40.75f, 14.4f, 39.5f), glm::vec3(0.6f, 0.45f, 1.0f), 2.5f, 5.0f});
            plain();
            const auto prop = [&](FortProp kind, float x, float z, float floor, bool planX) {
                if (plan.props.size() >= 48) return;
                const glm::vec2 d = Dir(planX ? 1.0f : 0.0f, planX ? 0.0f : 1.0f);
                plan.props.push_back({kind, P3(x, floor, z), std::abs(d.x) > 0.5f});
            };
            const std::vector<float>& level = plan.levels;
            // The gate yard: supplies by the gate, timber at its south end, a cart, the hay wagon by the stables.
            for (int k = 0; k < 4; ++k) prop(FortProp::Crate, 43.25f + 1.0f * float(k % 2), -20.5f + 1.0f * float(k / 2), level[0], true);
            for (int k = 0; k < 4; ++k) prop(FortProp::Plank, 36.5f, 0.0f + 0.5f * float(k), level[0], true);
            for (int k = 0; k < 2; ++k) prop(FortProp::Beam, 36.5f, 2.25f + 0.5f * float(k), level[0], true);
            prop(FortProp::Cart, 39.5f, 0.0f, level[0], false);
            prop(FortProp::HayWagon, 34.5f, -29.0f, level[0], true);
            // The second terrace: barrels at the foot of the ward wall.
            for (int k = 0; k < 3; ++k) prop(FortProp::Barrel, 26.75f, 1.0f + 0.875f * float(k), level[1], true);
            // The middle ward: crates behind G2 and by the postern, barrels and a cart by the chapel.
            for (int k = 0; k < 2; ++k) prop(FortProp::Crate, wardGate[0].x - 9.5f, wardGate[0].y - 3.5f - 1.0f * float(k), level[2], true);
            for (int k = 0; k < 2; ++k) prop(FortProp::Crate, 1.5f + 1.0f * float(k), 31.25f, level[2], true);
            for (int k = 0; k < 3; ++k) prop(FortProp::Barrel, 7.25f + 0.875f * float(k), 6.0f, level[3], true);
            prop(FortProp::Cart, 8.5f, 9.0f, level[3], false);
            // The upper ward: crates by the hall and 2 tables in it, ladders on the terrace under the keep.
            for (int k = 0; k < 4; ++k) prop(FortProp::Crate, -9.5f + 1.0f * float(k), 6.0f, level[4], true);
            for (int k = 0; k < 3; ++k) prop(FortProp::Ladder, -28.0f + 0.75f * float(k), 22.0f, level[5], false);
            use(hallPad);
            prop(FortProp::Table, 64.0f, 38.75f, 4.0f, true);
            prop(FortProp::Table, 64.0f, 41.5f, 4.0f, true);
            use(keepPad);   // the guard hall
            prop(FortProp::Crate, 99.0f, 37.0f, 17.25f, true);
            prop(FortProp::Crate, 99.0f, 43.0f, 17.25f, true);
            plain();
        }
        mark(FortPart::Rooms);
    }

    glm::vec3 FortPlanner::besideStair(const FortRecord& r, float level) const {
        const FortStair st = FortStairOf(r);
        const glm::vec2 side(-r.b.y, r.b.x);
        const int rank = (int(std::floor((level - r.lo) / 0.25f + 1.0e-3f)) - 1) % 12, s = ((rank - st.phase) % 12 + 12) % 12;
        const glm::vec2 mid(kTurn[s][0] + kTurn[(s + 1) % 12][0], kTurn[s][1] + kTurn[(s + 1) % 12][1]), d = mid / Length(mid);
        const glm::vec2 p = st.centre + (r.b * d.x + side * d.y) * (st.radius + 0.5f);
        return glm::vec3(p.x, level, p.y);
    }

    void FortPlanner::Spawns() {
        // The spawns and the reach check (land.md "Structure bench"): from D1 every terrace, the gates' chambers, the towers'
        // roofs and the rooms.
        use(hallPad);
        plan.defenderSpawn = P3(64.0f, 4.0f, 40.0f);
        plan.hall = box3({58.0f, 3.5f, 36.0f}, {70.0f, 7.0f, 44.0f});
        plan.defenders.push_back({plan.defenderSpawn, plan.hall});
        use(keepPad);
        plan.fallbackSpawn = P3(100.0f, 17.25f, 42.0f);
        plan.defenders.push_back({plan.fallbackSpawn, box3({95.0f, 16.5f, 33.0f}, {109.0f, 21.0f, 47.0f})});
        plain();
        plan.walkFrom = plan.defenderSpawn;
        plan.walkTargets.push_back(plan.arrive);
        // D3: under the roof of the north flank's upper tower. D4: G2's chamber.
        const FortRecord flank = plan.records[towers[3]];
        const glm::vec3 reach(flank.half + 0.5f, 0.0f, flank.half + 0.5f), roof(flank.a.x, flank.hi, flank.a.y);
        plan.defenders.push_back({besideStair(flank, flank.hi), {roof - reach - glm::vec3(0.0f, 0.5f, 0.0f), roof + reach + glm::vec3(0.0f, 3.5f, 0.0f)}});
        const glm::vec2 c = wardGate[0];
        const float chamber = plan.levels[size_t(kWardEdgeA)] + kWardWalk;
        plan.defenders.push_back({P3(c.x - 0.375f, chamber, c.y - 0.875f), box3({c.x - 7.0f, chamber - 0.5f, c.y - 6.75f}, {c.x + 3.0f, chamber + 3.5f, c.y + 6.75f})});
        // The attackers' points on the land round the castle: the north slope, the road's north side, the south slope (2),
        // the hill behind the shield wall.
        for (const glm::vec2 a : {glm::vec2(0.0f, -54.0f), glm::vec2(58.0f, -34.0f), glm::vec2(22.0f, 44.0f), glm::vec2(-24.0f, 58.0f), glm::vec2(-60.0f, -8.0f)}) {
            const glm::vec2 p = P(a.x, a.y);
            plan.attackers.push_back(glm::vec3(p.x, ground(p), p.y));
        }
        glm::vec2 lo(1.0e30f), hi(-1.0e30f);
        for (int i = 0; i < kNodes; ++i) {
            lo = glm::min(lo, Node(i));
            hi = glm::max(hi, Node(i));
        }
        plan.bailey = box3({lo.x, -3.0f, lo.y}, {hi.x, plan.levels.back() + 28.0f, hi.y});
        // The terraces rise one over another, so a ward is a band of heights inside the curtain.
        const auto band = [&](float y0, float y1) { plan.wardBoxes.push_back(box3({lo.x, y0, lo.y}, {hi.x, y1, hi.y})); };
        band(-3.0f, plan.levels[1] - 0.5f);
        band(plan.levels[1] - 0.5f, plan.levels[size_t(kWardEdgeB)] - 0.5f);
        band(plan.levels[size_t(kWardEdgeB)] - 0.5f, plan.levels[6] + 12.0f);
        plan.wardBoxes.push_back(box3({kKeepX - 8.0f, plan.levels[6] - 1.0f, kKeepZ - 8.0f}, {kKeepX + 8.0f, plan.levels[6] + 24.0f, kKeepZ + 8.0f}));
        plan.wardBoxes.push_back({glm::min(tunnelWay.back(), plan.tunnelMouth) - 1.5f, glm::max(tunnelWay.back(), plan.tunnelMouth) + glm::vec3(0.0f, 2.5f, 1.5f)});
        // Each block's roof (an unfinished tower has none) and the keep's floors, beside the stair's step that comes up to
        // them: a stair that stops short or opens into a roof leaves them out of reach.
        for (const FortRecord& r : plan.records) {
            if (r.shape != FortShape::Block || (r.trim & FortTrim_Unfinished) != 0) continue;
            if (r.block == FortBlock::Keep)
                for (float f = r.lo + 5.25f; f < r.hi - 2.5f; f += 6.0f) plan.walkTargets.push_back(besideStair(r, f));
            plan.walkTargets.push_back(besideStair(r, r.hi));
        }
    }

    void FortPlanner::SiegeChecks() {
        // The siege checks' data (castle-siege.md "Static checks first (the structure bench)"): the wards, the attacker
        // routes the bench can walk (R1 the gates, R2 the old gate, R3 the climb, R4 the mine, R5 the tunnel; R6's chute
        // needs the Updraft, no walk) and the defence points.
        const std::vector<float>& level = plan.levels;
        // A spell stair (Rising Spire's) down and out from (x, z) at height y towards negative z, a step of 0.25 m a 0.25 m.
        const auto stair = [&](float x, float z, float y, float half) {
            std::vector<FortBox> out;
            for (int k = 0; k < 48; ++k) {
                const float a = 0.25f * float(k), b = a + 0.25f;
                out.push_back(box3({x - half, y - b - 40.0f, z - b}, {x + half, y - a, z - a}));
            }
            return out;
        };
        const auto onLand = [&](float x, float z) {
            const glm::vec2 p = P(x, z);
            return glm::vec3(p.x, ground(p), p.y);
        };
        use(keepPad);
        const glm::vec3 sanctum = P3(kKeepDesignX, kKeepDesignFloor, kKeepDesignZ), undercroft = P3(99.0f, 7.0f, 45.5f);
        plain();
        const glm::vec3 lower = P3(29.0f, level[1], 0.0f), yard = P3(38.0f, level[0], -20.0f), middle = P3(wardGate[0].x - 9.5f, level[2], wardGate[0].y);
        plan.wards = {lower, yard, P3(wardGate[1].x - 7.0f, level[4], wardGate[1].y), sanctum, middle};
        for (const glm::vec2 o : {glm::vec2(26.0f, -46.0f), glm::vec2(0.0f, -50.0f), glm::vec2(-24.0f, -50.0f), glm::vec2(-52.0f, -40.0f), glm::vec2(-54.0f, -6.0f), glm::vec2(-44.0f, 34.0f),
                                  glm::vec2(-14.0f, 50.0f), glm::vec2(12.0f, 42.0f), glm::vec2(38.0f, 22.0f), glm::vec2(58.0f, -2.0f), glm::vec2(58.0f, -34.0f)})
            plan.outside.push_back(P3(o.x, 0.0f, o.y));
        plan.routes.push_back({"R1 gates", {}, {}, plan.camp, sanctum, plan.camp, {}});
        use(oldGatePad);
        plan.routes.push_back({"R2 old gate", {box3({66.75f, 0.0f, -2.25f}, {69.25f, 3.5f, 0.5f})}, stair(68.0f, -2.25f, 0.0f, 1.25f), P3(68.0f, -3.0f, -5.375f), lower,
                               onLand(68.0f, -14.0f), {}});
        plain();
        {
            // The climb: a spire's stair up to the gap in the repair patch's parapet.
            const FortRecord& patch = plan.records[runs[1]];
            const glm::vec2 a = Node(1), d = (Node(2) - a) / Length(Node(2) - a);
            const float along = 0.5f * (patch.patchLo + patch.patchHi), walk = std::floor((FortWalk(patch, along) - H0) * 8.0f) * 0.125f;
            const glm::vec2 at = a + d * along;
            const float x = std::round(at.x * 8.0f) * 0.125f, z = std::round((at.y - 1.125f) * 8.0f) * 0.125f;
            constexpr int k = 16;
            plan.routes.push_back({"R3 climb", {}, stair(x, z, walk, 0.75f), P3(x, walk - 0.25f * float(k), z - 0.125f - 0.25f * float(k)), yard, onLand(x, z - 14.0f), {}});
        }
        {
            use(minePad);
            std::vector<FortBox> ramp;
            for (int k = 0; k < 16; ++k) ramp.push_back(box3({39.0f, -4.5f, 1.5f + 0.25f * float(k)}, {41.0f, -4.0f + 0.25f * float(k + 1), 1.75f + 0.25f * float(k)}));
            // Where the land outside lies under the mine's floor: the diggers' floor under the mouth and a spell stair down.
            ramp.push_back(box3({39.25f, -44.0f, -9.0f}, {40.75f, -4.0f, -1.75f}));
            for (const FortBox& b : stair(40.0f, -9.0f, -4.0f, 0.75f)) ramp.push_back(b);
            plan.routes.push_back({"R4 mine",
                                   {box3({39.25f, -4.0f, -9.0f}, {40.75f, -1.75f, -1.75f}), box3({39.0f, -4.0f, -2.5f}, {41.0f, 12.0f, 1.5f}), box3({39.0f, -4.0f, 1.5f}, {41.0f, 3.0f, 5.75f})},
                                   ramp, P3(40.0f, -4.0f, -6.0f), P3(40.0f, 0.0f, 8.0f), onLand(40.0f, -14.0f), {P3(40.0f, -4.0f, -9.25f), P3(40.0f, -4.0f, -20.0f)}});
            plain();
        }
        {
            const glm::vec2 o = glm::vec2(plan.tunnelMouth.x, plan.tunnelMouth.z) - plan.frameOrigin;
            const float x = Dot(o, E), z = Dot(o, S), y = plan.tunnelMouth.y - H0;
            std::vector<glm::vec3> via = tunnelWay;
            via.push_back(undercroft);
            plan.routes.push_back({"R5 tunnel", {box3({x - 1.5f, y, z - 0.5f}, {x, y + 2.25f, z + 0.5f})}, {}, plan.cleftTop, sanctum, onLand(x + 14.0f, z + 4.0f), via});
        }
        // R6b the slop drain (castle-interiors.md "The kitchen"): an attacker lifted up the latrine's shaft stands on a ledge
        // at the duct's level, carves the duct out to a passage and comes into the kitchen; the barred door ends it there.
        use(hallPad);
        plan.routes.push_back({"R6b slop drain", {box3({60.5f, 0.5f, 46.75f}, {63.75f, 2.5f, 47.75f}), box3({62.75f, 0.5f, 43.25f}, {63.75f, 2.5f, 47.75f})},
                               {box3({59.5f, 0.25f, 47.0f}, {60.5f, 0.5f, 48.0f})}, P3(60.0f, 0.5f, 47.5f), P3(63.0f, 0.5f, 40.5f), P3(60.0f, 0.5f, 47.5f), {}});
        use(posternPad);
        const glm::vec3 postern = P3(110.0f, 0.0f, 24.0f);
        plain();
        // The times of "Defender routes".
        const auto chamber = [&](int w) {
            return P3(wardGate[size_t(w)].x - 0.375f, level[size_t(w == 0 ? kWardEdgeA : kWardEdgeB)] + kWardWalk, wardGate[size_t(w)].y - 0.875f);
        };
        const auto onWalk = [&](int run, float share) {
            const FortRecord& r = plan.records[runs[size_t(run)]];
            const glm::vec2 p = r.a + (r.b - r.a) * share - r.out * 0.25f;
            return glm::vec3(p.x, FortWalk(r, Length(r.b - r.a) * share), p.y);
        };
        plan.defences = {{"G2's chamber", chamber(0), 16.0f}, {"the outer gate's walk", onWalk(kNodes - 1, 0.7f), 26.0f},
                         {"G3's chamber", chamber(1), 8.0f},  {"the north walk over the old gate", onWalk(2, 0.35f), 20.0f},
                         {"the postern", postern, 16.0f},     {"the sanctum", sanctum, 14.0f}};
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
            use(hallPad);
            room("hall", {58.75f, 4.0f, 36.75f}, {69.25f, 12.0f, 43.25f}, {61.75f, 9.25f, 42.75f}, {68.5f, 7.0f, 39.5f});
            plain();
            room("market", {34.75f, 0.0f, -25.0f}, {43.0f, 6.0f, 0.0f}, {42.5f, 4.5f, -21.0f}, {37.0f, 0.75f, -8.0f});
            use(chapelPad);
            room("chapel", {74.75f, 4.0f, 38.75f}, {79.25f, 9.0f, 42.25f}, {75.0f, 6.0f, 42.0f}, {79.0f, 5.0f, 40.0f});
            use(keepPad);
            room("sanctum", {97.0f, 12.0f, 35.0f}, {107.0f, 17.0f, 45.0f}, {98.0f, 14.75f, 44.0f}, {104.5f, 12.5f, 36.5f});
            use(hallPad);
            room("kitchen", {58.75f, 0.5f, 36.75f}, {69.25f, 3.0f, 43.25f}, {63.5f, 2.375f, 37.375f}, {65.5f, 1.0f, 43.0f});
            use(keepPad);
            room("jail", {97.5f, 7.0f, 35.5f}, {106.5f, 9.5f, 41.75f}, {106.0f, 8.75f, 40.5f}, {99.0f, 7.75f, 37.0f});
            use(armoryPad);
            room("armory", {83.0f, 0.0f, 1.5f}, {95.0f, 4.75f, 5.5f}, {94.25f, 2.5f, 5.0f}, {85.0f, 1.0f, 2.5f});
            use(keepPad);
            room("guard-hall", {97.0f, 17.25f, 35.0f}, {107.0f, 22.75f, 45.0f}, {98.0f, 19.5f, 44.25f}, {103.0f, 17.75f, 37.0f});
            room("bedchamber", {96.0f, 23.25f, 34.0f}, {102.0f, 28.75f, 46.0f}, {101.5f, 25.5f, 45.5f}, {97.75f, 24.0f, 35.5f});
            room("queen", {102.25f, 23.25f, 34.0f}, {108.0f, 28.75f, 46.0f}, {102.75f, 25.5f, 41.5f}, {106.5f, 24.0f, 35.0f});
            room("solar", {96.0f, 29.25f, 34.0f}, {108.0f, 33.5f, 46.0f}, {99.0f, 31.75f, 45.5f}, {102.0f, 30.25f, 34.5f});
            use(magePad);
            room("tower-alchemy", {37.75f, 4.0f, 33.75f}, {44.25f, 8.15f, 40.25f}, {39.5f, 6.0f, 39.5f}, {43.5f, 4.75f, 35.0f});
            room("tower-library", {37.75f, 8.4f, 33.75f}, {44.25f, 12.55f, 40.25f}, {39.75f, 10.75f, 39.5f}, {43.5f, 9.25f, 35.5f});
            room("tower-study", {37.75f, 12.8f, 33.75f}, {44.25f, 16.7f, 40.25f}, {39.75f, 14.75f, 39.5f}, {42.5f, 14.0f, 35.5f});
            room("tower-deck", {36.5f, 17.2f, 32.5f}, {45.5f, 21.75f, 41.5f}, {38.5f, 19.25f, 39.25f}, {43.0f, 17.75f, 35.5f});
            // The readable notes (castle-interiors.md "Readable notes") whose room exists.
            const auto readable = [&](const char* id, const char* in, size_t on, glm::vec3 at) {
                use(on);
                if (FindFortRoom(plan, in) != nullptr) plan.readables.push_back({id, P3(at.x, at.y, at.z)});
            };
            readable("kitchen_list", "kitchen", hallPad, {65.5f, 0.5f, 42.75f});
            readable("ysolde_journal", "tower-study", magePad, {43.5f, 12.8f, 39.0f});
            readable("king_letter", "bedchamber", keepPad, {100.5f, 23.25f, 35.0f});
            readable("armory_tally", "armory", armoryPad, {88.0f, 0.0f, 4.5f});
            readable("market_board", "market", marketPad, {65.75f, 0.0f, 18.25f});
            plain();
        }
    }
}
