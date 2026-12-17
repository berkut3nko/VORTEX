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

// Hollowkeep's plan: the market, the weak spots and hidden ways (section 12), the kitchen, the jail and the armory
// (castle-interiors.md). FortPlanner::Plan (Fort.cpp) runs the steps in order.

namespace vortex::voxel::fortplan {

    void FortPlanner::Market() {
        // The market (castle-interiors.md "The market"): 7 stalls in the gate yard, 4 under the yard's back wall and 3 across
        // the street from them, and the market cross between. The ramp from the outer gate and the stair's foot stay clear.
        {
            struct Stall {
                glm::vec2 at;    // the plan point of the counter's middle, on the street's side
                int turn;        // 1: it faces down the hill, 3: up the hill
                uint8_t awning;  // 0: torn (2 posts, no awning)
                int goods;       // 0 bread, 1 fish, 2 casks, 3 pots, 4 cloth, 5 fruit, 6 hooks
            };
            const Stall stalls[] = {{{36.25f, -16.25f}, 1, m.clothOchre, 0},   {{36.25f, -12.75f}, 1, m.clothIndigo, 1}, {{36.25f, -9.25f}, 1, m.clothCrimson, 2},
                                    {{36.25f, -5.75f}, 1, m.clothOchre, 3},    {{39.5f, -6.25f}, 3, m.clothIndigo, 4},   {{39.5f, -2.75f}, 3, m.clothCrimson, 5},
                                    {{40.5f, -23.25f}, 3, 0, 6}};
            for (const Stall& s : stalls) {
                // Each stall in its own metres: x along its counter, z from the street's side to its back.
                use(FortPad{{0.0f, 0.0f}, {2.5f, 1.5f}, {1.25f, 0.0f}, s.at, s.turn, plan.levels[0]});
                constexpr float x0 = 0.0f, x1 = 2.5f, z0 = 0.0f, z1 = 1.5f, front = z0, back = z1, in = 1.0f;
                const float c0 = std::min(front, front + 0.5f * in), c1 = std::max(front, front + 0.5f * in);
                fbox(x0, c0, x1, c1, 0.875f, 1.0f, m.wood);   // the counter's top and its front board
                const float fb0 = z0, fb1 = fb0 + 0.125f;
                fbox(x0 + 0.125f, fb0, x1 - 0.125f, fb1, 0.0f, 0.875f, m.planks);
                // 4 posts: 2.5 m at the front, 2.25 m at the back; a torn stall keeps its 2 front posts only.
                for (const float x : {x0, x1 - 0.125f}) {
                    fbox(x, fb0, x + 0.125f, fb1, 0.0f, 2.5f, m.wood);
                    if (s.awning != 0) fbox(x, std::min(back, back - 0.125f * in), x + 0.125f, std::max(back, back - 0.125f * in), 0.0f, 2.25f, m.wood);
                }
                if (s.awning != 0) {
                    // The awning: stripes 0.5 m wide along x, the stall's colour and ochre (crimson on an ochre stall), in 2
                    // steps from 2.5 at the front to 2.25 at the back.
                    const uint8_t second = s.awning == m.clothOchre ? m.clothCrimson : m.clothOchre;
                    const float mid = 0.5f * (z0 + z1);
                    for (int k = 0; k < 5; ++k) {
                        const float sx = x0 + 0.5f * float(k);
                        const uint8_t id = k % 2 == 0 ? s.awning : second;
                        fbox(sx, std::min(front, mid), sx + 0.5f, std::max(front, mid), 2.375f, 2.5f, id);
                        fbox(sx, std::min(back, mid), sx + 0.5f, std::max(back, mid), 2.25f, 2.375f, id);
                    }
                }
                // The goods on the counter (y 1.0) and behind it.
                const float gz0 = std::min(front + 0.125f * in, front + 0.375f * in), gz1 = std::max(front + 0.125f * in, front + 0.375f * in);
                const float bz0 = std::min(back - 0.75f * in, back - 0.125f * in), bz1 = std::max(back - 0.75f * in, back - 0.125f * in);
                switch (s.goods) {
                case 0:   // loaves and a flour sack
                    for (int k = 0; k < 4; ++k) fbox(x0 + 0.375f + 0.5f * float(k), gz0, x0 + 0.625f + 0.5f * float(k), gz1, 1.0f, 1.125f, m.wood);
                    fbox(x1 - 1.0f, bz0, x1 - 0.375f, bz1, 0.0f, 0.5f, m.thatch);
                    break;
                case 1:   // a tub of water behind the counter, fish on it
                    fbox(x0 + 0.5f, bz0, x0 + 1.25f, bz1, 0.0f, 0.5f, m.wood);
                    fbox(x0 + 0.625f, std::min(bz0 + 0.125f, bz1 - 0.125f), x0 + 1.125f, std::max(bz0 + 0.125f, bz1 - 0.125f), 0.125f, 0.5f, m.water);
                    for (int k = 0; k < 3; ++k) fbox(x0 + 0.5f + 0.625f * float(k), gz0, x0 + 0.875f + 0.625f * float(k), gz0 + 0.125f, 1.0f, 1.125f, m.stone);
                    break;
                case 2:   // small casks on the counter and on the ground
                    for (int k = 0; k < 3; ++k) fbox(x0 + 0.375f + 0.75f * float(k), gz0, x0 + 0.75f + 0.75f * float(k), gz1, 1.0f, 1.375f, m.wood);
                    fbox(x0 + 0.5f, bz0, x0 + 1.25f, bz1, 0.0f, 0.75f, m.wood);
                    break;
                case 3:   // pots
                    for (int k = 0; k < 4; ++k) fbox(x0 + 0.375f + 0.5f * float(k), gz0, x0 + 0.625f + 0.5f * float(k), gz1, 1.0f, 1.25f + 0.125f * float(k % 2), m.brick);
                    break;
                case 4:   // bolts of cloth
                    for (int k = 0; k < 3; ++k) {
                        const uint8_t bolt = k == 0 ? m.clothCrimson : k == 1 ? m.clothOchre : m.clothIndigo;
                        fbox(x0 + 0.375f + 0.5f * float(k), gz0, x0 + 0.875f + 0.5f * float(k), gz1, 1.0f, 1.125f, bolt);   // side by side
                    }
                    break;
                case 5:   // baskets of fruit
                    for (int k = 0; k < 3; ++k) {
                        const float bx = x0 + 0.375f + 0.75f * float(k);
                        fbox(bx, gz0, bx + 0.375f, gz1, 1.0f, 1.125f, m.wood);
                        fbox(bx, gz0, bx + 0.375f, gz1, 1.125f, 1.25f, m.leavesAutumn);
                    }
                    break;
                default:   // the ironmonger's: a bar between the 2 posts with empty hooks
                    fbox(x0, fb0, x1, fb1, 2.0f, 2.125f, m.wood);
                    for (int k = 0; k < 5; ++k) fbox(x0 + 0.375f + 0.375f * float(k), fb0, x0 + 0.5f + 0.375f * float(k), fb1, 1.875f, 2.0f, m.iron);
                    break;
                }
                plan.walkTargets.push_back(P3(0.5f * (x0 + x1), 0.0f, z0 - 0.75f));   // the stall's front
            }
            use(marketPad);
            // The market cross: a round step 1 m across, a granite shaft 0.375 m square to 2.5 m, its arm,
            // and the board on its east side.
            for (int k = 0; k < 8; ++k) {
                const float dz = -0.4375f + 0.125f * float(k), half = std::floor(std::sqrt(0.25f - dz * dz) / vs + 0.5f) * vs;
                fbox(65.25f - half, 18.75f + dz - 0.0625f, 65.25f + half, 18.75f + dz + 0.0625f, 0.0f, 0.25f, m.granite);
            }
            fbox(65.0625f, 18.5625f, 65.4375f, 18.9375f, 0.25f, 2.5f, m.granite);
            fbox(65.0625f, 18.3125f, 65.4375f, 19.1875f, 1.875f, 2.125f, m.granite);
            fbox(65.4375f, 18.5f, 65.5625f, 19.0f, 1.125f, 1.625f, m.wood);
            plain();
        }
        // The middle ward's stores at the foot of the ward walls (castle-siege.md "The castle on its hill"): firewood under a
        // roof, a hay rick and a trough on the fourth terrace, a wood pile on the third.
        {
            // 0.5 m past the batter of the wall over terrace k, for a thing that stands from z0 to z1.
            const auto foot = [&](int k, float z0, float z1) {
                const std::vector<glm::vec2>& e = edges[size_t(k)];
                float x = -1.0e30f;
                for (float z = z0; z <= z1; z += 0.25f)
                    for (size_t j = 0; j + 1 < e.size(); ++j)
                        if (z >= e[j].y && z <= e[j + 1].y) x = std::max(x, e[j].x + (e[j + 1].x - e[j].x) * (z - e[j].y) / (e[j + 1].y - e[j].y));
                return std::ceil(x * 8.0f) * 0.125f + 3.0f;
            };
            const auto logs = [&](float x, float z0, float z1, float floor, int rows) {
                for (int r = 0; r < rows; ++r)
                    for (int k = 0; k < 4; ++k) {
                        const float y = floor + 0.25f * float(r), lx = x + 0.25f * float(k);
                        fbox(lx, z0 + 0.125f * float(k % 2), lx + 0.25f, z1 - 0.125f * float((2 * k) % 3), y, y + 0.25f, (r + k) % 2 == 0 ? m.wood : m.planks);
                    }
            };
            const float y = plan.levels[3];
            const float shed = foot(3, 10.5f, 14.0f);
            for (const float z : {10.5f, 13.875f}) {
                fbox(shed, z, shed + 0.125f, z + 0.125f, y, y + 2.5f, m.wood);
                fbox(shed + 1.875f, z, shed + 2.0f, z + 0.125f, y, y + 2.25f, m.wood);
            }
            fbox(shed - 0.25f, 10.25f, shed + 1.0f, 14.25f, y + 2.5f, y + 2.625f, m.planks);
            fbox(shed + 0.875f, 10.25f, shed + 2.25f, 14.25f, y + 2.25f, y + 2.5f, m.planks);
            logs(shed + 0.125f, 10.75f, 13.75f, y, 5);
            plan.walkTargets.push_back(P3(shed + 3.0f, y, 12.25f));
            const float rick = foot(3, 15.5f, 18.0f);
            fbox(rick, 15.5f, rick + 2.0f, 18.0f, y, y + 1.0f, m.thatch);
            fbox(rick + 0.25f, 15.75f, rick + 1.75f, 17.75f, y + 1.0f, y + 1.5f, m.thatch);
            fbox(rick + 0.625f, 16.125f, rick + 1.375f, 17.375f, y + 1.5f, y + 1.875f, m.thatch);
            const float trough = foot(3, 19.5f, 21.5f);
            fbox(trough, 19.5f, trough + 0.875f, 21.5f, y, y + 0.625f, m.granite);
            fbox(trough + 0.125f, 19.625f, trough + 0.75f, 21.375f, y + 0.25f, y + 0.625f, 0);
            fbox(trough + 0.125f, 19.625f, trough + 0.75f, 21.375f, y + 0.25f, y + 0.5f, m.water);
            logs(foot(2, 8.0f, 11.0f), 8.0f, 11.0f, plan.levels[2], 4);
        }
        mark(FortPart::Interiors);
    }

