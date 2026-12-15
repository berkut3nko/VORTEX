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

// Hollowkeep's plan, sections 1-4 (engine/docs/design/fortress.md, castle-siege.md): the frame, the terrain, the walls
// and the blocks. FortPlanner::Plan (Fort.cpp) runs the steps in order.

namespace vortex::voxel::fortplan {

    void FortPlanner::Frame() {
        // 1. The frame (castle-siege.md "Plan (top view)", "The castle on its hill"): plan metres, x east and z south,
        // design heights over the outer ward's floor. The castle stands on the hill in terraces, one level pad per ward
        // (the barbican, the outer ward, the core, the Horn, the keep's rock): each ward's level is its land's middle
        // height, kept in order up to the keep (Terraces). Of the 4 turns from the gate's axis and the keep's places up to
        // 8 m from the site's summit (the bake graded and cleared the ground there), the plan takes the one that moves the least ground, banks the least hill against
        // its walls (a cut outside a wall is a ditch to dig) and keeps the ring road and the camp in the open.
        {
            const glm::vec2 gate = LandSiteGateAxis(site);
            float bestCost = 1.0e30f;
            for (int turn = 0; turn < 4; ++turn)
                for (float ox = -8.0f; ox <= 8.0f; ox += 4.0f)
                    for (float oz = -8.0f; oz <= 8.0f; oz += 4.0f) {
                        glm::vec2 east = -gate;
                        for (int k = 0; k < turn; ++k) east = glm::vec2(-east.y, east.x);
                        const glm::vec2 south(-east.y, east.x);
                        const glm::vec2 keepAt = summit + glm::vec2(ox, oz);
                        const auto at = [&](float x, float z) { return natural(keepAt + east * (x - kKeepX) + south * (z - kKeepZ)); };
                        const auto moved = [](float o) { return o > 0.0f ? 2.0f * o : -o; };
                        std::array<std::vector<float>, kFortWards> ward;
                        for (float fz = -2.0f; fz <= 53.0f; fz += 4.0f)
                            for (float fx = -2.0f; fx <= 115.0f; fx += 4.0f) {
                                const int w = FortWardAt(fx, fz);
                                if (w >= 0) ward[size_t(w)].push_back(at(fx, fz));
                            }
                        float forced = 0.0f;
                        const std::array<float, kFortWards> level = FortTerraces(ward, &forced);
                        const float base = level[size_t(kFortWardOuter)];
                        // A ward the order lifts or sinks off its land: the keep is not on top of the hill.
                        float cost = 400.0f * forced;
                        for (int w = 0; w < kFortWards; ++w)
                            for (const float g : ward[size_t(w)]) cost += moved(g - level[size_t(w)]);
                        // The land round the outline (2-10 m out): what stands over the ward inside it is a ditch to dig.
                        for (float out = 2.0f; out <= 10.0f; out += 4.0f) {
                            for (float fx = -2.0f - out; fx <= 117.0f + out; fx += 4.0f)
                                for (const float fz : {-2.5f - out, 53.0f + out}) {
                                    const int w = FortWardAt(std::clamp(fx, -2.0f, 115.0f), std::clamp(fz, -2.0f, 53.0f));
                                    cost += 2.0f * std::max(0.0f, at(fx, fz) - (w < 0 ? base : level[size_t(w)]));
                                }
                            for (float fz = -2.0f; fz <= 53.0f; fz += 4.0f)
                                for (const float fx : {-2.5f - out, 117.5f + out}) {
                                    const int w = FortWardAt(std::clamp(fx, -2.0f, 115.0f), std::clamp(fz, -2.0f, 53.0f));
                                    cost += 2.0f * std::max(0.0f, at(fx, fz) - (w < 0 ? base : level[size_t(w)]));
                                }
                        }
                        // The ring road (castle-siege.md "Plan (top view)"): every 4 m from the camp to the drawbridge, the land on its line
                        // and 4 m and 7 m to each side; the camp's pad. The road runs in the open: a turn whose road would cut into a
                        // slope beside it, or whose camp stands on steep ground, scores badly.
                        std::vector<float> line;
                        std::vector<std::array<float, 4>> sides;
                        for (float t = 0.0f; t <= 190.0f; t += 4.0f) {
                            const bool west = t >= 138.0f;
                            const glm::vec2 q = west ? glm::vec2(-12.0f, 64.0f - (t - 138.0f)) : glm::vec2(126.0f - t, 64.0f);
                            const glm::vec2 n = west ? glm::vec2(1.0f, 0.0f) : glm::vec2(0.0f, 1.0f);
                            line.push_back(at(q.x, q.y));
                            sides.push_back({at(q.x + n.x * 4.0f, q.y + n.y * 4.0f), at(q.x - n.x * 4.0f, q.y - n.y * 4.0f), at(q.x + n.x * 7.0f, q.y + n.y * 7.0f),
                                             at(q.x - n.x * 7.0f, q.y - n.y * 7.0f)});
                        }
                        float campLo = 1.0e30f, campHi = -1.0e30f;
                        for (float z = 62.0f; z <= 76.0f; z += 2.0f)
                            for (float x = 118.0f; x <= 132.0f; x += 2.0f) {
                                campLo = std::min(campLo, at(x, z));
                                campHi = std::max(campHi, at(x, z));
                            }
                        const float gateDeck = level[size_t(kFortWardBarbican)] - base;
                        std::vector<float> h(line.size());
                        for (size_t i = 0; i < line.size(); ++i) h[i] = line[i] - base;
                        h.back() = gateDeck;
                        for (size_t i = h.size() - 1; i-- > 0;) h[i] = std::clamp(h[i], h[i + 1] - 4.0f / 9.0f, h[i + 1] + 4.0f / 9.0f);
                        for (size_t i = 0; i < line.size(); ++i) {
                            cost += 4.0f * moved(line[i] - base - h[i]);
                            for (const float sd : sides[i]) cost += 4.0f * std::max(0.0f, sd - base - h[i] - 1.5f);
                        }
                        cost += 40.0f * (campHi - campLo) + 20.0f * moved(campLo - base - h[0]);
                        if (cost < bestCost - 0.01f) {
                            bestCost = cost;
                            plan.turn = turn;
                            plan.east = east;
                            plan.south = south;
                            plan.base = base;
                            keepAt_ = keepAt;
                            for (int w = 0; w < kFortWards; ++w) plan.terraces[size_t(w)] = level[size_t(w)] - base;
                        }
                    }
        }
        E = plan.east;
        S = plan.south;
        plan.frameOrigin = keepAt_ - E * kKeepX - S * kKeepZ;
        H0 = plan.base;
        // The wards' terraces as pads (FortLift): the outer ward first, then the wards on it (the last that holds a point
        // wins). Each pad's lift is its terrace less its design level.
        const auto pad = [&](int w, float x0, float z0, float x1, float z1) {
            plan.pads.push_back({glm::vec2(x0, z0), glm::vec2(x1, z1), kFortWardDesign[w], plan.terraces[size_t(w)] - kFortWardDesign[w]});
        };
        pad(kFortWardOuter, -4.0f, -4.0f, 118.0f, 54.0f);
        pad(kFortWardBarbican, -4.0f, 0.0f, 14.0f, 21.0f);
        pad(kFortWardCore, 29.0f, 27.0f, 90.0f, 50.0f);
        pad(kFortWardHorn, 12.5f, 31.0f, 29.5f, 48.0f);
        pad(kFortWardKeep, 88.5f, 27.0f, 116.0f, 53.5f);
        plan.keep = P(kKeepX, kKeepZ);
        plan.keepGround = Yat(12.0f, kKeepX, kKeepZ);
        plan.axis = -E;                  // the keep's door and the outer gate face west
        plan.across = S;
        plan.gatePoint = P(0.0f, 12.0f);
        plan.gateGround = Yat(-1.0f, 0.0f, 12.0f);
        plan.innerGate = P(84.0f, 25.5f);
        plan.bridgeSpan = 10.0f;
    }

