module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <initializer_list>
#include <optional>
#include <queue>
#include <string>
#include <utility>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The smugglers' country (engine/docs/design/enemies.md "[foe-4] as built"): the camps and the lookouts of the
// eastern forest band, and the loop of worn trail that joins them. A pure function of the map, as the structures: every
// machine plans the same camps and the same loop, so the generator keeps its trees off the trail on both sides of a
// session. Only +, -, *, /, sqrt and floor on floats decide it.

namespace vortex::voxel {

    using namespace landbuild;

    namespace {
        // The band, in metres from the village point: the forest east of the castle and the village.
        constexpr glm::vec2 kBandMin(180.0f, -160.0f), kBandMax(450.0f, 120.0f);
        constexpr float kCell = 4.0f;             // the trail search's cells
        constexpr float kCampApart = 60.0f;       // between two camps
        constexpr float kEdgeInside = 25.0f;      // a camp's distance into the forest
        constexpr float kCampRelief = 1.5f;       // the ground's relief over a camp
        constexpr float kGather = 7.0f;           // from a camp's fire to the trail's stop at its open side
        constexpr float kLookoutApart = 40.0f;    // a lookout from every camp
        constexpr float kRoadClear = 20.0f;       // the trail from a road's middle
        constexpr float kTrailGrade = 0.5f;       // its steepest rise per metre
        constexpr float kTrailHalf = 0.8f;        // half the worn ground's width
        constexpr int kLeastCamps = 3;
        constexpr float kMaskPerMetre = 2.0f;
        /// Where the camps go, as fractions of the band: one for each corner, so the loop goes all round it.
        constexpr std::array<glm::vec2, 4> kCampAims = {{{0.85f, 0.20f}, {0.85f, 0.80f}, {0.33f, 0.85f}, {0.33f, 0.15f}}};
        /// Where the lookouts go along the band's western edge: one toward the castle road, one toward the village.
        constexpr std::array<float, 2> kLookoutAims = {0.30f, 0.65f};
        constexpr float kLookoutDepth = 40.0f;

        constexpr int kDx[8] = {1, -1, 0, 0, 1, 1, -1, -1}, kDz[8] = {0, 0, 1, -1, 1, -1, 1, -1};

        float Dist(glm::vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

        LandBiome BiomeAt(const LandMap& map, glm::vec2 origin, glm::vec2 p) {
            const int x = int(std::floor((p.x - origin.x) / map.cellSize)), z = int(std::floor((p.y - origin.y) / map.cellSize));
            return x >= 0 && z >= 0 && x < map.width && z < map.height ? LandBiome(map.biomes[map.Index(x, z)]) : LandBiome::Sea;
        }
        bool Wooded(LandBiome b) { return b == LandBiome::Forest || b == LandBiome::DarkForest; }

        /// A closed line resampled at a whole number of equal steps of about 1 m; `step` is their length.
        std::vector<glm::vec2> Resampled(const std::vector<glm::vec2>& line, float& step) {
            float length = 0.0f;
            for (size_t k = 0; k < line.size(); ++k) length += Dist(line[(k + 1) % line.size()] - line[k]);
            const int n = std::max(1, int(std::floor(length + 0.5f)));
            step = length / float(n);
            std::vector<glm::vec2> out;
            out.reserve(size_t(n));
            size_t k = 0;
            float done = 0.0f, piece = Dist(line[1 % line.size()] - line[0]);
            for (int i = 0; i < n; ++i) {
                const float s = step * float(i);
                while (done + piece < s && k + 1 < line.size()) {
                    done += piece;
                    ++k;
                    piece = Dist(line[(k + 1) % line.size()] - line[k]);
                }
                const float t = piece > 1.0e-6f ? std::min(1.0f, (s - done) / piece) : 0.0f;
                out.push_back(line[k] + (line[(k + 1) % line.size()] - line[k]) * t);
            }
            return out;
        }
    }

    bool SmugglerRoute::OnTrail(float x, float z) const {
        if (mask.empty()) return false;
        const int i = int(std::floor(x * kMaskPerMetre)) - maskMin.x, j = int(std::floor(z * kMaskPerMetre)) - maskMin.y;
        if (i < 0 || j < 0 || i >= maskSize.x || j >= maskSize.y) return false;
        const size_t bit = size_t(j) * size_t(maskSize.x) + size_t(i);
        return (mask[bit >> 3] >> (bit & 7u) & 1u) != 0u;
    }

