module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

module vortex.voxel;

import :fortplanner;

// Hollowkeep's place on its spur (engine/docs/design/castle-siege.md "The castle on its hill"): the frame, the terraces and
// the road's last bend. Plan metres: x down the spur towards the gate, z along the contours, (0, 0) the site's point;
// heights over the lowest terrace. The walls on them are in FortPlanShell.cpp.

namespace vortex::voxel::fortplan {

    namespace {
        /// The middles of the terraces on the spur's crest, downhill to uphill, and the crest's line.
        constexpr float kMiddle[kTerraces] = {41.0f, 29.0f, 19.0f, 6.0f, -9.0f, -23.0f, -39.0f};
        constexpr float Crest(float x) { return -20.0f + (40.0f - x) * 0.17f; }
        /// The rows (plan z) where a terrace's edge has a corner: between them it is a straight wall.
        constexpr float kRows[] = {-66.0f, -54.0f, -42.0f, -30.0f, -18.0f, -6.0f, 6.0f, 18.0f, 30.0f, 42.0f, 54.0f, 66.0f};
        constexpr float kLeastStep = 3.0f, kLeastDepth = 5.0f;
        constexpr int kHallEdge = 5;         // the edge over the terrace with the hall
        constexpr float kGateYard = 33.0f;   // the second terrace starts here at most: 13 m of yard behind the outer gate

        /// Where an edge meets the curtain's line: the corner before it plus the share of the run to the next corner.
        struct Cut {
            float at = 0.0f;
            glm::vec2 p{0.0f};
        };

        /// Cuts an edge to the part inside the curtain's line; `first` and `last` get its ends.
        void Trim(std::vector<glm::vec2>& edge, Cut& first, Cut& last) {
            bool any = false;
            for (size_t j = 0; j + 1 < edge.size(); ++j) {
                const glm::vec2 a = edge[j], d = edge[j + 1] - a;
                std::vector<std::pair<float, Cut>> hits;
                for (int i = 0; i < kNodes; ++i) {
                    const glm::vec2 c = Node(i), e = Node(i + 1) - c;
                    const float den = Cross(d, e);
                    if (den == 0.0f) continue;
                    const float t = Cross(c - a, e) / den, u = Cross(c - a, d) / den;
                    if (t >= 0.0f && t < 1.0f && u >= 0.0f && u < 1.0f) hits.push_back({t, Cut{float(i) + u, c + e * u}});
                }
                std::sort(hits.begin(), hits.end(), [](const auto& x, const auto& y) { return x.first < y.first; });
                for (const auto& [t, cut] : hits) {
                    if (!any) first = cut;
                    last = cut;
                    any = true;
                }
            }
            std::vector<glm::vec2> inside{first.p};
            for (const glm::vec2& p : edge)
                if (p.y > first.p.y + 0.5f && p.y < last.p.y - 0.5f) inside.push_back(p);
            inside.push_back(last.p);
            edge = std::move(inside);
        }
    }

    float FortPlanner::smooth(float x, float z) const {
        float sum = 0.0f;
        for (int j = -2; j <= 2; ++j)
            for (int i = -2; i <= 2; ++i) sum += natural(P(x + 2.5f * float(i), z + 2.5f * float(j)));
        return sum / 25.0f;
    }