    void FortPlanner::Terrain() {
        // 2. The terrain (castle-siege.md "What the stamper must learn", "The castle on its hill"): the wards' terraces,
        // the bridge's apron and the ditch, the berms, the camp and the ring road. A crag's faces drop
        // sheer to the ground the records before it left (masonry retaining walls on a ward's terrace); where a terrace, a
        // ditch, a berm, the camp or a road cuts into the hill, the hill falls to it in a bank (castle-siege.md "The castle
        // on its hill" 8): 1 in 1 in earth, 2 in 1 in rock. A record that lies lower than one beside it comes first, so its
        // banks never cut the higher one: the records after it set their own level inside their outlines.
        // The record's bounds: its outline or bed, out as far as it cuts or fills the ground the records before it left (at
        // most kReach), and over the heights it changes. A sample 2 m apart is shaped where that ground stands over the
        // gentlest cut bank or under the gentlest fill bank at its distance from the outline's box (never farther than from
        // the outline, so no shaped column is missed); the bounds take those samples and 2 m more.
        constexpr float kReach = 48.0f;
        const auto terrainBounds = [&](FortRecord& r, glm::vec2 lo, glm::vec2 hi, float yLo, float yHi) {
            float cut = r.height > 0.0f ? r.height : kFortRockFace;
            if (r.shape == FortShape::Crag)
                for (int k = 0; k < int(r.corners); ++k)
                    if (r.points[size_t(k)].z > 0.0f) cut = std::min(cut, r.points[size_t(k)].z);
            const float fill = r.length > 0.0f ? r.length : kFortRockFace;
            const float look = std::min(cut, fill) < kFortRockFace ? kReach : 1.0f;
            float reach = 0.0f, gLo = yLo, gHi = yHi;
            for (float z = lo.y - look; z <= hi.y + look; z += 2.0f)
                for (float x = lo.x - look; x <= hi.x + look; x += 2.0f) {
                    const float g = ground(glm::vec2(x, z));
                    const float d = std::max({lo.x - x, x - hi.x, lo.y - z, z - hi.y, 0.0f});
                    const float cutTop = yHi + cut * d, fillTop = yLo - fill * d;
                    if (d > 0.0f && g <= cutTop && g >= fillTop) continue;
                    reach = std::max(reach, d);
                    const float shaped = std::clamp(g, fillTop, std::max(cutTop, fillTop));   // the new ground (d 0: the level)
                    gLo = std::min({gLo, g, shaped});
                    gHi = std::max({gHi, g, shaped});
                }
            // Between samples the ground may lie lower or higher by a rock bank's 2 in 1 over half the samples' diagonal.
            reach = std::min(look, reach + 2.0f);
            SetFortBounds(r, vs, lo - reach, hi + reach, gLo - 4.0f, gHi + 2.0f);
        };
        // A crag at `top` round `outline`; `banks` the cut bank's slope of the edge from each corner to the next (none: all
        // sheer), `trim` its FortTrim bits.
        const auto crag = [&](const std::vector<glm::vec2>& outline, float top, uint8_t face, uint8_t fill, uint8_t cover, uint8_t trim = 0,
                              const std::vector<float>& banks = {}) {
            FortRecord r;
            r.shape = FortShape::Crag;
            r.trim = trim;
            r.id = face;
            r.fill = fill;
            r.cover = cover;
            r.hi = Y(top);
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            for (size_t k = 0; k < outline.size(); ++k) {
                const glm::vec2 w = P(outline[k].x, outline[k].y);
                r.points.push_back(glm::vec3(w.x, w.y, k < banks.size() ? banks[k] : 0.0f));
                ++r.corners;
                lo = glm::min(lo, w);
                hi = glm::max(hi, w);
            }
            terrainBounds(r, lo, hi, r.hi, r.hi);
            plan.records.push_back(r);
        };
        // A crag's outline round (cx, cz): `count` corners on an ellipse of radii (rx, rz), each pushed out by up to `rough`.
        const auto rough = [&](float cx, float cz, float rx, float rz, int count, float roughness, int salt) {
            static constexpr float kRing[12][2] = {{1.0f, 0.0f},   {0.8660254f, 0.5f},   {0.5f, 0.8660254f},   {0.0f, 1.0f},
                                                   {-0.5f, 0.8660254f}, {-0.8660254f, 0.5f}, {-1.0f, 0.0f},  {-0.8660254f, -0.5f},
                                                   {-0.5f, -0.8660254f}, {0.0f, -1.0f},  {0.5f, -0.8660254f}, {0.8660254f, -0.5f}};
            std::vector<glm::vec2> out;
            for (int k = 0; k < 12; k += 12 / count) {
                const float grow = 1.0f + roughness * jitter(salt + k) / std::max(rx, rz);
                out.emplace_back(cx + kRing[k][0] * rx * grow, cz + kRing[k][1] * rz * grow);
            }
            return out;
        };
        const auto& t = plan.terraces;
        constexpr float kEarth = 1.0f, kHill = 1.5f, kRock = 2.0f, kSheer = 0.0f;   // the banks' slopes (metres up per metre out)
        const uint8_t earth = FortTrim_EarthBank;
        bool berm = false, eastBerm = false;
        // Routes round the terraces (castle-siege.md "The castle on its hill" 6, 7). Where the hill outside the north and
        // east curtain stands over the outer ward, a berm 7 m wide is cut at the ward's level along the walls' foot (a
        // walk round the curtain, open to the land where the hill falls to it).
        {
            float north = -1.0e30f, east = -1.0e30f;
            for (float x = 84.0f; x <= 118.0f; x += 2.0f) north = std::max(north, ground(P(x, -6.0f)) - H0);
            for (float z = -8.0f; z <= 27.0f; z += 2.0f) east = std::max(east, ground(P(121.0f, z)) - H0);
            // The berm 1.25 m under the ward: a dry ditch at the walls' foot (the drain's grate opens 0.25 m over it).
            const float bermLevel = t[kFortWardOuter] - 1.25f;
            berm = north > t[kFortWardOuter] + 2.0f;
            eastBerm = east > t[kFortWardOuter] + 2.0f;
            // The berms and the camp fill in earth too where they stand over the land (as the roads), not in a sheer face.
            if (berm) {
                // Where the mountain stands over it, at its east end, it is cut in rock: an earth bank would climb far up the side.
                crag({{84.0f, -9.5f}, {98.0f, -9.5f}, {124.0f, -9.5f}, {124.0f, -2.5f}, {84.0f, -2.5f}}, bermLevel, m.stone, m.stone, m.gravel, earth,
                     {kEarth, kHill, kHill, kSheer, kEarth});
                plan.records.back().length = kEarth;
            }
        }
        // A road (or a path) along `line` (plan x, z) with its bed `h` (over the base) at each point, `half` wide each side;
        // its banks earth, 1 in 1.
        const auto road = [&](const std::vector<glm::vec2>& line, const std::vector<float>& h, float half) {
            FortRecord r;
            r.shape = FortShape::Road;
            r.trim = earth;
            r.id = m.basalt;
            r.fill = m.stone;
            r.cover = m.gravel;
            r.half = half;
            r.height = kEarth;
            r.length = kEarth;
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            float yLo = 1.0e30f, yHi = -1.0e30f;
            for (size_t i = 0; i < line.size(); ++i) {
                const glm::vec2 w = P(line[i].x, line[i].y);
                r.points.push_back(glm::vec3(w.x, w.y, Y(h[i])));
                ++r.corners;
                lo = glm::min(lo, w);
                hi = glm::max(hi, w);
                yLo = std::min(yLo, Y(h[i]));
                yHi = std::max(yHi, Y(h[i]));
            }
            terrainBounds(r, lo - r.half, hi + r.half, yLo, yHi);
            plan.records.push_back(r);
        };
        // The ring road and the camp at its foot: from the camp west under the core's cliffs, then north along the ditch to
        // the drawbridge. The bed follows the land where it can, climbs or falls at most 1 in 9 and ends level with the
        // drawbridge (its last 4 m level); the camp is a pad at the road's first height.
        {
            std::vector<glm::vec2> line;   // plan x, z every 4 m
            for (float t = 0.0f; t <= 190.0f; t += 4.0f) line.push_back(t < 138.0f ? glm::vec2(126.0f - t, 64.0f) : glm::vec2(-12.0f, 64.0f - (t - 138.0f)));
            line.emplace_back(-12.0f, 10.0f);
            std::vector<float> h(line.size());
            for (size_t i = 0; i < line.size(); ++i) h[i] = ground(P(line[i].x, line[i].y)) - H0;
            h.back() = t[kFortWardBarbican];
            h[h.size() - 2] = t[kFortWardBarbican];
            for (size_t i = h.size() - 2; i-- > 0;) {
                const float rise = Length(line[i + 1] - line[i]) / 9.0f;
                h[i] = std::clamp(h[i], h[i + 1] - rise, h[i + 1] + rise);
            }
            // The camp and the road's foot stand in the open: the road starts at the first point of its south leg whose
            // land 4 m and 7 m to each side lies at most 2 m over the bed (castle-siege.md "Plan (top view)"), keeping 100 m or
            // more of road; the camp's pad lies 10 m out from it.
            size_t first = 0;
            for (size_t i = 0; i < line.size(); ++i) {
                float cut = -1.0e30f;
                for (const float s : {-7.0f, -4.0f, 4.0f, 7.0f}) cut = std::max(cut, natural(P(line[i].x, line[i].y + s)) - H0 - h[i]);
                if (cut <= 2.0f || 4.0f * float(line.size() - 1 - i) <= 100.0f) {
                    first = i;
                    break;
                }
            }
            line.erase(line.begin(), line.begin() + std::ptrdiff_t(first));
            h.erase(h.begin(), h.begin() + std::ptrdiff_t(first));
            campLevel = h[0];
            campX = line[0].x;
            // The camp: a trodden clearing with an uneven edge, its banks 1 in 2 so that it lies in the slope.
            crag(rough(campX, 73.5f, 7.0f, 7.5f, 12, 1.5f, 30), campLevel, m.stone, m.dirt, m.dirt, earth, std::vector<float>(12, 0.5f));
            plan.records.back().length = 0.5f;
            road(line, h, 2.0f);
        }
        // The north path (castle-siege.md "The castle on its hill" 7): from the bridge's apron north past the ditch's end,
        // then east along the foot of the outer ward's north retaining wall to the berm (or, with no berm, to the hill's
        // foot). Its bed follows the land at most 1 in 9 and ends level with the apron and with the berm.
        {
            std::vector<glm::vec2> line;
            for (float z = 7.0f; z > -8.0f; z -= 4.0f) line.emplace_back(-12.0f, z);
            for (float x = -12.0f; x <= 84.0f; x += 4.0f) line.emplace_back(x, -8.0f);
            std::vector<float> h(line.size());
            for (size_t i = 0; i < line.size(); ++i) h[i] = ground(P(line[i].x, line[i].y)) - H0;
            h.front() = t[kFortWardBarbican];
            if (berm) h.back() = t[kFortWardOuter] - 1.25f;
            for (int pass = 0; pass < 2; ++pass)   // from both ends: neither end may sit on a step
                for (size_t i = 1; i < h.size(); ++i) {
                    const size_t k = pass == 0 ? i : h.size() - 1 - i, n = pass == 0 ? i - 1 : h.size() - i;
                    const float rise = Length(line[k] - line[n]) / 9.0f;
                    h[k] = std::clamp(h[k], h[n] - rise, h[n] + rise);
                }
            road(line, h, 1.5f);
            if (berm) {
                plan.walkTargets.push_back(P3(100.0f, t[kFortWardOuter] - 1.25f, -6.0f));   // on the north berm
                if (eastBerm) plan.walkTargets.push_back(P3(121.0f, t[kFortWardOuter] - 1.25f, 24.0f));   // at the east berm's end
            }
        }
        // The ditch before the barbican, after the roads (the ring road's fill bank beside it would fill its edge): banked in
        // rock on every side; the barbican, the outer ward and the apron, planned after it, set their own level over its
        // banks, so it stands sheer under them and banked where it meets the land.
        crag({{-8.0f, -4.0f}, {-3.0f, -4.0f}, {-3.0f, 24.0f}, {-8.0f, 24.0f}}, t[kFortWardBarbican] - 5.0f, m.basalt, m.basalt, m.gravel, 0,
             {kRock, kRock, kRock, kRock});
        // The terraces (castle-siege.md "The castle on its hill"): the outer ward's (its edges masonry retaining walls),
        // the barbican's, the core's, the Horn's rock and the keep's rock (the Anvil), each at its ward's level. An edge that
        // faces the land banks the hill; an edge that meets another ward (the Anvil's and its foot on the outer ward's east
        // and south, the barbican's inner sides) is that ward's face and stays sheer. The barbican, lower, comes before the
        // outer ward, whose outline leaves it out: the outer ward sets its own level where the barbican's bank turns round
        // a corner. The core and the Horn stand inside the outer ward's outline: all their edges meet a ward.
        // The barbican's terrace under its court, its walls, its gate towers' fronts and the outer ward's west lobe outside
        // its south wall (no ledge of the outer ward stands against its faces).
        // Where the land round it stands over its court (the south and the west), a berm 3 m wide at its level keeps its
        // faces free.
        crag({{-3.0f, -2.5f}, {14.0f, -2.5f}, {14.0f, 9.0f}, {16.5f, 9.0f}, {16.5f, 21.0f}, {9.0f, 21.0f}, {9.0f, 26.0f}, {-3.0f, 26.0f}}, t[kFortWardBarbican],
             m.granite, m.stone, m.gravel, FortTrim_Ward | earth, {kEarth, kSheer, kSheer, kSheer, kSheer, kSheer, kEarth, kEarth});
        crag({{14.0f, -2.5f}, {98.0f, -2.5f}, {117.5f, -2.5f}, {117.5f, 27.0f}, {117.5f, 53.0f}, {88.5f, 53.0f}, {84.0f, 53.0f}, {79.0f, 51.0f}, {68.0f, 51.75f}, {57.0f, 50.0f}, {45.0f, 51.5f}, {35.0f, 50.0f}, {24.0f, 52.0f}, {10.0f, 50.5f}, {9.0f, 21.0f},
              {16.5f, 21.0f}, {16.5f, 9.0f}, {14.0f, 9.0f}},
             t[kFortWardOuter], m.granite, m.stone, m.dirt, FortTrim_Ward | earth,
             {kEarth, kHill, kHill, kSheer, kSheer, kEarth, kEarth, kEarth, kEarth, kEarth, kEarth, kEarth, kEarth, kEarth, kSheer, kSheer, kSheer, kSheer});
        // The ground outside the walls, at the foot of the core's south wall and of the curtain: the hill's grass, not the
        // ward's bare earth.
        crag({{14.0f, -2.5f}, {117.5f, -2.5f}, {117.5f, 27.0f}, {112.0f, 27.0f}, {112.0f, 0.0f}, {14.0f, 0.0f}}, t[kFortWardOuter], m.granite, m.stone, m.grass,
             FortTrim_Ward);
        crag({{29.5f, 47.0f}, {88.5f, 47.0f}, {88.5f, 53.0f}, {84.0f, 53.0f}, {79.0f, 51.0f}, {68.0f, 51.75f}, {57.0f, 50.0f}, {45.0f, 51.5f}, {35.0f, 50.0f}, {29.5f, 51.0f}}, t[kFortWardOuter],
             m.granite, m.stone, m.grass, FortTrim_Ward);
        // The bridge's apron: a paved landing at the barbican's level before the drawbridge, where the road ends.
        crag({{-15.0f, 7.0f}, {-8.0f, 7.0f}, {-8.0f, 17.0f}, {-15.0f, 17.0f}}, t[kFortWardBarbican], m.stone, m.stone, m.gravel, earth,
             {kEarth, kEarth, kEarth, kEarth});
        // The core's terrace ends inside its south wall: the wall itself holds it, with no ledge before its foot.
        crag({{29.0f, 28.5f}, {90.0f, 28.5f}, {90.0f, 47.25f}, {29.0f, 47.25f}}, t[kFortWardCore],
             m.granite, m.stone, m.dirt, FortTrim_Ward);
        crag(rough(21.0f, 39.5f, 8.0f, 6.25f, 12, 0.75f, 10), t[kFortWardHorn], m.stone, m.basalt, m.basalt, FortTrim_Ward);
        {
            // The Horn's rock leans on every side as the Anvil's (its ledges stand inside the walls round it).
            FortRecord r = plan.records.back();
            plan.records.pop_back();   // its bounds are measured on the ground without it
            r.runs.assign(size_t(r.corners), 0.15f);
            r.half = 0.5f;
            r.length = 1.0f / 0.15f;
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            for (const glm::vec3& p : r.points) {
                lo = glm::min(lo, glm::vec2(p.x, p.y));
                hi = glm::max(hi, glm::vec2(p.x, p.y));
            }
            terrainBounds(r, lo - r.half, hi + r.half, r.hi, r.hi);
            plan.records.push_back(r);
        }
        // The east berm, banked in rock: an earth bank would turn round its corner and dig away the hill the keep stands on.
        if (eastBerm) {
            crag({{117.5f, -9.5f}, {124.0f, -9.5f}, {124.0f, 27.0f}, {117.5f, 27.0f}}, t[kFortWardOuter] - 1.25f, m.stone, m.stone, m.gravel, 0,
                 {kHill, kHill, kHill, kSheer});
            plan.records.back().length = kEarth;
        }
        {
            // The Anvil (castle-siege.md "The castle on its hill" 9): the keep's yard on top of the hill, sheer over the core
            // (the timber stair and the rock stair climb there). On the other sides the rock falls in ledges to the ground it
            // meets: south to the hill's side, north to the outer ward's floor; where the hill stands over the yard it banks
            // down to it. Each flank is as long as its fall asks for, and short enough to leave the ring road free.
            const float top = t[kFortWardKeep];
            const auto runTo = [&](glm::vec2 at, glm::vec2 toe, float longest) {
                return std::clamp(Length(toe - at) / std::max(top - (ground(P(toe.x, toe.y)) - H0), 1.0f), 0.2f, longest);
            };
            const float ward = std::min(8.0f / std::max(top - t[kFortWardOuter], 1.0f), 0.75f);
            constexpr float kBank = 0.75f;
            struct Corner {
                float x, z, cut, run;
            };
            const std::array<Corner, 14> o = {{{89.0f, 27.5f, kSheer, 0.0f}, {93.0f, 27.5f, kSheer, 0.5f * ward}, {97.0f, 28.25f, kSheer, ward},
                                               {103.0f, 28.0f, kSheer, ward}, {109.5f, 28.0f, kSheer, 0.06f}, {115.0f, 29.0f, kRock, 0.08f},
                                               {117.5f, 31.0f, kBank, 0.25f}, {117.5f, 48.0f, kBank, 1.0f}, {117.5f, 53.0f, kBank, runTo({117.5f, 53.0f}, {117.5f, 61.0f}, 1.1f)},
                                               {104.0f, 52.0f, kBank, runTo({104.0f, 52.0f}, {104.0f, 60.5f}, 1.1f)}, {96.0f, 52.5f, kBank, runTo({96.0f, 52.5f}, {96.0f, 60.5f}, 1.1f)},
                                               {91.5f, 52.5f, kSheer, runTo({91.5f, 52.5f}, {91.5f, 60.5f}, 1.1f)}, {89.0f, 52.5f, kSheer, 0.0f}, {88.5f, 46.0f, kSheer, 0.0f}}};
            FortRecord r;
            r.shape = FortShape::Crag;
            r.trim = FortTrim_Ward;
            r.id = m.stone;
            r.fill = m.basalt;
            r.cover = m.dirt;
            r.hi = Y(top);
            r.half = 1.25f;
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            float longest = 0.0f;
            for (const Corner& c : o) {
                const glm::vec2 w = P(c.x, c.z);
                r.points.push_back(glm::vec3(w.x, w.y, c.cut));
                r.runs.push_back(c.run);
                ++r.corners;
                longest = std::max(longest, c.run);
                lo = glm::min(lo, w);
                hi = glm::max(hi, w);
            }
            r.length = 1.0f / longest;   // the gentlest flank, for the bounds
            terrainBounds(r, lo - r.half, hi + r.half, r.hi, r.hi);
            plan.records.push_back(r);
        }
        mark(FortPart::Site);
    }