    uint64_t SmugglerRouteHash(const SmugglerRoute& route) {
        HashStream hs(0x736d7567ull ^ route.points.size());
        hs.PutFloat(route.step);
        for (const glm::vec3& p : route.points)
            for (const float f : {p.x, p.y, p.z}) hs.PutFloat(f);
        for (const SmugglerStop& s : route.stops) {
            hs.Put(uint64_t(s.point) | uint64_t(s.camp) << 32);
            for (const float f : {s.middle.x, s.middle.y, s.middle.z, s.facing.x, s.facing.y}) hs.PutFloat(f);
        }
        return hs.Value();
    }

    void PlanSmugglers(const LandMap& map, const LandGeneratorSettings& land, LandStructures& out) {
        out.smugglers = SmugglerRoute{};
        const glm::vec2 origin = land.origin;
        std::optional<glm::vec2> village;
        for (const LandPoint& p : map.points)
            if (p.kind == LandPointKind::Village) village = origin + glm::vec2(p.x, p.z);
        if (!village) return;
        SmugglerRoute route;
        route.min = *village + kBandMin;
        route.max = *village + kBandMax;
        const glm::vec2 mapMax = origin + glm::vec2(float(map.width), float(map.height)) * map.cellSize;
        if (route.min.x < origin.x + kEdgeInside || route.min.y < origin.y + kEdgeInside || route.max.x > mapMax.x - kEdgeInside ||
            route.max.y > mapMax.y - kEdgeInside)
            return;
        const auto ground = [&](glm::vec2 p) { return LandHeight(map, land, p.x, p.y); };

        // The cells a trail may use: forest, dry, clear of every placed structure and of the roads.
        const glm::ivec2 size(glm::floor((route.max - route.min) / kCell));
        const auto at = [&](int i, int j) { return route.min + (glm::vec2(float(i), float(j)) + 0.5f) * kCell; };
        const auto index = [&](int i, int j) { return size_t(j) * size_t(size.x) + size_t(i); };
        struct Bounds {
            glm::vec2 lo, hi;
        };
        const auto boundsOf = [&](const LandStructureSite& s) {
            return Bounds{glm::vec2(float(s.min.x), float(s.min.z)) * land.voxelSize, glm::vec2(float(s.max.x), float(s.max.z)) * land.voxelSize};
        };
        std::vector<Bounds> taken;
        for (const LandStructureSite& s : out.sites) taken.push_back(boundsOf(s));
        const auto meets = [&](glm::vec2 lo, glm::vec2 hi, float margin) {
            for (const Bounds& b : taken)
                if (lo.x < b.hi.x + margin && hi.x > b.lo.x - margin && lo.y < b.hi.y + margin && hi.y > b.lo.y - margin) return true;
            return false;
        };
        std::vector<glm::vec2> roads;
        for (const LandRoad& r : map.roads)
            for (size_t k = 0; k < r.x.size(); k += 2) {
                const glm::vec2 p = origin + glm::vec2(r.x[k], r.z[k]);
                if (p.x > route.min.x - kRoadClear && p.x < route.max.x + kRoadClear && p.y > route.min.y - kRoadClear && p.y < route.max.y + kRoadClear)
                    roads.push_back(p);
            }
        const auto nearRoad = [&](glm::vec2 p, float margin) {
            for (const glm::vec2& r : roads)
                if (Dist(r - p) < margin) return true;
            return false;
        };
        const auto dry = [&](glm::vec2 p, float reach) {
            for (const glm::vec2 o : {glm::vec2(0.0f), glm::vec2(reach, 0.0f), glm::vec2(-reach, 0.0f), glm::vec2(0.0f, reach), glm::vec2(0.0f, -reach)})
                if (LandWaterLevel(map, land, p.x + o.x, p.y + o.y) > kNoLandWater) return false;
            return true;
        };
        std::vector<float> height(size_t(size.x) * size_t(size.y));
        std::vector<uint8_t> open(height.size(), 0);
        for (int j = 0; j < size.y; ++j)
            for (int i = 0; i < size.x; ++i) {
                const glm::vec2 p = at(i, j);
                height[index(i, j)] = ground(p);
                open[index(i, j)] = Wooded(BiomeAt(map, origin, p)) && height[index(i, j)] >= 2.0f && dry(p, kCell) && !meets(p, p, 6.0f) &&
                                    !nearRoad(p, kRoadClear + kCell);
            }

        // The camps: for each corner of the band the levelest clearing near its aim, well inside the forest.
        const Rule& rule = kRules[size_t(LandStructureKind::SmugglersCamp)];
        const glm::vec2 middle = (route.min + route.max) * 0.5f;
        const glm::vec2 band = route.max - route.min;
        struct Camp {
            glm::vec2 at;
            int turn;
        };
        std::vector<Camp> camps;
        for (const glm::vec2& aim : kCampAims) {
            const glm::vec2 target = route.min + band * aim;
            float best = 1.0e30f;
            glm::vec2 where(0.0f);
            for (int j = 0; j < size.y; ++j)
                for (int i = 0; i < size.x; ++i) {
                    if (!open[index(i, j)]) continue;
                    const glm::vec2 p = glm::floor(at(i, j) * 2.0f) * 0.5f;
                    const float away = Dist(p - target);
                    if (away >= best || away > 70.0f) continue;
                    if (p.x - route.min.x < kEdgeInside || route.max.x - p.x < kEdgeInside || p.y - route.min.y < kEdgeInside || route.max.y - p.y < kEdgeInside)
                        continue;
                    if (meets(p - glm::vec2(rule.halfU), p + glm::vec2(rule.halfU), 12.0f)) continue;
                    bool fits = true;
                    for (const Camp& c : camps) fits = fits && Dist(c.at - p) >= kCampApart;
                    for (int k = 0; k < 8 && fits; ++k) {
                        const glm::vec2 way = glm::vec2(float(kDx[k]), float(kDz[k])) * (k < 4 ? 1.0f : 0.70710678f);
                        fits = Wooded(BiomeAt(map, origin, p + way * kEdgeInside)) && dry(p + way * 10.0f, 0.0f);
                    }
                    if (!fits) continue;
                    float lo = 1.0e30f, hi = -1.0e30f;
                    for (float z = -rule.bodyV; z <= rule.bodyV + 0.01f && hi - lo <= kCampRelief; z += 1.0f)
                        for (float x = -rule.bodyU; x <= rule.bodyU + 0.01f; x += 1.0f) {
                            const float g = ground(p + glm::vec2(x, z));
                            lo = std::min(lo, g);
                            hi = std::max(hi, g);
                        }
                    const float score = away + 12.0f * (hi - lo);
                    if (hi - lo > kCampRelief || score >= best) continue;
                    best = score;
                    where = p;
                }
            if (best >= 1.0e29f) continue;
            // Its open side to the middle of the band: the trail comes in there.
            const glm::vec2 d = middle - where;
            const int turn = std::abs(d.x) >= std::abs(d.y) ? (d.x >= 0.0f ? 0 : 2) : (d.y >= 0.0f ? 1 : 3);
            camps.push_back({where, turn});
        }
        if (int(camps.size()) < kLeastCamps) return;
        int cluster = -1;
        for (const LandStructureSite& s : out.sites) cluster = std::max(cluster, s.cluster);
        const uint32_t seed = Hash32(land.seed * 0x9e3779b9u + 0x736d7567u);
        std::vector<SmugglerStop> stops;
        const size_t placed = out.sites.size();
        for (size_t n = 0; n < camps.size(); ++n) {
            LandStructureSite site = PlanLandStructureAt(map, land, LandStructureKind::SmugglersCamp, camps[n].at, camps[n].turn, Hash32(seed + uint32_t(n)));
            site.role = LandRole::Smuggler;
            site.cluster = ++cluster;
            SmugglerStop stop;
            stop.camp = true;
            stop.site = int(out.sites.size());
            stop.middle = glm::vec3(site.at.x, ground(site.at), site.at.y);
            const glm::vec2 front = Turned(site.turn, {1.0f, 0.0f});
            stop.at = glm::vec3(site.at.x + front.x * kGather, 0.0f, site.at.y + front.y * kGather);
            stop.facing = -front;
            stops.push_back(stop);
            taken.push_back(boundsOf(site));
            out.sites.push_back(std::move(site));
        }
        for (int j = 0; j < size.y; ++j)
            for (int i = 0; i < size.x; ++i) open[index(i, j)] = open[index(i, j)] && !meets(at(i, j), at(i, j), 2.0f);

        // The lookouts: at the western edge, where the ground falls away most toward the grassland.
        for (const float aim : kLookoutAims) {
            const float z = route.min.y + band.y * aim;
            float best = 1.0e30f;
            glm::vec2 where(0.0f);
            for (int j = 0; j < size.y; ++j)
                for (int i = 1; i < size.x && kCell * float(i) < kLookoutDepth; ++i) {
                    const glm::vec2 p = at(i, j);
                    if (!open[index(i, j)] || std::abs(p.y - z) > 45.0f) continue;
                    bool fits = true;
                    for (const SmugglerStop& s : stops) fits = fits && Dist(glm::vec2(s.middle.x, s.middle.z) - p) >= kLookoutApart;
                    if (!fits) continue;
                    const float fall = height[index(i, j)] - ground(p - glm::vec2(30.0f, 0.0f));
                    const float score = 0.2f * (p.x - route.min.x) + 0.1f * std::abs(p.y - z) - fall;
                    if (score >= best) continue;
                    best = score;
                    where = p;
                }
            if (best >= 1.0e29f) continue;
            SmugglerStop stop;
            stop.camp = false;
            stop.at = stop.middle = glm::vec3(where.x, ground(where), where.y);
            stop.facing = glm::vec2(-1.0f, 0.0f);
            stops.push_back(stop);
        }

        // One loop: the stops in their order round the middle of them all (an exact turn test, no angle), from the camp
        // farthest from the village.
        glm::vec2 hub(0.0f);
        for (const SmugglerStop& s : stops) hub += glm::vec2(s.at.x, s.at.z);
        hub /= float(stops.size());
        std::stable_sort(stops.begin(), stops.end(), [&](const SmugglerStop& a, const SmugglerStop& b) {
            const glm::vec2 u = glm::vec2(a.at.x, a.at.z) - hub, v = glm::vec2(b.at.x, b.at.z) - hub;
            const int hu = u.y < 0.0f || (u.y == 0.0f && u.x < 0.0f) ? 1 : 0, hv = v.y < 0.0f || (v.y == 0.0f && v.x < 0.0f) ? 1 : 0;
            return hu != hv ? hu < hv : u.x * v.y - u.y * v.x > 0.0f;
        });
        size_t first = 0;
        float farthest = -1.0f;
        for (size_t n = 0; n < stops.size(); ++n) {
            const float d = Dist(glm::vec2(stops[n].at.x, stops[n].at.z) - *village);
            if (!stops[n].camp || d <= farthest) continue;
            farthest = d;
            first = n;
        }
        std::rotate(stops.begin(), stops.begin() + std::ptrdiff_t(first), stops.end());

        // The legs: A* over the cells, dear on slopes and on ground another leg uses, and a slow noise so that the trail
        // wanders as a walked one does.
        std::vector<uint8_t> used(open.size(), 0);
        const auto cellOf = [&](glm::vec2 p) {
            float best = 1.0e30f;
            size_t cell = 0;
            for (int j = 0; j < size.y; ++j)
                for (int i = 0; i < size.x; ++i) {
                    const float d = Dist(at(i, j) - p);
                    if (!open[index(i, j)] || d >= best) continue;
                    best = d;
                    cell = index(i, j);
                }
            return cell;
        };
        std::vector<glm::vec2> line;
        for (size_t n = 0; n < stops.size(); ++n) {
            const SmugglerStop& nextStop = stops[(n + 1) % stops.size()];
            const glm::vec2 from(stops[n].at.x, stops[n].at.z), to(nextStop.at.x, nextStop.at.z);
            const size_t start = cellOf(from), goal = cellOf(to);
            const glm::vec2 goalAt = at(int(goal % size_t(size.x)), int(goal / size_t(size.x)));
            std::vector<float> cost(open.size(), 1.0e30f);
            std::vector<uint32_t> before(open.size(), UINT32_MAX);
            std::vector<uint8_t> done(open.size(), 0);
            using Item = std::pair<float, uint32_t>;
            std::priority_queue<Item, std::vector<Item>, std::greater<Item>> queue;
            cost[start] = 0.0f;
            queue.push({0.0f, uint32_t(start)});
            while (!queue.empty()) {
                const uint32_t c = queue.top().second;
                queue.pop();
                if (done[c]) continue;
                done[c] = 1;
                if (c == goal) break;
                const int ci = int(c % uint32_t(size.x)), cj = int(c / uint32_t(size.x));
                for (int k = 0; k < 8; ++k) {
                    const int ni = ci + kDx[k], nj = cj + kDz[k];
                    if (ni < 0 || nj < 0 || ni >= size.x || nj >= size.y) continue;
                    const size_t next = index(ni, nj);
                    if (!open[next] || done[next]) continue;
                    const float length = kCell * (k < 4 ? 1.0f : 1.41421356f);
                    const float grade = std::abs(height[next] - height[c]) / length;
                    if (grade > kTrailGrade) continue;
                    const glm::vec2 p = at(ni, nj);
                    const float wander = math::ValueNoise2(seed, 0x7472, p.x / 24.0f, p.y / 24.0f);
                    const float total = cost[c] + length * (1.0f + 12.0f * grade * grade + 2.0f * wander + (used[next] ? 3.0f : 0.0f));
                    if (total >= cost[next]) continue;
                    cost[next] = total;
                    before[next] = c;
                    queue.push({total + Dist(goalAt - p), uint32_t(next)});
                }
            }
            if (start != goal && before[goal] == UINT32_MAX) {
                // A stop the trail cannot reach: no gang lives here.
                out.sites.resize(placed);
                return;
            }
            std::vector<glm::vec2> leg;
            for (uint32_t c = uint32_t(goal); c != UINT32_MAX; c = before[c]) {
                leg.push_back(at(int(c % uint32_t(size.x)), int(c / uint32_t(size.x))));
                used[c] = 1;
            }
            line.push_back(from);
            for (size_t k = leg.size(); k-- > 0;)
                if (Dist(leg[k] - from) > kCell && Dist(leg[k] - to) > kCell) line.push_back(leg[k]);
        }
        // Rounded: 2 passes of the mean over 4 m each way, then whole steps of about 1 m.
        line = Resampled(line, route.step);
        for (int pass = 0; pass < 2; ++pass) {
            const size_t n = line.size();
            std::vector<glm::vec2> smooth(n);
            for (size_t k = 0; k < n; ++k) {
                glm::vec2 sum(0.0f);
                for (size_t o = 0; o <= 8; ++o) sum += line[(k + n + o - 4) % n];
                smooth[k] = sum / 9.0f;
            }
            line = std::move(smooth);
        }
        line = Resampled(line, route.step);
        for (const glm::vec2& p : line) route.points.emplace_back(p.x, ground(p), p.y);
        uint32_t from = 0;
        for (SmugglerStop& s : stops) {
            // The trail's point nearest the stop, after the stop before it.
            float best = 1.0e30f;
            const uint32_t end = &s == &stops.front() ? std::min<uint32_t>(uint32_t(route.points.size()), 16u) : uint32_t(route.points.size());
            for (uint32_t k = from; k < end; ++k) {   // the loop closes at the first stop: its point lies at the line's start
                const float d = Dist(glm::vec2(route.points[k].x - s.at.x, route.points[k].z - s.at.z));
                if (d >= best) continue;
                best = d;
                s.point = k;
            }
            s.at = route.points[s.point];
            if (!s.camp) s.middle = s.at;
            from = s.point + 1;
        }
        route.stops = std::move(stops);

        // The worn ground, as bits.
        route.maskMin = glm::ivec2(glm::floor((route.min - 4.0f) * kMaskPerMetre));
        route.maskSize = glm::ivec2(glm::floor((route.max + 4.0f) * kMaskPerMetre)) - route.maskMin + 1;
        route.mask.assign((size_t(route.maskSize.x) * size_t(route.maskSize.y) + 7) / 8, 0);
        for (const glm::vec3& p : route.points) {
            const glm::vec2 xz(p.x, p.z);
            const glm::ivec2 lo = glm::ivec2(glm::floor((xz - kTrailHalf) * kMaskPerMetre)) - route.maskMin;
            const glm::ivec2 hi = glm::ivec2(glm::floor((xz + kTrailHalf) * kMaskPerMetre)) - route.maskMin;
            for (int j = std::max(lo.y, 0); j <= std::min(hi.y, route.maskSize.y - 1); ++j)
                for (int i = std::max(lo.x, 0); i <= std::min(hi.x, route.maskSize.x - 1); ++i) {
                    const glm::vec2 c = (glm::vec2(glm::ivec2(i, j) + route.maskMin) + 0.5f) / kMaskPerMetre;
                    if (Dist(c - xz) > kTrailHalf) continue;
                    const size_t bit = size_t(j) * size_t(route.maskSize.x) + size_t(i);
                    route.mask[bit >> 3] = uint8_t(route.mask[bit >> 3] | 1u << (bit & 7u));
                }
        }
        out.smugglers = std::move(route);
        if (!CheckSmugglerRoute(map, land, out).empty()) {   // a rounded corner left the rules: no gang rather than a lost one
            out.sites.resize(placed);
            out.smugglers = {};
        }
    }