    void FortPlanner::WeakSpots() {
        // Weak spots and hidden ways (castle-siege.md "Weak spots on walls", "Room list"): the filled-in old gate, the repair
        // patch, the drain, the shored bay over tuff, the latrine chute, the well, the postern. Each way through the curtain
        // is drawn square to a wall on z 0 (its outer side the negative z) and set on its run.
        const std::vector<float>& level = plan.levels;
        // f: the old gate into the second terrace, filled with 1.75 m of brick from the outer face in a granite arch; behind
        // it its old passage is a niche open to the ward. The arch and its infill come out through the batter.
        oldGatePad = {{60.0f, -20.0f}, {76.0f, 4.0f}, {68.0f, 0.0f}, {7.5f, runZ(2, 7.5f)}, 0, level[1]};
        use(oldGatePad);
        fbox(66.0f, -2.25f, 70.0f, 1.25f, -1.5f, 4.5f, m.granite);
        fbox(66.75f, -2.25f, 69.25f, 0.5f, 0.0f, 3.5f, m.brick);
        fbox(66.75f, 0.5f, 69.25f, 1.75f, 0.0f, 3.5f, 0);
        // r: the repair patch in the gate yard's north curtain (brick in its outer face, a gap in its parapet).
        plan.records[runs[1]].patchLo = 8.0f;
        plan.records[runs[1]].patchHi = 13.5f;
        for (const int k : {1, 4, 8, 10}) plan.records[runs[size_t(k)]].trim |= FortTrim_Ivy;   // the old faces
        // g: the drain: an iron grate in a granite frame in the curtain's foot over the land outside, a crawl in through the
        // wall to an oak bulkhead and a room under the second terrace, a spiral up to its floor.
        {
            constexpr float kX = 11.5f;
            use(FortPad{{98.0f, -20.0f}, {110.0f, 8.0f}, {104.0f, 0.0f}, {kX, runZ(2, kX)}, 0, level[1]});
            const float outside = std::ceil((ground(P(104.0f, -3.0f)) - Y(0.0f)) * 4.0f) * 0.25f + 0.25f;
            const float mouth = std::clamp(outside, -6.0f, -1.0f), floor = std::min(mouth + 0.25f, -3.75f);
            const size_t crawl = tunnel({104.0f, -2.75f}, {104.0f, 2.5f}, mouth, floor, 0.5f, 1.0f);
            plan.records[crawl].grateTo = 0.25f;
            plan.records[crawl].bulkheadAt = 4.75f;
            const size_t room = tunnel({104.0f, 2.5f}, {104.0f, 7.0f}, floor, floor, 2.0f, 2.5f);
            plan.records[room].caps = 3;
            // Out into the ward, away from the curtain. A body (0.6 m wide) walks round the stair on every side.
            spiral({104.0f, 5.0f}, floor, 0.0f, 2.5f, {0.0f, 1.0f});
            plan.culvert = true;
            plan.culvertMouth = P(104.0f, -2.5f);
            plan.culvertFloor = Y(mouth);
            plan.culvertExit = P(104.0f, 5.0f);
            plan.culvertExitHeight = Y(0.0f);
            plan.walkTargets.push_back(P3(105.5f, floor, 3.25f));   // beside the spiral
        }
        // m: the shored bay (x 39-41) under the middle ward: a joint either side through the whole wall, a cellar
        // under it in a band of tuff behind the wall's outer skin, the bay standing on 2 wood props. Cutting both lets it
        // fall (castle-siege.md R4).
        minePad = {{30.0f, -24.0f}, {50.0f, 12.0f}, {40.0f, 0.0f}, {-20.0f, runZ(3, -20.0f)}, 0, level[3]};
        use(minePad);
        fbox(36.0f, -1.75f, 44.0f, 1.5f, -7.0f, -2.0f, m.tuff);
        fbox(38.0f, -2.25f, 42.0f, -1.0f, -7.0f, -0.625f, m.granite);   // the skin, where the batter ends above the land
        fbox(39.0f, -2.25f, 41.0f, -1.0f, -4.0f, -1.75f, m.ashlar);     // mended with softer stone: the mine goes in here
        fbox(39.0f, -1.0f, 41.0f, 1.5f, -4.0f, -0.5f, 0);
        fbox(39.0f, -3.25f, 41.0f, -1.0f, -0.625f, -0.5f, 0);
        // The joints step 1 voxel outward and back each metre, as courses do: a straight one is a slot through the curtain
        // with a man's height of air. The bay still slides down past the wall.
        for (int k = 0; k < 13; ++k) {
            const float y0 = -0.625f + float(k), y1 = std::min(y0 + 1.0f, 12.0f), out = (k & 1) != 0 ? 0.125f : 0.0f;
            fbox(38.875f - out, -3.25f, 39.0f - out, 1.5f, y0, y1, 0);
            fbox(41.0f + out, -3.25f, 41.125f + out, 1.5f, y0, y1, 0);
        }
        fbox(39.0f, 1.25f, 41.0f, 1.5f, -0.5f, 0.0f, 0);
        for (const float x : {39.5f, 40.5f}) fbox(x - 0.1875f, -0.1875f, x + 0.1875f, 0.1875f, -4.0f, -0.5f, m.wood);
        plan.shoredBay = P3(40.0f, -1.0f, 0.0f);   // the props' tops: a blast there floods the whole bay (12 m up)
        // l: the latrine: a niche in the upper ward's wall behind the hall, a plank seat over a 1 m shaft down through the
        // wall and out of its foot over the middle ward.
        use(hallPad);
        fbox(59.5f, 46.0f, 60.5f, 48.0f, 4.0f, 6.25f, 0);
        fbox(59.5f, 47.0f, 60.5f, 48.0f, -2.0f, 3.75f, 0);
        fbox(59.5f, 48.0f, 60.5f, 50.25f, -2.0f, -0.75f, 0);
        fbox(59.5f, 47.0f, 60.5f, 48.0f, 3.75f, 4.0f, m.planks);
        plan.chuteSeat = P3(60.0f, 3.75f, 47.5f);
        // w: the well: a ring 0.9 m high and a round shaft of 1.5 m down to -24 m, water in its last 2 m.
        fbox(48.75f, 38.75f, 51.25f, 41.25f, 3.0f, 4.9f, m.ashlar);
        for (const float top : {4.9f, -22.0f}) {
            const uint8_t id = top > 0.0f ? uint8_t(0) : m.water;
            fbox(49.25f, 39.5f, 50.75f, 40.5f, -24.0f, top, id);
            fbox(49.5f, 39.25f, 50.5f, 40.75f, -24.0f, top, id);
        }
        // P: the postern, a door 1 x 2.25 m out of the middle ward's lower terrace, with steps down to the land.
        constexpr float kPostern = -1.0f;
        posternPad = {{100.0f, 18.0f}, {124.0f, 30.0f}, {112.0f, 24.0f}, {kPostern, runZ(9, kPostern)}, 1, level[2]};
        use(posternPad);
        float step = 0.0f;
        fbox(113.0f, 23.25f, 114.75f, 24.75f, -1.5f, 0.0f, m.ashlar);
        for (float x = 114.75f; x < 121.0f && step - 0.25f > ground(P(x + 0.25f, 24.0f)) - Y(0.0f); x += 0.375f) {
            step -= 0.25f;
            fbox(x, 23.25f, x + 0.375f, 24.75f, std::min(step - 1.0f, ground(P(x + 0.25f, 24.0f)) - Y(0.0f) - 0.5f), step, m.ashlar);
        }
        fbox(110.5f, 23.5f, 114.75f, 24.5f, 0.0f, 2.25f, 0);
        plan.closed.push_back(box3({110.5f, 0.0f, 23.5f}, {113.5f, 2.25f, 24.5f}));
        leaf("postern", {111.0f, 0.0f, 23.5f}, {111.0f, 0.0f, 24.5f}, 2.25f, {109.0f, 0.0f, 24.0f});
        bar({109.75f, 0.0f, 23.25f});
        plain();
        mark(FortPart::WeakSpots);
    }