    void FortPlanner::Walls() {
        // 3. Walls (fortress.md "Walls"): the curtain 2.5 m thick with its walk 8.8 m over the outer ward, the barbican's
        // walls at the same walk, the core's walls 2 m thick with their walk 8.8 m over the core (12.8). Each run between
        // towers is one Wall record; `out` is the side attackers stand on.
        const auto wall = [&](glm::vec2 a, glm::vec2 b, float half, float walkA, float walkB, glm::vec2 out, float flatA, float flatB) {
            FortRecord r;
            r.shape = FortShape::Wall;
            r.a = P(a.x, a.y);
            r.b = P(b.x, b.y);
            r.half = half;
            r.lo = Yat(walkA, a.x, a.y);
            r.hi = Yat(walkB, b.x, b.y);
            r.out = Dir(out.x, out.y);
            r.flatA = flatA;
            r.flatB = flatB;
            const float len = Length(r.b - r.a);
            const glm::vec2 d = (r.b - r.a) / len, n = r.out;
            float runLow = 1.0e30f;
            for (float t = -half; t <= len + half + 0.25f; t += 0.5f) {
                const glm::vec2 p = r.a + d * std::min(t, len + half);
                for (const float s : {-half - 0.5f, 0.0f, half + 1.0f, half + kBatterMax + 1.25f}) runLow = std::min(runLow, ground(p + n * s));
            }
            const float reach = half + kBatterMax + 1.25f + vs;
            SetFortBounds(r, vs, glm::min(r.a, r.b) - reach, glm::max(r.a, r.b) + reach, runLow - kFoundation - 1.0f, std::max(r.lo, r.hi) + kParapet + kMerlon + vs);
            plan.records.push_back(r);
            return plan.records.size() - 1;
        };
        const auto gap = [&](size_t i, float t0, float t1) {
            plan.records[i].gapLo = t0;
            plan.records[i].gapHi = t1;
        };
        // Each group of runs stands on its ward (castle-siege.md "The castle on its hill" 3, 4): its lift pinned.
        const auto lift = [&](int w) { return plan.terraces[size_t(w)] - kFortWardDesign[w]; };
        pinLiftOf(lift(kFortWardOuter));
        // The curtain: north from the gatehouse past T1-T4 to the corner tower T5, east down to T6 and into the Anvil.
        for (int k = 0; k < 5; ++k) northRuns[size_t(k)] = wall({curtainX[k], 0.0f}, {curtainX[k + 1], 0.0f}, 1.25f, kWalk, kWalk, north, 4.5f, 4.5f);
        eastRun = wall({112.0f, 0.0f}, {112.0f, 18.0f}, 1.25f, kWalk, kWalk, eastOut, 4.5f, 4.5f);
        wall({112.0f, 18.0f}, {112.0f, 29.5f}, 1.25f, kWalk, kWalk, eastOut, 4.5f, 1.5f);
        for (const int k : {0, 1}) {
            plan.records[northRuns[size_t(k)]].trim |= FortTrim_Hoarding;   // the hoardings by the gatehouse
            plan.records[northRuns[size_t(k)]].max.y += V(3.0f) + 1;
        }
        mark(FortPart::Curtain);
        pinLiftOf(lift(kFortWardBarbican));
        // The barbican: its west wall with the outer gate G1 between 2 gate towers, its north and south walls, the east
        // wall to the outer ward and the spur wall that bends the way from G1 to G2.
        // Its walks meet G2's doors at the curtain's walk (a joint: up from the barbican's walk).
        const float g2Walk = kWalk + lift(kFortWardOuter) - lift(kFortWardBarbican);
        const size_t barbicanNorth = wall({0.0f, 0.0f}, {14.0f, 0.0f}, 1.25f, kWalk, g2Walk, north, 1.5f, 1.5f);
        plan.records[barbicanNorth].trim |= FortTrim_Hoarding;
        plan.records[barbicanNorth].max.y += V(3.0f) + 1;
        wall({0.0f, 0.0f}, {0.0f, 6.5f}, 1.25f, kWalk, kWalk, west, 1.5f, 1.5f);
        const size_t westG1 = wall({0.0f, 6.5f}, {0.0f, 17.5f}, 1.25f, kWalk, kWalk, west, 1.5f, 1.5f);
        gap(westG1, 3.5f, 7.5f);
        wall({0.0f, 17.5f}, {0.0f, 20.0f}, 1.25f, kWalk, kWalk, west, 1.5f, 1.5f);
        wall({0.0f, 20.0f}, {15.5f, 20.0f}, 1.0f, kWalk, kWalk, southOut, 1.5f, 1.5f);
        wall({15.5f, 9.0f}, {15.5f, 20.0f}, 1.0f, g2Walk, kWalk, west, 1.5f, 1.5f);
        wall({8.0f, 8.0f}, {8.0f, 20.0f}, 1.0f, kWalk, kWalk, west, 1.5f, 1.5f);
        mark(FortPart::Barbican);
        pinLiftOf(lift(kFortWardCore));
        // The core's walls: north over the ramp, west to the Horn, south on the cliff; the Anvil closes its east.
        wall({29.0f, 29.0f}, {84.0f, 29.0f}, 1.0f, kCoreWalk, kCoreWalk, north, 1.5f, 1.5f);
        wall({31.0f, 28.0f}, {31.0f, 47.0f}, 1.0f, kCoreWalk, kCoreWalk, west, 1.5f, 1.5f);
        wall({8.0f, 47.0f}, {90.5f, 47.0f}, 1.0f, kCoreWalk, kCoreWalk, southOut, 1.5f, 1.5f);
        // The Horn's west wall: where the land stands as high as the wards (the world map's plain), it closes the outer
        // ward's west lobe and the Horn crag from the barbican's south wall to the core's, rising from the curtain's walk.
        // A joint: from the barbican's walk up to the core's (its walk in the core's lift).
        wall({9.0f, 19.0f}, {9.0f, 48.0f}, 1.0f, kWalk + lift(kFortWardBarbican) - lift(kFortWardCore), kCoreWalk, west, 1.5f, 1.5f);
        mark(FortPart::InnerWall);
        // The walled ramp: a wall whose walk is the way up, 4 m in 54 m along the core's north wall, its parapet on the
        // outer ward's side.
        // A joint: from the outer ward's floor up to the core's.
        pinLiftOf(lift(kFortWardOuter));
        const size_t ramp = wall({30.0f, 25.0f}, {84.5f, 25.0f}, 2.25f, 0.0f, plan.terraces[kFortWardCore], north, 0.5f, 2.5f);
        // A stair off its north side down into the outer ward by G3 (the defenders' short way to the walls and the postern):
        // from the ramp's walk at x 78.75 down to the ward, a step of 0.25 m a 0.25 m. Where the core stands more than
        // 4 m over the outer ward, the stair leaves the ramp further west, where its walk is 3.75 m (no longer stair).
        {
            const float core = plan.terraces[kFortWardCore];
            const float sx = core > 4.0f ? 30.5f + 48.25f * 4.0f / core : 78.75f;
            const float top = std::floor((FortWalk(plan.records[ramp], sx - 30.0f) - Y(0.0f)) * 4.0f) * 0.25f;
            const int steps = std::max(1, int(std::lround(top / 0.25f)) - 1);
            fbox(sx - 0.75f, 22.5f, sx + 0.75f, 23.25f, top - 0.25f, top + 2.5f, 0);
            for (int k = 0; k < steps; ++k)
                fbox(sx - 0.75f, 22.5f - 0.25f * float(k + 1), sx + 0.75f, 22.75f - 0.25f * float(k), -0.5f, top - 0.25f - 0.25f * float(k), m.ashlar);
        }
        mark(FortPart::Ramp);
        unpin();
    }