    std::string CheckSmugglerRoute(const LandMap& map, const LandGeneratorSettings& land, const LandStructures& structures) {
        const SmugglerRoute& r = structures.smugglers;
        if (r.Empty()) return {};
        glm::vec2 village(0.0f);
        for (const LandPoint& p : map.points)
            if (p.kind == LandPointKind::Village) village = land.origin + glm::vec2(p.x, p.z);
        const auto inside = [&](const glm::vec3& p) { return p.x >= r.min.x && p.x <= r.max.x && p.z >= r.min.y && p.z <= r.max.y; };
        size_t camps = 0;
        for (size_t n = 0; n < r.stops.size(); ++n) {
            const SmugglerStop& s = r.stops[n];
            camps += s.camp ? 1u : 0u;
            if (!inside(s.at) || !inside(s.middle)) return std::format("stop {} lies outside the band", n);
            if (n > 0 && s.point <= r.stops[n - 1].point) return std::format("stop {} comes before stop {} on the trail", n, n - 1);
            for (size_t m = 0; m < n; ++m)
                if (s.camp && r.stops[m].camp && Dist(glm::vec2(s.middle.x - r.stops[m].middle.x, s.middle.z - r.stops[m].middle.z)) < kCampApart)
                    return std::format("camps {} and {} are under {} m apart", m, n, kCampApart);
        }
        if (camps < size_t(kLeastCamps)) return std::format("{} camps, at least {}", camps, kLeastCamps);
        for (size_t k = 0; k < r.points.size(); ++k) {
            const glm::vec3& p = r.points[k];
            const glm::vec3& q = r.points[(k + 1) % r.points.size()];
            const glm::vec2 xz(p.x, p.z);
            const std::string where = std::format("the trail at ({:.0f}, {:.0f})", p.x, p.z);
            if (!inside(p)) return where + " leaves the band";
            if (Dist(xz - village) < kBandMin.x) return where + " comes too near the village";
            if (!Wooded(BiomeAt(map, land.origin, xz))) return where + " leaves the forest";
            if (LandWaterLevel(map, land, p.x, p.z) > kNoLandWater) return where + " is under water";
            if (std::abs(q.y - p.y) > kTrailGrade * 1.5f * r.step) return where + " is too steep";
            if (map.site.placed && Dist(xz - land.origin - glm::vec2(map.site.x, map.site.z)) < 200.0f) return where + " enters the castle's event zone";
            for (const LandStructureSite& s : structures.sites) {
                const glm::vec2 lo = glm::vec2(float(s.min.x), float(s.min.z)) * land.voxelSize, hi = glm::vec2(float(s.max.x), float(s.max.z)) * land.voxelSize;
                if (p.x > lo.x - 0.5f && p.x < hi.x + 0.5f && p.z > lo.y - 0.5f && p.z < hi.y + 0.5f)
                    return where + std::format(" runs through a {}", LandStructureName(s.kind));
            }
        }
        return {};
    }
}

namespace vortex::voxel::landbuild {

