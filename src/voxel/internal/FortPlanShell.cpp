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

// Hollowkeep's shell on its spur (engine/docs/design/castle-siege.md "The castle on its hill"): the walls, the stairs, the
// gates, the towers and the keep. The frame, the terraces and the road are in FortPlanSite.cpp.

namespace vortex::voxel::fortplan {

    namespace {
        constexpr int kShieldA = 5, kShieldB = 7;   // the shield wall runs from corner 5 over 6 to 7
    }

    size_t FortPlanner::wall(glm::vec2 a, glm::vec2 b, float half, float walkA, float walkB, glm::vec2 out, float flat, uint8_t caps) {
        FortRecord r;
        r.shape = FortShape::Wall;
        r.a = P(a.x, a.y);
        r.b = P(b.x, b.y);
        r.half = half;
        r.lo = Y(walkA);
        r.hi = Y(walkB);
        r.out = Dir(out.x, out.y);
        r.flatA = r.flatB = flat;
        r.caps = caps;
        const float len = Length(r.b - r.a);
        const glm::vec2 d = (r.b - r.a) / len;
        float low = 1.0e30f;
        for (float t = -half; t <= len + half + 0.25f; t += 0.5f)
            for (const float s : {-half - 0.5f, 0.0f, half + 1.0f, half + kBatterMax + 1.25f}) low = std::min(low, ground(r.a + d * std::min(t, len + half) + r.out * s));
        const float reach = half + kBatterMax + 1.25f + vs;
        SetFortBounds(r, vs, glm::min(r.a, r.b) - reach, glm::max(r.a, r.b) + reach, low - kFoundation - 1.0f, std::max(r.lo, r.hi) + kParapet + kMerlon + 1.5f);
        plan.records.push_back(r);
        return plan.records.size() - 1;
    }

    glm::vec2 FortPlanner::OutOf(glm::vec2 a, glm::vec2 b) {
        const glm::vec2 d = (b - a) / Length(b - a);
        return glm::vec2(-d.y, d.x) * (Cross(b - a, glm::vec2(0.0f, -2.0f) - a) > 0.0f ? -1.0f : 1.0f);
    }