    void FortPlanner::Undercroft() {
        // The undercroft (6 x 4 m) and the cistern (3.5 x 3 m with a pool) in the rock under the sanctum, a spiral down from
        // the sanctum inside its 3 m shell.
        use(keepPad);
        fbox(96.5f, 43.0f, 102.5f, 47.0f, 7.0f, 10.5f, 0);
        fbox(102.5f, 43.0f, 106.0f, 46.5f, 7.0f, 10.0f, 0);
        fbox(104.5f, 43.0f, 106.0f, 44.5f, 6.5f, 7.0f, 0);
        fbox(104.5f, 43.0f, 106.0f, 44.5f, 6.5f, 6.875f, m.water);
        spiral({98.5f, 43.5f}, 7.0f, 12.0f, 3.5f, {0.70710678f, -0.70710678f});
        plan.walkTargets.push_back(P3(99.0f, 7.0f, 45.5f));
        plain();
        mark(FortPart::WeakSpots);
    }

    void FortPlanner::SecretStair() {
        // The secret way (castle-siege.md R5): from the cistern a spiral down inside the keep's foot, then a tunnel 1 m wide
        // and 2.25 m high along the hill under the keep, the armory's terrace and the curtain to the south slope, where a
        // tuff plug closes it at the last place the hill covers it.
        const FortPad& keep = plan.pads[keepPad];
        const glm::vec2 at = FortPadPoint(keep, {108.0f, 45.25f});
        const float cistern = keep.lift + 7.0f, floor = plan.levels[4] - 6.5f;
        // Whole turns and a step: the lowest step faces the tunnel as the highest faces the cistern.
        const float foot = cistern - 0.25f - 3.0f * std::max(1.0f, std::floor((cistern - 0.25f - floor) / 3.0f));
        spiral(at, foot, cistern, 2.5f, {0.0f, 1.0f});
        fbox(at.x - 0.5f, at.y + 1.0f, at.x + 0.5f, at.y + 2.25f, cistern, cistern + 2.25f, 0);
        constexpr float kTurnZ = 42.0f;   // plan z of the tunnel's turn, outside the curtain
        const glm::vec2 turn(at.x, kTurnZ);
        // Where the hill still covers the lining from side to side.
        const auto cover = [&](float x) {
            float low = 1.0e30f;
            for (float z = kTurnZ - 1.25f; z <= kTurnZ + 1.25f; z += 0.5f) low = std::min(low, ground(P(x, z)) - H0);
            return low - floor;
        };
        float mouth = turn.x + 3.0f;
        while (mouth < turn.x + 20.0f && cover(mouth + 0.25f) > 3.0f) mouth += 0.25f;
        const float start = at.y + 1.125f;
        tunnel({at.x, start}, turn, foot, floor, 0.5f, 2.25f);
        tunnel(turn, {mouth, kTurnZ}, floor, floor, 0.5f, 2.25f);
        // The turn, 0.25 m on along both legs: the second leg's lining narrowed the first leg's end.
        fbox(turn.x - 0.5f, kTurnZ - 0.75f, turn.x + 0.75f, kTurnZ + 0.5f, floor, floor + 2.5f, 0);
        fbox(mouth - 1.5f, kTurnZ - 0.5f, mouth, kTurnZ + 0.5f, floor, floor + 2.25f, m.tuff);
        // A torch at the turn and one in a niche of the long leg: a blast or a spell puts them out.
        tunnelTorches.push_back({turn.x, kTurnZ + 0.5f, floor, {0.0f, -1.0f}});
        const float lit = at.y + 6.0f, litFloor = foot + (floor - foot) * (lit - start) / (kTurnZ - start);
        fbox(at.x - 0.75f, lit - 0.25f, at.x - 0.5f, lit + 0.25f, litFloor + 1.0f, litFloor + 2.125f, 0);
        tunnelTorches.push_back({at.x - 0.75f, lit, litFloor, {1.0f, 0.0f}});
        // The cleft: level out from the plug until the land falls under its floor, then steps of 0.25 m down to the land.
        float x = mouth, y = floor;
        const auto cleft = [&](float to) {
            fbox(x, kTurnZ - 0.75f, to, kTurnZ + 0.75f, y - 1.0f, y, m.basalt);
            fbox(x, kTurnZ - 0.75f, to, kTurnZ + 0.75f, y, std::max(y + 2.5f, ground(P(0.5f * (x + to), kTurnZ)) - H0 + 0.5f), 0);
            x = to;
        };
        cleft(mouth + 1.0f);
        for (int k = 0; k < 64 && ground(P(x + 0.125f, kTurnZ)) - H0 > y; ++k) cleft(x + 0.25f);
        for (int k = 0; k < 48 && y - 0.25f > ground(P(x + 0.125f, kTurnZ)) - H0; ++k) {
            y -= 0.25f;
            cleft(x + 0.25f);
        }
        plan.tunnelMouth = P3(mouth, floor, kTurnZ);
        plan.cleftTop = P3(x - 0.125f, y, kTurnZ);   // on the last step
        tunnelWay = {P3(turn.x, floor, kTurnZ - 1.5f), P3(at.x, foot, start + 1.0f)};
        plan.walkTargets.push_back(tunnelWay.front());
        mark(FortPart::Tunnel);
    }