    void FortPlanner::KeepWall() {
        // 3b. The wall round the keep (castle-siege.md "The castle on its hill" 9): from the end of the core's south wall up
        // over the rock's south-west corner and along its south, east and north edge to the inner gate. It is built in pieces of about 4 m
        // whose walks rise and fall with the rock, 3.5 m or more over the highest ground at their foot and at most 1 in 2 from
        // one joint to the next; its foundation goes under each column's ground as every wall's. At the south-west corner its face stands on the
        // ground under the rock, so the 2 walls meet in one corner of masonry.
        static constexpr float kLine[][2] = {{89.0f, 47.5f}, {88.75f, 51.75f}, {93.5f, 52.5f}, {98.5f, 54.5f}, {106.0f, 55.0f}, {114.0f, 56.25f}, {119.5f, 55.0f}, {121.5f, 49.0f},
                                             {121.5f, 40.0f}, {119.5f, 33.5f}, {116.0f, 29.75f}, {110.0f, 28.75f}, {103.0f, 29.0f}, {96.0f, 29.0f}, {90.0f, 28.5f}};
        constexpr float kHalf = 0.8f, kPiece = 4.0f, kOverGround = 3.5f, kFlat = 0.5f;
        pinLiftOf(0.0f);
        struct Piece {
            glm::vec2 a, b, out;
            float low;
        };
        std::vector<Piece> pieces;
        std::vector<float> walk(1, -1.0e30f);   // over the base, at each joint
        for (size_t k = 0; k + 1 < std::size(kLine); ++k) {
            const glm::vec2 from(kLine[k][0], kLine[k][1]), leg = glm::vec2(kLine[k + 1][0], kLine[k + 1][1]) - from;
            const float len = Length(leg);
            const glm::vec2 d = leg / len, out(-d.y, d.x);   // the line runs anticlockwise seen from above (x east, z south)
            const int count = std::max(1, int(std::floor(len / kPiece + 0.5f)));
            for (int i = 0; i < count; ++i) {
                const float t0 = len * float(i) / float(count), t1 = len * float(i + 1) / float(count);
                float high = -1.0e30f, low = 1.0e30f;
                for (float t = t0 - kHalf; t <= t1 + kHalf; t += 0.25f)
                    for (const float s : {-kHalf, 0.0f, kHalf, kHalf + 0.5f, kHalf + 1.25f, kHalf + kBatterMax + 1.25f}) {
                        const glm::vec2 p = from + d * t + out * s;
                        const float g = ground(P(p.x, p.y)) - H0;
                        if (s <= kHalf + 1.25f) high = std::max(high, g);
                        low = std::min(low, g);
                    }
                pieces.push_back({from + d * t0, from + d * t1, out, low});
                const float need = std::ceil((high + kOverGround) * 4.0f) * 0.25f;
                walk.back() = std::max(walk.back(), need);
                walk.push_back(need);
            }
        }
        const auto rise = [&](size_t i) { return std::floor((Length(pieces[i].b - pieces[i].a) - 2.0f * kFlat) * 4.0f) * 0.125f; };
        for (size_t i = 0; i < pieces.size(); ++i) walk[i + 1] = std::max(walk[i + 1], walk[i] - rise(i));
        for (size_t i = pieces.size(); i-- > 0;) walk[i] = std::max(walk[i], walk[i + 1] - rise(i));
        const auto build = [&](const Piece& p, float walkA, float walkB) {
            FortRecord r;
            r.shape = FortShape::Wall;
            r.a = P(p.a.x, p.a.y);
            r.b = P(p.b.x, p.b.y);
            r.half = kHalf;
            r.lo = Y(walkA);
            r.hi = Y(walkB);
            r.flatA = r.flatB = kFlat;
            r.out = Dir(p.out.x, p.out.y);
            const float reach = kHalf + kBatterMax + 1.25f + vs;
            SetFortBounds(r, vs, glm::min(r.a, r.b) - reach, glm::max(r.a, r.b) + reach, Y(p.low) - kFoundation - 1.0f, std::max(r.lo, r.hi) + kParapet + kMerlon + vs);
            plan.records.push_back(r);
        };
        // A pier where the east curtain runs into the rock, from the curtain's end up to the keep's wall: no ledge of the rock
        // leads round the curtain's end over its walk.
        constexpr float kPierX = 112.0f;
        float pier = 0.0f;
        for (size_t i = 0; i < pieces.size(); ++i)
            if (pieces[i].a.y < 33.0f && std::min(pieces[i].a.x, pieces[i].b.x) <= kPierX && std::max(pieces[i].a.x, pieces[i].b.x) >= kPierX) pier = std::max(walk[i], walk[i + 1]);
        build({{kPierX, 25.25f}, {kPierX, 29.0f}, eastOut, 0.0f}, pier, pier);
        for (size_t i = 0; i < pieces.size(); ++i) build(pieces[i], walk[i], walk[i + 1]);
        unpin();
        mark(FortPart::KeepWall);
    }