    void FortPlanner::Walls() {
        // The retaining wall of each terrace: battered masonry with a plain parapet at the upper terrace's edge. The second
        // and the fourth are the ward walls: they stand 5.5 m over the terrace behind them and part the castle in 3 wards.
        for (int k = 1; k < kTerraces; ++k) {
            const std::vector<glm::vec2>& e = edges[size_t(k - 1)];
            const bool ward = k == kWardEdgeA || k == kWardEdgeB;
            const float top = plan.levels[size_t(k)] + (ward ? kWardWalk : 0.0f);
            for (size_t j = 0; j + 1 < e.size(); ++j) {
                const glm::vec2 d = (e[j + 1] - e[j]) / Length(e[j + 1] - e[j]);
                edgeWalls[size_t(k - 1)].push_back(wall(e[j], e[j + 1], ward ? 1.0f : 0.6f, top, top, glm::vec2(d.y, -d.x), 0.0f, ward ? kWallPlainFace : kWallTerrace));
            }
            mark(ward ? FortPart::InnerWall : FortPart::Terraces);
        }
        // The curtain: straight walks from corner to corner that rise with the hill, each high enough over the ground on
        // both its sides; the shield wall uphill is thicker and higher.
        std::vector<float>& walk = nodeWalk;
        const auto over = [](int i) { return i >= kShieldA && i < kShieldB ? 11.0f : 7.0f; };
        const auto need = [&](int i, float t) {
            const glm::vec2 a = Node(i), e = Node(i + 1) - a, d = e / Length(e), n(d.y, -d.x);
            float g = -1.0e30f;
            for (const float s : {-3.0f, -1.5f, 0.0f, 1.5f, 3.0f}) {
                const glm::vec2 p = a + d * t + n * s;
                g = std::max(g, ground(P(p.x, p.y)) - H0);
            }
            return g + over(i);
        };
        for (int i = 0; i < kNodes; ++i) {
            const int before = (i + kNodes - 1) % kNodes;
            walk.push_back(std::max(need(i, 0.0f), need(before, Length(Node(i) - Node(before)))));
        }
        for (int pass = 0; pass < 8; ++pass)
            for (int i = 0; i < kNodes; ++i) {
                const size_t a = size_t(i), b = size_t((i + 1) % kNodes);
                const float len = Length(Node(i + 1) - Node(i));
                for (float t = 2.0f; t < len; t += 2.0f) {
                    const float u = t / len, miss = need(i, t) - (walk[a] * (1.0f - u) + walk[b] * u);
                    if (miss <= 0.0f) continue;
                    const float share = miss / (u * u + (1.0f - u) * (1.0f - u));
                    walk[a] += share * (1.0f - u);
                    walk[b] += share * u;
                }
                // A walk a player can climb: at most 1 in 2 between the towers.
                const float most = 0.5f * (len - 2.0f * kTowerFlat);
                walk[a] = std::max(walk[a], walk[b] - most);
                walk[b] = std::max(walk[b], walk[a] - most);
            }
        for (float& w : walk) w = std::ceil(w * 4.0f) * 0.25f;
        for (int i = 0; i < kNodes; ++i) {
            const glm::vec2 a = Node(i), b = Node(i + 1);
            const bool shield = i >= kShieldA && i < kShieldB;
            const size_t w = wall(a, b, shield ? 2.0f : 1.25f, walk[size_t(i)], walk[size_t((i + 1) % kNodes)], OutOf(a, b), kTowerFlat, kWallPlainFace);
            if (i == kNodes - 1) gateWall = w;
            mark(shield ? FortPart::KeepWall : FortPart::Curtain);
        }
    }

    void FortPlanner::stair(int k, size_t j, float at, float climb, float off, float half, float landing) {
        const std::vector<glm::vec2>& e = edges[size_t(k - 1)];
        const glm::vec2 a = e[j], d = (e[j + 1] - a) / Length(e[j + 1] - a), n(d.y, -d.x);
        const float lower = plan.levels[size_t(k - 1)], rise = plan.levels[size_t(k)] - lower;
        const auto on = [&](float t, float s) { return a + d * t + n * s; };
        const int steps = std::max(1, int(std::lround(rise / 0.25f)) - 1);
        constexpr float kGoing = 0.375f;
        for (int i = 0; i < steps; ++i) {
            const float t1 = at - climb * (landing + kGoing * float(steps - i)), t2 = t1 + climb * kGoing;
            beam(on(t1, off), on(t2, off), half, lower - 0.75f, lower + 0.25f * float(i + 1), m.ashlar, 0.0f);
        }
        const float t0 = at - climb * (landing + kGoing * float(steps)), side = off + half - 0.15f;
        beam(on(t0, side), on(at - climb * landing, side), 0.15f, lower, lower + 1.0f, m.ashlar, rise);
        // The landing, its parapet on the open sides, and the way over the wall's edge.
        beam(on(at, -1.0f), on(at, off + half), landing, lower - 0.75f, lower + rise, m.ashlar, 0.0f);
        beam(on(at - landing, side), on(at + landing, side), 0.15f, lower + rise, lower + rise + 1.0f, m.ashlar, 0.0f);
        const float end = at + climb * (landing - 0.15f);
        beam(on(end, 0.6f), on(end, off + half), 0.15f, lower + rise, lower + rise + 1.0f, m.ashlar, 0.0f);
    }

    void FortPlanner::arch(glm::vec2 at, glm::vec2 n, float from, float to, float half, float floor) {
        static constexpr float kRise[][2] = {{1.0f, 2.5f}, {0.92f, 2.9f}, {0.75f, 3.25f}, {0.45f, 3.5f}};
        for (const auto& [share, head] : kRise) beam(at + n * from, at + n * to, half * share, floor, floor + head, 0, 0.0f);
    }