    void FortPlanner::Cistern() {
        // The cistern (castle-siege.md "The flooded cave way"): a wellhouse on the upper ward's terrace, a spiral down through
        // the rock, and a hall with a pool whose far wall broke into a cave. Its door is barred on the stair's side.
        constexpr float x = -15.0f, z = 20.5f, kTurns = 8.0f;
        const float yard = plan.levels[4], floor = yard + 0.5f, foot = floor - 0.25f - 3.0f * kTurns;
        fbox(x - 2.0f, z - 2.0f, x + 2.0f, z + 3.0f, yard - 0.5f, floor, m.granite);
        fbox(x - 2.0f, z - 2.0f, x + 2.0f, z + 3.0f, floor, floor + 2.5f, m.ashlar);
        fbox(x - 1.5f, z - 1.5f, x + 1.5f, z + 2.5f, floor, floor + 2.5f, 0);
        fbox(x - 0.5f, z + 2.5f, x + 0.5f, z + 3.0f, floor, floor + 2.25f, 0);
        fbox(x - 1.0f, z + 3.0f, x + 1.0f, z + 3.5f, yard - 0.5f, yard + 0.25f, m.granite);
        plan.records.push_back(FortGableRecord(P(x, z + 0.5f), Dir(0.0f, 1.0f), 2.25f, 2.5f, Y(floor + 2.5f), 1.0f, m.slate, 5.0f, vs));

        // The lobby at the stair's foot, the door, the hall.
        fbox(x - 1.25f, z + 1.25f, x + 1.25f, z + 5.0f, foot - 0.5f, foot + 2.75f, m.ashlar);
        plan.records.back().trim |= FortTrim_Rooted;
        spiral({x, z}, foot, floor, 2.5f, {0.0f, 1.0f});
        fbox(x - 0.5f, z + 1.0f, x + 0.5f, z + 1.75f, foot, foot + 2.25f, 0);
        fbox(x - 1.0f, z + 1.75f, x + 1.0f, z + 4.5f, foot, foot + 2.5f, 0);
        fbox(x - 4.25f, z + 4.75f, x + 4.25f, z + 13.25f, foot - 3.75f, foot + 4.25f, m.ashlar);
        plan.records.back().trim |= FortTrim_Rooted;
        fbox(x - 4.0f, z + 5.0f, x + 4.0f, z + 13.0f, foot, foot + 4.0f, 0);
        fbox(x - 4.0f, z + 8.0f, x + 4.0f, z + 13.0f, foot - 3.5f, foot, 0);
        fbox(x - 4.0f, z + 8.0f, x + 4.0f, z + 13.0f, foot - 3.5f, foot - 0.5f, m.water);
        fbox(x - 1.0f, z + 8.0f, x + 1.0f, z + 8.75f, foot - 3.5f, foot - 0.75f, m.ashlar);   // the step into the pool
        for (const float s : {-2.25f, 2.25f}) fbox(x + s - 0.375f, z + 10.125f, x + s + 0.375f, z + 10.875f, foot - 3.5f, foot + 3.5f, m.granite);
        fbox(x - 4.0f, z + 10.125f, x + 4.0f, z + 10.875f, foot + 3.5f, foot + 4.0f, m.granite);
        fbox(x - 0.5f, z + 4.5f, x + 0.5f, z + 5.0f, foot, foot + 2.25f, 0);
        plan.closed.push_back(box3({x - 0.5f, foot, z + 4.5f}, {x + 0.5f, foot + 2.25f, z + 5.0f}));
        leaf("cistern door", {x - 0.5f, foot, z + 4.75f}, {x + 0.5f, foot, z + 4.75f}, 2.25f, {x, foot, z + 3.0f});
        bar({x + 0.75f, foot, z + 3.5f});
        tunnelTorches.push_back({x - 1.0f, z + 2.5f, foot, {1.0f, 0.0f}});
        plan.walkTargets.push_back(P3(x, foot, z + 6.5f));
        plan.below.push_back(P3(x, foot, z + 6.5f));
        plan.caveMouth = P3(x, foot, z + 13.0f);
        mark(FortPart::Tunnel);
    }