    void FortPlanner::Frame() {
        E = plan.east = LandSiteGateAxis(site);
        S = plan.south = glm::vec2(-E.y, E.x);
        plan.frameOrigin = summit;
        // Each terrace lies at the hill's own height at its middle, never less than kLeastStep over the one below it.
        std::array<float, kTerraces> level{};
        for (int k = 0; k < kTerraces; ++k) {
            level[size_t(k)] = std::round(smooth(kMiddle[k], Crest(kMiddle[k])) * 4.0f) * 0.25f;
            if (k > 0) level[size_t(k)] = std::max(level[size_t(k)], level[size_t(k - 1)] + kLeastStep);
        }
        H0 = plan.base = level[0];
        for (const float l : level) plan.levels.push_back(l - H0);
        // The edge between 2 terraces follows a contour between their levels, nearer the lower
        // one: the upper terrace is filled out a little more than it is dug in.
        for (int k = 1; k < kTerraces; ++k) {
            const float want = 0.6f * level[size_t(k - 1)] + 0.4f * level[size_t(k)], middle = 0.5f * (kMiddle[k - 1] + kMiddle[k]);
            for (size_t j = 0; j < std::size(kRows); ++j) {
                const float z = kRows[j], lo = middle - 8.0f - 0.9f * std::abs(z - Crest(middle));
                float x = k == 1 ? kGateYard : middle + 6.0f;
                while (x > lo && smooth(x, z) < want) x -= 0.5f;
                if (k > 1) x = std::min(x, edges[size_t(k - 2)][j].x - kLeastDepth);
                edges[size_t(k - 1)].push_back(glm::vec2(x, z));
            }
            // Where a building stands on the edge it runs straight across the hill: the ward walls at their gates, the wall
            // over the upper ward behind the hall and the armory.
            std::vector<glm::vec2>& e = edges[size_t(k - 1)];
            const size_t last = k == kWardEdgeA || k == kWardEdgeB ? 5 : k == kHallEdge ? 6 : 0;
            if (last > 0) {
                float x = 0.0f;
                for (size_t j = 4; j <= last; ++j) x += e[j].x / float(last - 3);
                for (size_t j = 4; j <= last; ++j) x = std::min(x, edges[size_t(k - 2)][j].x - kLeastDepth);
                for (size_t j = 4; j <= last; ++j) e[j].x = std::round(x * 2.0f) * 0.5f;
                if (k == kHallEdge) e[3].x = std::max(e[3].x, e[4].x - 12.0f);
            }
        }
        plan.keep = P(kKeepX, kKeepZ);
        plan.keepGround = H0 + plan.levels.back();
        plan.axis = E;
        plan.across = S;
        plan.defenderSpawn = glm::vec3(P(kMiddle[4], 0.0f).x, level[4], P(kMiddle[4], 0.0f).y);
    }