    void FortPlanner::Stairs() {
        // The ways from terrace to terrace: each stair runs along the foot of the retaining wall it climbs; they change
        // ends, so the way up winds through every terrace.
        const auto segmentAt = [&](int k, float z) {
            const std::vector<glm::vec2>& e = edges[size_t(k - 1)];
            size_t j = 0;
            while (j + 2 < e.size() && e[j + 1].y <= z) ++j;
            return j;
        };
        for (const int k : {1, 3, 5, 6}) {
            const size_t j = segmentAt(k, 10.0f);
            const std::vector<glm::vec2>& e = edges[size_t(k - 1)];
            const float at = Length(e[j + 1] - e[j]) - 2.0f;
            FortRecord& w = plan.records[edgeWalls[size_t(k - 1)][j]];
            w.gapLo = at - 1.25f;
            w.gapHi = at + 1.25f;
            stair(k, j, at, 1.0f, 2.6f, 1.0f, 1.25f);
        }
        mark(FortPart::Stairs);
        // The streets: a paved way along each terrace's parapet.
        for (int k = 1; k < kTerraces; ++k) {
            const std::vector<glm::vec2>& e = edges[size_t(k - 1)];
            const float top = plan.levels[size_t(k)], in = k == kWardEdgeA || k == kWardEdgeB ? 2.5f : 2.1f;
            for (size_t j = 0; j + 1 < e.size(); ++j) {
                const glm::vec2 d = (e[j + 1] - e[j]) / Length(e[j + 1] - e[j]), n(d.y, -d.x);
                beam(e[j] - n * in, e[j + 1] - n * in, 1.5f, top - 0.25f, top, m.gravel, 0.0f);
            }
            const glm::vec2 mid = e[e.size() / 2];
            plan.walkTargets.push_back(P3(mid.x - 2.5f, top, mid.y));
        }
        mark(FortPart::Terraces);
        // The ward gates: a stair to a landing between 2 gate towers, an arch through the wall at the upper terrace's level.
        for (const int k : {kWardEdgeA, kWardEdgeB}) {
            const size_t j = segmentAt(k, -12.0f);
            const std::vector<glm::vec2>& e = edges[size_t(k - 1)];
            const glm::vec2 d = (e[j + 1] - e[j]) / Length(e[j + 1] - e[j]), n(d.y, -d.x);
            constexpr float kAt = 2.0f;
            stair(k, j, kAt, -1.0f, 5.0f, 1.25f, 1.75f);
            const glm::vec2 c = e[j] + d * kAt;
            const float top = plan.levels[size_t(k)];
            for (const float s : {-4.25f, 4.25f}) {
                const size_t t = block(FortBlock::GateTower, c + d * s, n, 2.5f, top, top + kWardWalk + 5.0f);
                walkDoor(t, c + d * s, d, top + kWardWalk);
                walkDoor(t, c + d * s, -d, top + kWardWalk);
                towerRoof(t, FortBlock::GateTower, 3.0f);
            }
            arch(c, n, -1.5f, 2.5f, 1.5f, top);
            const glm::vec2 in = c - n * 3.0f;
            plan.walkTargets.push_back(P3(in.x, top, in.y));
            if (k == kWardEdgeB) plan.innerGate = P(c.x, c.y);
        }
        mark(FortPart::Gatehouse);
    }

    void FortPlanner::towerRoof(size_t bi, FortBlock footprint, float half) {
        const FortRecord t = plan.records[bi];
        const float reach = half * (std::abs(t.b.x) + std::abs(t.b.y)) + 0.5f + vs;
        plan.records.push_back(FortConeRecord(t.a, t.b, footprint, half, t.hi + kParapet + kMerlon, 2.0f, m.slate, reach, vs));
    }