    void FortPlanner::Kitchen() {
        // The kitchen (castle-interiors.md "The kitchen"): a room cut into the rock under the hall, lined with warm ashlar,
        // its ceiling the hall's floor slab (3.0-4.0). The service spiral comes down from the hall in its south-west corner
        // behind an ashlar partition; the partition's door has its bar on the spiral's side. The well passage runs west to
        // a grated window into the well's shaft; the slop drain runs south and west to the latrine's shaft.
        {
            use(hallPad);
            fbox(58.5f, 36.5f, 69.5f, 43.5f, 0.25f, 3.0f, m.ashlarWarm);
            fbox(58.75f, 36.75f, 69.25f, 43.25f, 0.5f, 3.0f, 0);
            for (const float x : {62.875f, 66.375f}) fbox(x - 0.375f, 39.625f, x + 0.375f, 40.375f, 0.5f, 3.0f, m.ashlar);   // the pillars
            // The spiral's partition and its door (1 m wide, 2 m high).
            fbox(61.75f, 40.5f, 62.0f, 43.25f, 0.5f, 3.0f, m.ashlar);
            fbox(58.75f, 40.5f, 61.75f, 40.75f, 0.5f, 3.0f, m.ashlar);
            fbox(61.75f, 41.25f, 62.0f, 42.25f, 0.5f, 2.5f, 0);
            {
                FortOpening door;
                door.at = P(61.875f, 41.75f);
                door.across = Dir(0.0f, 1.0f);
                door.half = 0.5f;
                door.depth = 0.125f;
                door.sill = Y(0.5f);
                door.head = Y(2.5f);
                door.record = int(plan.records.size()) - 1;
                plan.openings.push_back(door);
            }
            spiral({60.0f, 42.25f}, 0.5f, 4.0f, 2.5f, {1.0f, 0.0f});   // its top step faces the hall's floor, east
            // The hearth under the hall's fireplace: a recess in the south wall with a soot back, a dark hearth stone,
            // embers, an iron spit on 2 fire dogs and an iron cauldron with a lip.
            fbox(64.0f, 43.25f, 67.0f, 44.0f, 0.25f, 3.0f, m.soot);
            fbox(64.25f, 43.25f, 66.75f, 43.75f, 0.5f, 1.75f, 0);
            fbox(64.25f, 42.75f, 66.75f, 43.75f, 0.375f, 0.5f, m.ashlarDark);
            fbox(64.625f, 43.25f, 65.125f, 43.625f, 0.5f, 0.625f, m.torch);
            for (const float x : {64.25f, 65.375f}) fbox(x, 43.375f, x + 0.125f, 43.5f, 0.5f, 1.0f, m.iron);
            fbox(64.25f, 43.375f, 65.5f, 43.5f, 1.0f, 1.125f, m.iron);
            fbox(65.75f, 42.625f, 66.5f, 43.375f, 0.5f, 1.25f, m.iron);
            fbox(65.625f, 42.5f, 66.625f, 43.5f, 1.125f, 1.25f, m.iron);
            fbox(65.875f, 42.75f, 66.375f, 43.25f, 0.625f, 1.25f, 0);
            // The oven: a brick dome of 1.5 x 1.5 x 1.25 m, its mouth to the north.
            fbox(67.5f, 41.5f, 69.0f, 43.0f, 0.5f, 1.25f, m.brick);
            fbox(67.625f, 41.625f, 68.875f, 42.875f, 1.25f, 1.5f, m.brick);
            fbox(67.875f, 41.875f, 68.625f, 42.625f, 1.5f, 1.75f, m.brick);
            fbox(67.75f, 41.75f, 68.75f, 42.75f, 0.625f, 1.25f, 0);
            fbox(68.0f, 41.5f, 68.5f, 41.75f, 0.625f, 1.125f, 0);
            // The larder behind a plank partition with a 1 m gap: shelves on its north and east walls, 3 casks, sacks, hams
            // and cheeses on the shelves.
            fbox(66.75f, 36.75f, 66.875f, 39.875f, 0.5f, 3.0f, m.planks);
            fbox(66.75f, 39.75f, 67.5f, 39.875f, 0.5f, 3.0f, m.planks);
            fbox(68.5f, 39.75f, 69.25f, 39.875f, 0.5f, 3.0f, m.planks);
            for (const float y : {1.25f, 2.0f}) {
                fbox(66.875f, 36.75f, 69.25f, 37.125f, y - 0.125f, y, m.planks);
                fbox(68.875f, 37.125f, 69.25f, 39.75f, y - 0.125f, y, m.planks);
            }
            for (int k = 0; k < 3; ++k) fbox(66.875f, 37.375f + 0.75f * float(k), 67.5f, 37.875f + 0.75f * float(k), 0.5f, 1.25f, m.wood);   // the casks
            fbox(68.25f, 37.25f, 68.75f, 37.75f, 0.5f, 1.0f, m.thatch);   // sacks
            fbox(68.375f, 38.25f, 68.875f, 38.75f, 0.5f, 1.0f, m.thatch);
            for (int k = 0; k < 4; ++k) {
                const float x = 67.25f + 0.5f * float(k);
                fbox(x, 36.875f, x + 0.125f, 37.0f, 1.25f, 1.375f, k % 2 == 0 ? m.wood : m.sand);   // hams and cheeses
                fbox(69.0f, 37.5f + 0.5f * float(k), 69.125f, 37.625f + 0.5f * float(k), 2.0f, 2.125f, k % 2 == 0 ? m.sand : m.wood);
            }
            // The work table at 0.9 on 4 legs, a chopping block, shelves on the north wall.
            fbox(62.0f, 38.25f, 64.5f, 39.0f, 0.775f, 0.9f, m.planks);
            for (const float x : {62.0f, 64.375f})
                for (const float z : {38.25f, 38.875f}) fbox(x, z, x + 0.125f, z + 0.125f, 0.5f, 0.775f, m.wood);
            fbox(64.875f, 38.375f, 65.375f, 38.875f, 0.5f, 1.25f, m.wood);
            for (const float y : {1.5f, 2.25f}) fbox(59.0f, 36.75f, 62.0f, 37.125f, y - 0.125f, y, m.planks);
            // The well passage: 1 m wide, 2 m of head room, lined with ashlar, west to an end wall whose window (sill 0.75 m
            // over the floor) opens into the well's shaft behind 2 iron bars that leave 3 gaps of 0.25 m; a windlass over
            // the window.
            fbox(50.75f, 39.25f, 58.75f, 40.75f, 0.25f, 2.75f, m.ashlar);
            fbox(51.0f, 39.5f, 58.75f, 40.5f, 0.5f, 2.5f, 0);
            fbox(50.75f, 39.5f, 51.0f, 40.5f, 1.25f, 2.25f, 0);
            for (const float z : {39.75f, 40.125f}) fbox(50.75f, z, 50.875f, z + 0.125f, 1.25f, 2.25f, m.iron);
            for (const float z : {39.5f, 40.375f}) fbox(51.0f, z, 51.125f, z + 0.125f, 0.5f, 2.375f, m.wood);
            fbox(51.0f, 39.5f, 51.125f, 40.5f, 2.25f, 2.375f, m.wood);
            // The slop drain (weak spot R6b): a 0.25 m duct from the kitchen's floor south through the wall, then west to
            // the latrine chute's shaft.
            fbox(63.25f, 43.25f, 63.5f, 47.5f, 0.5f, 0.75f, 0);
            fbox(60.5f, 47.25f, 63.5f, 47.5f, 0.5f, 0.75f, 0);
            leaf("kitchen door", {61.875f, 0.5f, 41.25f}, {61.875f, 0.5f, 42.25f}, 2.0f, {61.0f, 0.5f, 41.75f});   // barred from the spiral's side
            bar({61.5f, 0.5f, 42.625f});
            plan.walkTargets.push_back(P3(63.0f, 0.5f, 40.5f));   // the kitchen
            plan.walkTargets.push_back(P3(68.0f, 0.5f, 38.0f));   // the larder
            plan.walkTargets.push_back(P3(51.5f, 0.5f, 40.0f));   // the window in the well passage
            plain();
        }
        mark(FortPart::Interiors);
    }