    void FortPlanner::Blocks() {
        // 4. Blocks: the flank towers, the gate towers, the Horn tower, the keep.
        const auto towerRoof = [&](size_t bi, FortBlock footprint, float half) {
            const FortRecord t = plan.records[bi];
            const float reach = half * (std::abs(t.b.x) + std::abs(t.b.y)) + 0.5f + vs;
            plan.records.push_back(FortConeRecord(t.a, t.b, footprint, half, t.hi + kParapet + kMerlon, 2.0f, m.slate, reach, vs));
        };
        const float towerTop = kWalk + 6.0f;
        for (int k = 1; k <= 4; ++k) {
            const float x = curtainX[k];
            const size_t t = block(FortBlock::Tower, {x, 0.0f}, north, 3.5f, 0.0f, towerTop);
            walkDoor(t, {x, 0.25f}, {1.0f, 0.0f}, kWalk);
            walkDoor(t, {x, 0.25f}, {-1.0f, 0.0f}, kWalk);
            towerRoof(t, FortBlock::Tower, 3.75f);
        }
        {
            const size_t t5 = block(FortBlock::Tower, {112.0f, 0.0f}, {0.70710678f, -0.70710678f}, 3.5f, 0.0f, towerTop);
            walkDoor(t5, {111.75f, 0.25f}, {-1.0f, 0.0f}, kWalk);
            walkDoor(t5, {111.75f, 0.25f}, {0.0f, 1.0f}, kWalk);
            towerRoof(t5, FortBlock::Tower, 3.75f);
            const size_t t6 = block(FortBlock::Tower, {112.0f, 18.0f}, eastOut, 3.5f, 0.0f, towerTop);
            walkDoor(t6, {111.75f, 18.0f}, {0.0f, -1.0f}, kWalk);
            walkDoor(t6, {111.75f, 18.0f}, {0.0f, 1.0f}, kWalk);
            towerRoof(t6, FortBlock::Tower, 3.75f);
        }
        mark(FortPart::Towers);
        // G1's 2 gate towers on the barbican's west wall, and the Horn tower on its crag (its door to the core's west walk
        // at its first floor, 13 m).
        for (const float z : {6.5f, 17.5f}) {
            const size_t g = block(FortBlock::GateTower, {0.0f, z}, west, 2.5f, -1.0f, 13.0f);
            plan.records[g].trim = FortTrim_Machicolations;
            walkDoor(g, {0.25f, z}, {0.0f, 1.0f}, kWalk);
            walkDoor(g, {0.25f, z}, {0.0f, -1.0f}, kWalk);
            towerRoof(g, FortBlock::GateTower, 3.25f);
        }
        horn = block(FortBlock::Tower, {21.0f, 39.5f}, west, 3.5f, 10.0f, 24.0f);
        plan.records[horn].trim |= FortTrim_NoBackDoor;
        walkDoor(horn, {21.0f, 39.5f}, {1.0f, 0.0f}, 13.0f);
        towerRoof(horn, FortBlock::Tower, 3.75f);
        mark(FortPart::GateTowers);
    }
}