    void FortPlanner::Blocks() {
        // A tower on every corner of the curtain, its back to the castle; the 2 at the shield wall's ends are larger.
        for (int i = 0; i < kNodes; ++i) {
            const glm::vec2 c = Node(i), before = Node(i - 1), after = Node(i + 1);
            glm::vec2 out = OutOf(before, c) + OutOf(c, after);
            out = out / Length(out);
            const bool large = i == kShieldA || i == kShieldB;
            const float half = large ? 4.5f : 3.5f, walk = nodeWalk[size_t(i)];
            const glm::vec2 back = c - out * (half + 1.5f);
            const float floor = std::min(ground(P(back.x, back.y)) - H0, walk - 3.25f);
            const size_t t = block(FortBlock::Tower, c, out, half, std::round(floor * 4.0f) * 0.25f, walk + (large ? 10.0f : 6.0f));
            walkDoor(t, c, (after - c) / Length(after - c), walk);
            walkDoor(t, c, (before - c) / Length(before - c), walk);
            towerRoof(t, FortBlock::Tower, half + 0.25f);
        }
        mark(FortPart::Towers);
        // The outer gate: 2 gate towers at the road's end, the arch between them and a ramp up to the lowest terrace.
        const glm::vec2 a = Node(kNodes - 1), b = Node(0), d = (b - a) / Length(b - a), n = OutOf(a, b);
        const float walk = FortWalk(plan.records[gateWall], Length(gateAt - a)) - H0;
        for (const float s : {-4.5f, 4.5f}) {
            const size_t t = block(FortBlock::GateTower, gateAt + d * s, n, 2.5f, 0.0f, walk + 6.0f);
            plan.records[t].trim = FortTrim_Machicolations;
            towerRoof(t, FortBlock::GateTower, 3.25f);
        }
        beam(gateAt - n * 7.5f, gateAt - n * 1.25f, 1.75f, gateLevel, 2.5f, 0, 0.0f);
        beam(gateAt - n * 7.5f, gateAt - n * 1.25f, 1.75f, -1.75f, 0.0f, m.stone, gateLevel);
        arch(gateAt, n, -1.5f, 3.0f, 1.75f, gateLevel);
        beam(gateAt - n * 1.25f, gateAt + n * 3.0f, 1.75f, gateLevel - 0.5f, gateLevel, m.stone, 0.0f);
        mark(FortPart::GateTowers);
        plan.walkTargets.push_back(P3(gateAt.x - 10.0f, 0.0f, gateAt.y));
    }

    void FortPlanner::KeepTower() {
        // The keep stands on the highest terrace's edge: its back half on that terrace, its front foot a storey down.
        const float top = plan.levels.back();
        const size_t k = block(FortBlock::Keep, {kKeepX, kKeepZ}, southOut, 8.0f, top, top + 22.0f);
        plan.records[k].trim = FortTrim_Machicolations;
        const glm::vec2 axis = plan.records[k].b, side(-axis.y, axis.x);
        const auto roof = [&](glm::vec2 c, float half, float eave, float pitch) {
            const float reach = half * (std::abs(axis.x) + std::abs(axis.y)) + 0.5f + vs;
            plan.records.push_back(FortConeRecord(c, axis, FortBlock::Keep, half, eave, pitch, m.slate, reach, vs));
        };
        roof(plan.keep, 2.25f, Y(top + 22.0f), 2.75f);
        for (const float du : {-6.75f, 6.75f})
            for (const float dv : {-6.75f, 6.75f}) roof(plan.keep + axis * du + side * dv, 1.5f, Y(top + 22.0f) + 2.5f + kMerlon, 2.0f);
        mark(FortPart::Keep);
        plan.walkTargets.push_back(P3(kKeepX, top, kKeepZ + 2.0f));
        plan.fallbackSpawn = P3(kKeepX, top, kKeepZ + 2.0f);
        unpin();
    }
}