    void FortPlanner::Jail() {
        // Letters carved 1 voxel deep into a face (castle-interiors.md "Data"): a line from `start` (plan x, z, on the face)
        // reading along `dir` (plan), its top at `top`; the face's layer lies on the right of `dir`, (dir.y, -dir.x).
        const auto carveLine = [&](const char* text, glm::vec2 start, glm::vec2 dir, float top, uint8_t id) {
            const int columns = int(std::string_view(text).size()) * kFortGlyphAdvance - 1;
            const glm::vec2 right(dir.y, -dir.x);
            FortRecord r;
            r.shape = FortShape::Carve;
            r.id = id;
            r.a = glm::round(P(start.x, start.y) / vs) * vs;
            r.b = Dir(dir.x, dir.y);
            r.hi = std::round(Y(top) / vs) * vs;
            r.text = uint8_t(plan.texts.size());
            plan.texts.emplace_back(text);
            const glm::vec2 c0 = start - dir * vs - right * vs, c1 = start + dir * (float(columns + 1) * vs) + right * (2.0f * vs);
            const glm::vec2 lo = glm::min(P(c0.x, c0.y), P(c1.x, c1.y)), hi = glm::max(P(c0.x, c0.y), P(c1.x, c1.y));
            r.min = glm::ivec3(C(lo.x), C(r.hi) - kFortGlyphHeight - 1, C(lo.y));
            r.max = glm::ivec3(C(hi.x), C(r.hi) + 1, C(hi.y));
            plan.records.push_back(r);
        };
        // The jail (castle-interiors.md "The jail"): a cell block cut into the rock under the keep, from the
        // undercroft by a passage. 4 cells north of a row of iron bars (cell 2's gate stands open), the guard room and the
        // corridor south of them; Wick's cell holds his pallet, his bucket, his tally marks, his name and his dig niche.
        {
            use(keepPad);
            fbox(97.5f, 35.5f, 101.0f, 39.0f, 7.0f, 9.5f, 0);    // the lord's cell (Wick's)
            fbox(101.25f, 35.5f, 103.0f, 39.0f, 7.0f, 9.5f, 0);  // cell 2
            fbox(103.25f, 35.5f, 104.75f, 39.0f, 7.0f, 9.5f, 0); // cell 3
            fbox(105.0f, 35.5f, 106.5f, 39.0f, 7.0f, 9.5f, 0);   // cell 4
            fbox(97.5f, 39.0f, 106.5f, 39.25f, 7.0f, 9.5f, 0);   // the bars' row
            fbox(97.5f, 39.25f, 101.0f, 41.75f, 7.0f, 9.5f, 0);  // the guard room
            fbox(101.0f, 39.25f, 106.5f, 41.0f, 7.0f, 9.5f, 0);  // the corridor
            fbox(100.0f, 41.75f, 101.0f, 43.0f, 7.0f, 9.25f, 0); // the passage from the undercroft
            // The bars: an iron row along z 39.0-39.125 with a slot of 1 voxel every 0.25 m under its top rail, so 1 voxel
            // bars stand 0.25 m apart; cell 2's gate stands open (0.75 m).
            fbox(97.5f, 39.0f, 106.5f, 39.125f, 7.0f, 9.5f, m.iron);
            for (int k = 0; k < 36; ++k) {
                const float x = 97.625f + 0.25f * float(k);
                fbox(x, 39.0f, x + 0.125f, 39.125f, 7.0f, 9.375f, 0);
            }
            fbox(101.75f, 39.0f, 102.5f, 39.125f, 7.0f, 9.5f, 0);
            // Wick's cell: a straw pallet, a bucket, a dig niche 1 m deep in the north wall at x 99.
            fbox(97.75f, 35.75f, 98.75f, 37.25f, 7.0f, 7.25f, m.thatch);
            fbox(100.3125f, 35.8125f, 100.6875f, 36.1875f, 7.0f, 7.375f, m.wood);
            fbox(100.4375f, 35.9375f, 100.5625f, 36.0625f, 7.125f, 7.375f, 0);
            fbox(98.5f, 34.5f, 99.5f, 35.5f, 7.0f, 8.5f, 0);
            // His tally marks in groups of 5 (cut 1 voxel deep): 4 rows on the east wall, beside the niche on the north wall,
            // and a row over his name on the west wall; "WICK" carved at 8.5.
            for (int row = 0; row < 4; ++row) {
                const float top = 9.25f - 0.5f * float(row);
                carveLine("||!||!", {101.0f, 35.75f}, {0.0f, 1.0f}, top, 0);
                carveLine("||", {97.625f, 35.5f}, {1.0f, 0.0f}, top, 0);
                carveLine("||!", {99.625f, 35.5f}, {1.0f, 0.0f}, top, 0);
            }
            carveLine("||!||!", {97.5f, 38.75f}, {0.0f, -1.0f}, 9.25f, 0);
            carveLine("WICK", {97.5f, 38.375f}, {0.0f, -1.0f}, 8.5f, 0);
            // Cells 3 and 4: chains on their north walls.
            for (const float x : {103.75f, 104.125f, 105.5f, 105.875f}) fbox(x, 35.5f, x + 0.125f, 35.625f, 7.75f, 9.0f, m.iron);
            // The guard room: a table and 2 stools, a key board with empty iron pegs on the west wall, a weapon rack with
            // 2 spears on the south wall.
            fbox(98.0f, 39.75f, 99.25f, 40.5f, 7.625f, 7.75f, m.planks);
            for (const float x : {98.0f, 99.125f})
                for (const float z : {39.75f, 40.375f}) fbox(x, z, x + 0.125f, z + 0.125f, 7.0f, 7.625f, m.wood);
            fbox(99.1875f, 40.8125f, 99.5625f, 41.1875f, 7.0f, 7.5f, m.wood);
            fbox(99.4375f, 39.9375f, 99.8125f, 40.3125f, 7.0f, 7.5f, m.wood);
            fbox(97.5f, 39.75f, 97.625f, 40.75f, 7.875f, 8.625f, m.wood);
            for (const float z : {39.875f, 40.25f, 40.625f}) fbox(97.625f, z, 97.75f, z + 0.125f, 8.25f, 8.375f, m.iron);
            for (const float y : {7.5f, 8.5f}) fbox(97.75f, 41.625f, 99.0f, 41.75f, y, y + 0.125f, m.wood);
            for (const float x : {97.75f, 98.875f}) fbox(x, 41.5f, x + 0.125f, 41.75f, 7.0f, 8.75f, m.wood);
            for (const float x : {98.125f, 98.5f}) {
                fbox(x, 41.5f, x + 0.125f, 41.625f, 7.0f, 8.875f, m.wood);
                fbox(x, 41.5f, x + 0.125f, 41.625f, 8.875f, 9.125f, m.iron);
            }
            plan.walkTargets.push_back(P3(99.0f, 7.0f, 40.5f));      // the guard room
            plan.walkTargets.push_back(P3(106.0f, 7.0f, 40.0f));     // the corridor's end
            plan.walkTargets.push_back(P3(102.125f, 7.0f, 37.0f));   // cell 2, through its open gate
            plain();
        }
        mark(FortPart::Interiors);
    }