    /// A smugglers' camp (enemies.md "[foe-4] as built"): a fire ring in the middle with room for six round it, a
    /// lean-to with bedrolls at the back, a hand cart with goods on one side, crates and kegs on the other, and a post
    /// with a crimson rag at the front, where the trail comes in (u > 0).
    void Builder::SmugglersCamp() {
        float lo = 0.0f, hi = 0.0f;
        Range(-5.0f, -5.0f, 5.0f, 5.0f, lo, hi);
        m_Site.ground = lo;
        const float bottom = lo - kFoundation;
        const uint8_t stone = Or(m.stone, m.stoneDark), cloth = Or(m.clothCrimson, m.planks), roof = Or(m.thatch, m.planks);
        const auto over = [&](float u0, float v0, float u1, float v1) {
            float a = 0.0f, b = 0.0f;
            Range(u0, v0, u1, v1, a, b);
            return b;
        };
        // The fire ring: a stone bed and 4 stones round charred wood. Its light burns only while the gang is home.
        {
            const float bed = over(-0.625f, -0.625f, 0.625f, 0.625f);
            Box(-0.625f, -0.625f, 0.625f, 0.625f, bottom, bed, stone);
            Box(-0.625f, -0.625f, 0.625f, -0.375f, bed, bed + 0.25f, stone);
            Box(-0.625f, 0.375f, 0.625f, 0.625f, bed, bed + 0.25f, stone);
            Box(-0.625f, -0.375f, -0.375f, 0.375f, bed, bed + 0.25f, stone);
            Box(0.375f, -0.375f, 0.625f, 0.375f, bed, bed + 0.25f, stone);
            Box(-0.375f, -0.375f, 0.375f, 0.375f, bed, bed + 0.125f, Or(m.charredWood, m.wood));
        }
        // The lean-to: 4 posts, 2 plates, a low gable over 3 bedrolls.
        {
            const float cu = -4.0f, eave = over(cu - 0.875f, -2.5f, cu + 0.875f, 2.5f) + 1.75f;
            for (const float u : {cu - 0.75f, cu + 0.75f}) {
                for (const float v : {-2.25f, 2.25f}) Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, bottom, eave, m.wood);
                Box(u - 0.125f, -2.5f, u + 0.125f, 2.5f, eave, eave + 0.25f, m.wood);
            }
            Gable(cu, 0.0f, 1.0f, 2.5f, eave + 0.25f, 0.8f, roof);
            for (const float v : {-1.5f, 0.0f, 1.5f}) {
                const float g = over(cu - 0.75f, v - 0.375f, cu + 0.5f, v + 0.375f);
                Box(cu - 0.75f, v - 0.375f, cu + 0.5f, v + 0.375f, g - 0.5f, g + 0.25f, v == 0.0f ? Or(m.clothOchre, roof) : roof);
            }
        }
        // The cart: a bed on an axle between 2 wheels, its shafts down on the ground, sacks on it.
        {
            const float g = over(-1.5f, 3.5f, 2.5f, 4.875f);
            for (const float v : {3.5f, 4.625f}) Box(-0.5f, v, 0.5f, v + 0.25f, g - 0.5f, g + 1.0f, m.wood);
            Box(-0.125f, 3.75f, 0.125f, 4.625f, g + 0.375f, g + 0.625f, m.wood);
            Box(-1.5f, 3.75f, 1.25f, 4.625f, g + 0.625f, g + 0.75f, m.planks);
            Box(-1.5f, 3.75f, -1.375f, 4.625f, g + 0.75f, g + 1.25f, m.planks);
            for (const float v : {3.75f, 4.5f}) Box(1.25f, v, 2.5f, v + 0.125f, g + 0.5f, g + 0.75f, m.wood);
            for (const float v : {3.75f, 4.5f}) Box(2.25f, v, 2.5f, v + 0.125f, g - 0.5f, g + 0.5f, m.wood);
            Box(-1.375f, 3.875f, -0.5f, 4.5f, g + 0.75f, g + 1.375f, Or(m.clothOchre, m.planks));
            Box(-0.5f, 3.75f, 0.75f, 4.625f, g + 0.75f, g + 1.125f, roof);
        }
        // Crates and kegs: each with its own foot in the ground.
        const auto crate = [&](float u, float v, float half, float tall, uint8_t id, uint8_t band) {
            const float g = over(u - half, v - half, u + half, v + half);
            Box(u - half, v - half, u + half, v + half, g - 0.5f, g + tall, id);
            Box(u - half, v - half, u + half, v + half, g + 0.5f * tall - 0.0625f, g + 0.5f * tall + 0.0625f, band);
            return g + tall;
        };
        crate(-1.25f, -4.25f, 0.5f, 1.0f, m.planks, m.wood);
        const float top = crate(0.0f, -4.25f, 0.5f, 1.0f, m.planks, m.wood);
        Box(-0.375f, -4.625f, 0.375f, -3.875f, top, top + 0.75f, m.planks);
        crate(1.375f, -4.25f, 0.375f, 0.875f, m.wood, m.iron);
        crate(2.375f, -4.0f, 0.375f, 0.875f, m.wood, m.iron);
        // The gang's mark at the way in.
        {
            const float g = over(4.25f, -3.25f, 4.5f, -3.0f);
            Box(4.25f, -3.25f, 4.5f, -3.0f, g - 1.0f, g + 2.75f, m.wood);
            Box(4.25f, -3.0f, 4.375f, -2.25f, g + 1.875f, g + 2.625f, cloth);
        }
    }
}