    void FortPlanner::Terrain() {
        std::array<Cut, kTerraces> northCut{}, southCut{};
        northCut[0] = {0.0f, Node(0)};
        southCut[0] = {float(kNodes - 1), Node(kNodes - 1)};
        for (int k = 1; k < kTerraces; ++k) Trim(edges[size_t(k - 1)], northCut[size_t(k)], southCut[size_t(k)]);
        // The curtain's corners strictly between 2 cuts.
        const auto along = [&](std::vector<glm::vec2>& out, float from, float to) {
            for (int i = 0; i < kNodes; ++i)
                if (float(i) > from + 1.0e-3f && float(i) < to - 1.0e-3f) out.push_back(Node(i));
        };
        // Each terrace is the band between its 2 edges inside the curtain's line; neighbours share their corners, so the
        // bands meet with no gap and no record digs through another.
        for (int k = 0; k < kTerraces; ++k) {
            std::vector<glm::vec2> o{northCut[size_t(k)].p};
            if (k + 1 < kTerraces) {
                along(o, northCut[size_t(k)].at, northCut[size_t(k + 1)].at);
                for (const glm::vec2& p : edges[size_t(k)]) o.push_back(p);
                along(o, southCut[size_t(k + 1)].at, southCut[size_t(k)].at);
            } else {
                along(o, northCut[size_t(k)].at, southCut[size_t(k)].at);
            }
            o.push_back(southCut[size_t(k)].p);
            if (k > 0)
                for (size_t i = edges[size_t(k - 1)].size() - 1; i-- > 1;) o.push_back(edges[size_t(k - 1)][i]);
            FortRecord r;
            r.shape = FortShape::Crag;
            r.trim = FortTrim_Ward;
            r.id = m.granite;
            r.fill = m.stone;
            r.cover = k < 4 ? m.dirt : m.grass;
            r.hi = Y(plan.levels[size_t(k)]);
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            for (const glm::vec2& q : o) {
                const glm::vec2 w = P(q.x, q.y);
                r.points.push_back(glm::vec3(w.x, w.y, 0.0f));
                ++r.corners;
                lo = glm::min(lo, w);
                hi = glm::max(hi, w);
            }
            float gLo = r.hi, gHi = r.hi;
            for (float z = lo.y; z <= hi.y; z += 1.0f)
                for (float x = lo.x; x <= hi.x; x += 1.0f)
                    if (OutlineDistance(r, glm::vec2(x, z)) < 1.5f) {
                        const float g = natural(glm::vec2(x, z));
                        gLo = std::min(gLo, g);
                        gHi = std::max(gHi, g);
                    }
            SetFortBounds(r, vs, lo - 1.0f, hi + 1.0f, gLo - 3.0f, gHi + 2.0f);
            plan.records.push_back(r);
        }
        // The road's last bend: from the end of the land's road to the outer gate, 1.25 m under the lowest terrace.
        const glm::vec2 end = LandSiteDirection(site.gate) * site.curtain[size_t(site.gate)] + E * LandSiteBridgeSpan(site);
        const glm::vec2 a(Dot(end, E), Dot(end, S));
        gateAt = Node(kNodes - 1) + (Node(0) - Node(kNodes - 1)) * kGateShare;
        gateLevel = -1.25f;
        const glm::vec2 g = gateAt;
        FortRecord r;
        r.shape = FortShape::Road;
        r.trim = FortTrim_EarthBank;
        r.id = m.granite;
        r.fill = m.stone;
        r.cover = m.dirt;
        r.half = 2.25f;
        r.height = 1.0f;
        r.length = 1.0f;
        // Outside, it runs on along the last 10 m of the land's road, so its banks never cover that road's end.
        std::vector<glm::vec2> line = {{g.x + 1.0f, g.y}, {g.x + 6.0f, g.y}};
        std::vector<float> h = {gateLevel, gateLevel};
        const auto level = [&](glm::vec2 p) { return natural(P(p.x, p.y)) - H0; };
        line.push_back(a);
        h.push_back(std::max(level(a), gateLevel - 0.125f * Length(a - line[1])));
        for (const LandRoad& road : map.roads)
            if (map.points[road.to].kind == LandPointKind::Castle && road.x.size() > 16)
                for (const size_t back : {size_t(5), size_t(10)}) {
                    const size_t i = road.x.size() - 1 - back;
                    const glm::vec2 q = land.origin + glm::vec2(road.x[i], road.z[i]) - summit;
                    line.push_back(glm::vec2(Dot(q, E), Dot(q, S)));
                    h.push_back(road.bed[i] - H0);
                }
        glm::vec2 lo(1.0e30f), hi(-1.0e30f);
        float yLo = 1.0e30f, yHi = -1.0e30f, gLo = 0.0f, gHi = 0.0f;
        for (size_t i = 0; i < line.size(); ++i) {
            const glm::vec2 w = P(line[i].x, line[i].y);
            r.points.push_back(glm::vec3(w.x, w.y, Y(h[i])));
            ++r.corners;
            lo = glm::min(lo, w);
            hi = glm::max(hi, w);
            yLo = std::min(yLo, Y(h[i]));
            yHi = std::max(yHi, Y(h[i]));
        }
        // Its banks run 1 m out for each metre the hill stands over the bed or under it.
        groundRange(lo - 10.0f, hi + 10.0f, gLo, gHi);
        const float reach = std::clamp(std::max(gHi - yLo, yHi - gLo) + r.half + 2.0f, 10.0f, 24.0f);
        groundRange(lo - reach, hi + reach, gLo, gHi);
        SetFortBounds(r, vs, lo - reach, hi + reach, std::min(gLo, yLo) - 2.0f, std::max(gHi, yHi) + 2.0f);
        // The road comes first: a terrace beside it keeps its own level.
        plan.records.insert(plan.records.begin(), r);
        plan.arrive = P3(a.x, h[2], a.y);
        plan.camp = plan.arrive;
        plan.walkFrom = plan.arrive;
        plan.gatePoint = P(g.x, g.y);
        plan.gateGround = Y(gateLevel);
        mark(FortPart::Site);
    }
}