    void FortPlanner::Armory() {
        // The armory (castle-interiors.md "The armory"): the lean-to under the shield wall keeps its kit (walls, roof, posts) with a hearth
        // and one storey. Its forge corner in the west end has embers on the hearth, an anvil, a quench tub and a
        // grindstone; spear racks on the back wall, 2 armour stands and 6 shields on the east wall.
        {
            use(armoryPad);
            fbox(83.5f, 2.375f, 84.0f, 2.75f, 0.75f, 0.875f, m.torch);   // the embers in front of the hood
            fbox(85.375f, 2.375f, 85.625f, 2.625f, 0.0f, 0.5f, m.wood);  // the anvil on its block
            fbox(85.25f, 2.375f, 85.75f, 2.625f, 0.5f, 0.75f, m.iron);
            fbox(84.75f, 3.25f, 85.5f, 4.0f, 0.0f, 0.625f, m.wood);      // the quench tub
            fbox(84.875f, 3.375f, 85.375f, 3.875f, 0.125f, 0.5f, m.water);
            for (const float x : {83.0f, 83.875f}) fbox(x, 4.5f, x + 0.125f, 4.625f, 0.0f, 0.75f, m.wood);   // the grindstone's frame
            fbox(83.125f, 4.5f, 83.875f, 4.625f, 0.125f, 0.875f, m.stone);
            // The spear racks: 2 oak rails at 0.5 and 1.75, 3 spears, the rest empty iron pegs.
            for (const float y : {0.5f, 1.75f}) fbox(87.5f, 1.5f, 93.5f, 1.625f, y, y + 0.125f, m.wood);
            for (const float x : {87.5f, 93.375f}) fbox(x, 1.5f, x + 0.125f, 1.625f, 0.0f, 2.0f, m.wood);
            for (const float x : {88.0f, 88.5f, 89.0f}) {
                fbox(x, 1.625f, x + 0.125f, 1.75f, 0.0f, 2.5f, m.wood);
                fbox(x, 1.625f, x + 0.125f, 1.75f, 2.5f, 2.75f, m.iron);
            }
            for (int k = 0; k < 7; ++k) fbox(90.0f + 0.5f * float(k), 1.625f, 90.125f + 0.5f * float(k), 1.75f, 1.75f, 1.875f, m.iron);
            // 2 armour stands: an iron torso 0.5 x 0.75 m on an oak post.
            for (const float x : {91.0f, 93.0f}) {
                fbox(x - 0.125f, 3.875f, x + 0.125f, 4.125f, 0.0f, 1.0f, m.wood);
                fbox(x - 0.25f, 3.875f, x + 0.25f, 4.125f, 1.0f, 1.75f, m.iron);
            }
            // 6 round shields of 0.5 m on the east wall's inner face, in 2 rows of 3.
            for (const float y : {1.25f, 2.25f})
                for (const float z : {2.0f, 3.0f, 4.0f}) {
                    fbox(94.875f, z + 0.125f, 95.0f, z + 0.375f, y, y + 0.5f, m.oakIron);
                    fbox(94.875f, z, 95.0f, z + 0.5f, y + 0.125f, y + 0.375f, m.oakIron);
                }
            plan.walkTargets.push_back(P3(89.0f, 0.0f, 4.0f));   // the armory
            plain();
        }
        mark(FortPart::Interiors);
    }
}
