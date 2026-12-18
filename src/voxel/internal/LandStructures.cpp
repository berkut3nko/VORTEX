module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The wayside structures (engine/docs/design/land.md "Wayside structures"). Each type is a small plan of Box, Beam and
// Roof records in the structure's own frame (u to its front, v to its left), turned in quarter turns into the world, so
// boxes stay boxes. Every record stands on a foundation 1.5 m under the footprint's lowest ground, or on another record,
// so nothing floats and a blast frees only what it cuts loose.
//
// This file is the planner that places the sites. The Builder is in LandBuilder.cppm, the names, the hash, the
// index and the stamp in LandStructuresIndex.cpp.

namespace vortex::voxel {

    using namespace landbuild;

    LandStructureSite PlanLandStructureAt(const LandMap& map, const LandGeneratorSettings& land, LandStructureKind kind, glm::vec2 at, int turn,
                                          uint32_t hash) {
        LandStructureSite site;
        site.kind = kind;
        site.at = glm::floor(at / land.voxelSize + 0.5f) * land.voxelSize;
        site.turn = turn & 3;
        site.hash = hash;
        Builder(map, land, site).Build(hash);
        return site;
    }

    LandStructures PlanLandStructures(const LandMap& map, const LandGeneratorSettings& land) {
        LandStructures out;
        const LandFine& fine = map.fine;
        if (fine.Empty()) return out;
        const glm::vec2 origin = land.origin;
        const float vs = land.voxelSize;
        const auto ground = [&](glm::vec2 p) { return LandHeight(map, land, p.x, p.y); };

        // What stays clear: Hollowkeep's site with 30 m round its curtain, its approach (the field, the bridge, the siege's
        // attacking spawn) 100 m out from the gate and 50 m either side, and the points of interest.
        glm::vec2 keep(0.0f), gate(0.0f), axis(0.0f);
        float castle = 0.0f;
        if (map.site.placed) {
            keep = origin + glm::vec2(map.site.x, map.site.z);
            for (const float r : map.site.curtain) castle = std::max(castle, r);
            castle += 30.0f;
            gate = keep + LandSiteDirection(map.site.gate) * map.site.curtain[size_t(map.site.gate)];
            axis = LandSiteGateAxis(map.site);
        }
        // Hollowkeep's plan reaches past that circle (its ring road, its camp, its ditch): every record's bounds stay 6 m
        // clear, and the approach is the plan's own, out from its outer gate.
        struct FortBox {
            glm::vec2 lo, hi;
        };
        std::vector<FortBox> fortBoxes;
        glm::vec2 fortGate(0.0f), fortAxis(0.0f);
        if (map.site.placed) {
            const FortPlan fort = PlanFort(map, land);
            for (const FortRecord& r : fort.records)
                fortBoxes.push_back({glm::vec2(float(r.min.x), float(r.min.z)) * vs - 6.0f, glm::vec2(float(r.max.x), float(r.max.z)) * vs + 6.0f});
            fortGate = fort.gatePoint;
            fortAxis = fort.axis;
        }
        // True when the box [lo, hi] (world metres) meets Hollowkeep or its approach.
        const auto meetsFort = [&](glm::vec2 lo, glm::vec2 hi) {
            if (!map.site.placed) return false;
            for (const FortBox& b : fortBoxes)
                if (lo.x < b.hi.x && hi.x > b.lo.x && lo.y < b.hi.y && hi.y > b.lo.y) return true;
            const glm::vec2 c = (lo + hi) * 0.5f, h = (hi - lo) * 0.5f, q = c - fortGate;
            const float reach = std::sqrt(h.x * h.x + h.y * h.y);
            const float along = q.x * fortAxis.x + q.y * fortAxis.y, across = q.x * -fortAxis.y + q.y * fortAxis.x;
            return along > -20.0f - reach && along < 100.0f + reach && std::abs(across) < 50.0f + reach;
        };
        struct Keepout {
            glm::vec2 at;
            float radius;
            bool village = false;   // the village point: the village's own lots stand inside it
        };
        std::vector<Keepout> points;
        for (const LandPoint& p : map.points) {
            float r = 15.0f;
            switch (p.kind) {
            case LandPointKind::Village: r = 50.0f; break;
            case LandPointKind::Landing: r = 30.0f; break;
            case LandPointKind::Cave: r = 30.0f; break;
            case LandPointKind::Landmark: r = 36.0f; break;   // the summit tower (summit-tower.md "The site")
            default: break;
            }
            points.push_back({origin + glm::vec2(p.x, p.z), r, p.kind == LandPointKind::Village});
        }
        if (map.cave.placed)
            for (int k = 0; k < 2; ++k) points.push_back({origin + glm::vec2(map.cave.x[k], map.cave.z[k]), 30.0f});
        std::vector<glm::vec2> road;
        for (const LandRoad& r : map.roads)
            for (size_t k = 0; k < r.x.size(); ++k) road.push_back(origin + glm::vec2(r.x[k], r.z[k]));
        const auto nearestRoad = [&](glm::vec2 c, glm::vec2& at) {
            float best = 1.0e30f;
            for (const glm::vec2& p : road) {
                const glm::vec2 d = p - c;
                const float d2 = d.x * d.x + d.y * d.y;
                if (d2 < best) {
                    best = d2;
                    at = p;
                }
            }
            return std::sqrt(best);
        };

        const float fx0 = origin.x + float(fine.x0) + kEdge, fx1 = origin.x + float(fine.x0 + fine.width) - kEdge;
        const float fz0 = origin.y + float(fine.z0) + kEdge, fz1 = origin.y + float(fine.z0 + fine.height) - kEdge;
        const uint32_t seed = Hash32(land.seed * 0x9e3779b9u + 0x73747275u);
        const auto cellOfMap = [&](glm::vec2 p, int& cx, int& cz) {
            cx = int(std::floor((p.x - origin.x) / map.cellSize));
            cz = int(std::floor((p.y - origin.y) / map.cellSize));
            return cx >= 0 && cz >= 0 && cx < map.width && cz < map.height;
        };
        const auto biomeAt = [&](glm::vec2 p) {
            int cx = 0, cz = 0;
            return cellOfMap(p, cx, cz) ? LandBiome(map.biomes[map.Index(cx, cz)]) : LandBiome::Sea;
        };
        const auto regionAt = [&](glm::vec2 p) {
            int cx = 0, cz = 0;
            return cellOfMap(p, cx, cz) ? int(map.regions[map.Index(cx, cz)]) : 0;
        };
        const auto riverAt = [&](glm::vec2 p) {
            int cx = 0, cz = 0;
            return cellOfMap(p, cx, cz) && map.waterKind[map.Index(cx, cz)] == WaterKind::River;
        };
        glm::vec2 village(1.0e9f);
        for (const LandPoint& p : map.points)
            if (p.kind == LandPointKind::Village) village = origin + glm::vec2(p.x, p.z);
        const auto villageDistance = [&](glm::vec2 c) {
            const glm::vec2 d = c - village;
            return std::sqrt(d.x * d.x + d.y * d.y);
        };
        static constexpr float kDir8[8][2] = {{1.0f, 0.0f},  {0.70710678f, 0.70710678f},   {0.0f, 1.0f},  {-0.70710678f, 0.70710678f},
                                              {-1.0f, 0.0f}, {-0.70710678f, -0.70710678f}, {0.0f, -1.0f}, {0.70710678f, -0.70710678f}};
        // The first water on 8 rays at 6, 12, 24 and 36 m: its distance (1e9 if none) and whether it is a river.
        const auto waterNear = [&](glm::vec2 c, bool& river) {
            river = false;
            for (const float r : {6.0f, 12.0f, 24.0f, 36.0f})
                for (const auto& d : kDir8) {
                    const glm::vec2 q = c + glm::vec2(d[0], d[1]) * r;
                    if (LandWaterLevel(map, land, q.x, q.y) > kNoLandWater) {
                        river = riverAt(q);
                        return r;
                    }
                }
            return 1.0e9f;
        };

        // The land's features every 10 m (settlements.md "The land's features").
        struct Spot {
            glm::vec2 at;
            float relief = 0.0f, rise = 0.0f, road = 0.0f, water = 0.0f, village = 0.0f;
            bool river = false;
            int wood = 0;
            LandBiome biome = LandBiome::Grassland;
            int region = 0;
            uint32_t hash = 0;
        };
        std::vector<glm::vec2> roadEvery2;
        for (size_t k = 0; k < road.size(); k += 2) roadEvery2.push_back(road[k]);
        std::vector<Spot> spots;
        constexpr float kStep = 10.0f;
        for (int j = 0; fz0 + kStep * float(j) <= fz1; ++j)
            for (int i = 0; fx0 + kStep * float(i) <= fx1; ++i) {
                Spot s;
                s.at = glm::vec2(fx0 + kStep * float(i), fz0 + kStep * float(j));
                const float g = ground(s.at);
                if (g < 2.0f || LandWaterLevel(map, land, s.at.x, s.at.y) > kNoLandWater) continue;
                float lo = 1.0e30f, hi = -1.0e30f;
                for (int b = -2; b <= 2; ++b)
                    for (int a = -2; a <= 2; ++a) {
                        const float h = ground(s.at + glm::vec2(3.0f * float(a), 3.0f * float(b)));
                        lo = std::min(lo, h);
                        hi = std::max(hi, h);
                    }
                s.relief = hi - lo;
                float ring = 0.0f;
                for (const auto& d : kDir8) ring += ground(s.at + glm::vec2(d[0], d[1]) * 40.0f);
                s.rise = g - ring / 8.0f;
                float best = 1.0e30f;
                for (const glm::vec2& p : roadEvery2) {
                    const glm::vec2 d = p - s.at;
                    best = std::min(best, d.x * d.x + d.y * d.y);
                }
                s.road = roadEvery2.empty() ? 1.0e9f : std::sqrt(best);
                s.water = waterNear(s.at, s.river);
                for (int b = -1; b <= 1; ++b)
                    for (int a = -1; a <= 1; ++a) {
                        const LandBiome bio = biomeAt(s.at + glm::vec2(16.0f * float(a), 16.0f * float(b)));
                        s.wood += bio == LandBiome::Forest || bio == LandBiome::DarkForest ? 1 : 0;
                    }
                s.biome = biomeAt(s.at);
                s.region = regionAt(s.at);
                s.village = villageDistance(s.at);
                s.hash = Hash3(i, j, 0x7370, seed);
                spots.push_back(s);
            }

        // The routes' junctions (a later route leaves an earlier one) and crossings, with the route's direction there.
        struct RoutePoint {
            glm::vec2 at, dir;
            bool crossing = false;
        };
        std::vector<RoutePoint> wayposts;
        for (size_t n = 1; n < map.roads.size(); ++n) {
            const LandRoad& r = map.roads[n];
            for (size_t k = 1; k + 1 < r.x.size(); ++k) {
                const glm::vec2 p = origin + glm::vec2(r.x[k], r.z[k]);
                bool shared = false;
                for (size_t e = 0; e < n && !shared; ++e)
                    for (size_t q = 0; q < map.roads[e].x.size() && !shared; ++q) {
                        const glm::vec2 d = origin + glm::vec2(map.roads[e].x[q], map.roads[e].z[q]) - p;
                        shared = d.x * d.x + d.y * d.y < 9.0f;
                    }
                if (shared) continue;
                if (k > 1) {
                    const glm::vec2 dir(r.x[k + 1] - r.x[k - 1], r.z[k + 1] - r.z[k - 1]);
                    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
                    if (len > 1.0e-3f) wayposts.push_back({p, dir / len, false});
                }
                break;
            }
        }
        for (const LandPoint& p : map.points) {
            if (p.kind != LandPointKind::Crossing) continue;
            const glm::vec2 c = origin + glm::vec2(p.x, p.z);
            // The direction of the route through the crossing: its nearest point and the next one.
            float best = 1.0e30f;
            glm::vec2 dir(1.0f, 0.0f);
            for (const LandRoad& r : map.roads)
                for (size_t k = 1; k + 1 < r.x.size(); ++k) {
                    const glm::vec2 d = origin + glm::vec2(r.x[k], r.z[k]) - c;
                    const float d2 = d.x * d.x + d.y * d.y;
                    if (d2 >= best) continue;
                    const glm::vec2 a(r.x[k + 1] - r.x[k - 1], r.z[k + 1] - r.z[k - 1]);
                    const float len = std::sqrt(a.x * a.x + a.y * a.y);
                    if (len < 1.0e-3f) continue;
                    best = d2;
                    dir = a / len;
                }
            wayposts.push_back({c, dir, true});
        }

        // Lots: one per site; sites of one cluster keep 2 m apart, of different clusters 38 m (their middles); outside its
        // cluster a landmark kind keeps 300 m from itself and a cluster 300 m from those of its role.
        struct Lot {
            glm::vec2 lo, hi, at;
            int cluster;
            LandStructureKind kind;
        };
        std::vector<Lot> lots;
        struct ClusterInfo {
            LandRole role;
            int region;
        };
        std::vector<ClusterInfo> clusters;
        const auto extent = [&](LandStructureKind kind, int turn) {
            const Rule& rule = kRules[size_t(kind)];
            return glm::abs(Turned(turn, {rule.halfU, 0.0f})) + glm::abs(Turned(turn, {0.0f, rule.halfV}));
        };
        float groundCap = 80.0f;   // the highest ground a site stands on (the summit lookout's is higher)
        const auto fits = [&](LandStructureKind kind, glm::vec2 c, int turn, int cluster) {
            const Rule& rule = kRules[size_t(kind)];
            const glm::vec2 h = extent(kind, turn);
            const float reach = std::sqrt(h.x * h.x + h.y * h.y);
            if (c.x - h.x < fx0 || c.x + h.x > fx1 || c.y - h.y < fz0 || c.y + h.y > fz1) return false;
            if (map.site.placed) {
                const glm::vec2 k = c - keep;
                if (std::sqrt(k.x * k.x + k.y * k.y) < castle + reach) return false;
                const glm::vec2 q = c - gate;
                const float along = q.x * axis.x + q.y * axis.y, across = q.x * -axis.y + q.y * axis.x;
                if (along > -20.0f - reach && along < 100.0f + reach && std::abs(across) < 50.0f + reach) return false;
                if (meetsFort(c - h, c + h)) return false;
            }
            for (const Keepout& p : points) {
                if (p.village && clusters[size_t(cluster)].role == LandRole::Village) continue;
                const glm::vec2 d = c - p.at;
                if (std::sqrt(d.x * d.x + d.y * d.y) < p.radius + reach) return false;
            }
            for (const Lot& l : lots) {
                const glm::vec2 d = c - l.at;
                const float d2 = d.x * d.x + d.y * d.y;
                if (l.cluster == cluster || kind == LandStructureKind::RuinCellar) {   // a cellar lies in the ground: it only must not meet a lot
                    if (c.x - h.x < l.hi.x + 2.0f && c.x + h.x > l.lo.x - 2.0f && c.y - h.y < l.hi.y + 2.0f && c.y + h.y > l.lo.y - 2.0f) return false;
                } else {
                    if (d2 < kSpacing * kSpacing) return false;
                    // A landmark kind keeps 300 m from itself; the lived-in kinds (a house, a garden, a field, a pen, a
                    // well) keep it from clusters of their own role only, so a farm and a hamlet may stand nearer.
                    const bool lived = kind == LandStructureKind::House || kind == LandStructureKind::Garden || kind == LandStructureKind::Field ||
                                       kind == LandStructureKind::Pen || kind == LandStructureKind::Well;
                    const bool sameRole = clusters[size_t(l.cluster)].role == clusters[size_t(cluster)].role;
                    // The summit lookout keeps only the spacing; a tally shrine keeps kShrineApart from another (structures.md
                    // "Placement").
                    const bool shrine = kind == LandStructureKind::TallyShrine;
                    const float apart = shrine ? kShrineApart : kSameKind;
                    if (shrine ? l.kind == kind : groundCap <= 80.0f && ((l.kind == kind && !lived) || sameRole))
                        if (d2 < apart * apart) return false;
                }
            }
            const glm::vec2 bu = glm::abs(Turned(turn, {rule.bodyU, 0.0f})) + glm::abs(Turned(turn, {0.0f, rule.bodyV}));
            float lo = 1.0e30f, hi = -1.0e30f;
            for (float z = -bu.y; z <= bu.y + 0.01f; z += 1.0f)
                for (float x = -bu.x; x <= bu.x + 0.01f; x += 1.0f) {
                    const float g = ground(c + glm::vec2(x, z));
                    lo = std::min(lo, g);
                    hi = std::max(hi, g);
                    if (hi - lo > rule.reliefMax) return false;
                }
            if (lo < 2.0f || hi > groundCap || hi - lo < rule.reliefMin) return false;
            // The fine grid's cells are 1 m and its water cells 4 m: these steps see every one.
            for (float z = -h.y - 1.5f; z <= h.y + 1.51f; z += 1.0f)
                for (float x = -h.x - 1.5f; x <= h.x + 1.51f; x += 1.0f)
                    if (FineSurface(map, c.x + x - origin.x, c.y + z - origin.y) != LandSurface::Natural) return false;
            for (float z = -h.y - 3.0f; z <= h.y + 3.01f; z += 2.0f)
                for (float x = -h.x - 3.0f; x <= h.x + 3.01f; x += 2.0f)
                    if (LandWaterLevel(map, land, c.x + x, c.y + z) > kNoLandWater) return false;
            return true;
        };
        const auto place = [&](LandStructureKind kind, glm::vec2 c, int turn, uint32_t hash, int cluster) {
            c = glm::floor(c * 2.0f) * 0.5f;
            if (!fits(kind, c, turn, cluster)) return false;
            const glm::vec2 h = extent(kind, turn);
            lots.push_back({c - h, c + h, c, cluster, kind});
            out.sites.push_back(PlanLandStructureAt(map, land, kind, c, turn, hash));
            out.sites.back().role = clusters[size_t(cluster)].role;
            out.sites.back().cluster = cluster;
            if (clusters[size_t(cluster)].role == LandRole::Village) out.sites.back().group = LandStructureGroup::Village;
            return true;
        };
        // A cluster is opened, filled and kept, or dropped whole when its first member found no lot.
        const auto open = [&](LandRole role, int region) {
            clusters.push_back({role, region});
            return int(clusters.size()) - 1;
        };
        const auto drop = [&](int cluster, size_t sites, size_t lotCount) {
            out.sites.resize(sites);
            lots.resize(lotCount);
            if (cluster == int(clusters.size()) - 1) clusters.pop_back();
        };
        const auto used = [&](LandRole role, int region) {
            int n = 0;
            for (const ClusterInfo& c : clusters) n += c.role == role && c.region == region ? 1 : 0;
            return n;
        };
        const auto toward = [](glm::vec2 from, glm::vec2 to) {
            const glm::vec2 d = to - from;
            return std::abs(d.x) >= std::abs(d.y) ? (d.x > 0.0f ? 0 : 2) : (d.y > 0.0f ? 1 : 3);
        };
        const auto roadTurn = [&](glm::vec2 c) {
            glm::vec2 at(0.0f);
            nearestRoad(c, at);
            return road.empty() ? 0 : toward(c, at);
        };
        const auto downhill = [&](glm::vec2 c) {
            const float e = ground(c + glm::vec2(6.0f, 0.0f)), w = ground(c - glm::vec2(6.0f, 0.0f));
            const float so = ground(c + glm::vec2(0.0f, 6.0f)), no = ground(c - glm::vec2(0.0f, 6.0f));
            return std::abs(e - w) >= std::abs(so - no) ? (e < w ? 0 : 2) : (so < no ? 1 : 3);
        };
        // The spots a role takes, best score first (ties by hash).
        const auto candidates = [&](auto&& keep, auto&& score) {
            std::vector<uint32_t> idx;
            for (uint32_t n = 0; n < spots.size(); ++n)
                if (keep(spots[n])) idx.push_back(n);
            std::sort(idx.begin(), idx.end(), [&](uint32_t a, uint32_t b) {
                const float sa = score(spots[a]), sb = score(spots[b]);
                if (sa != sb) return sa < sb;
                if (spots[a].hash != spots[b].hash) return spots[a].hash < spots[b].hash;
                return a < b;
            });
            return idx;
        };
        // One single site per spot of a role: its kind and turn from the spot, tried at the spot and 4 and 8 m round it;
        // `fallback` (if not the kind itself) is tried the same way when the kind finds no lot.
        const auto singles = [&](LandRole role, int quota, const std::vector<uint32_t>& idx, auto&& kindOf, auto&& turnOf,
                                 LandStructureKind fallback) {
            for (const uint32_t n : idx) {
                const Spot& s = spots[n];
                if (used(role, s.region) >= quota) continue;
                const LandStructureKind first = kindOf(s);
                const int cluster = open(role, s.region);
                bool done = false;
                for (const LandStructureKind kind : {first, fallback}) {
                    for (int k = 0; k < 17 && !done; ++k) {
                        // The spot, then 4 m to the 4 sides, 8 m to the 4 corners and 12 m all round.
                        const int d = k <= 4 ? 2 * (k - 1) : (k <= 8 ? 2 * (k - 5) + 1 : k - 9);
                        const glm::vec2 c = k == 0 ? s.at : s.at + glm::vec2(kDir8[d][0], kDir8[d][1]) * (k <= 4 ? 4.0f : (k <= 8 ? 8.0f : 12.0f));
                        done = place(kind, c, turnOf(kind, c), Hash32(s.hash + uint32_t(k)), cluster);
                    }
                    if (done || fallback == first) break;
                }
                if (!done) clusters.pop_back();
            }
        };

        // The village (settlements.md "The town planner"): the plaza on the village point (the spawn), lots along the routes that
        // start there, nearest first, the kinds by zone (the inn and the shrine in the centre, the smithy next, then the
        // homes, gardens, a pen and a field at the edge); a gate on each road past the last building.
        int villageIndex = -1;
        for (size_t k = 0; k < map.points.size() && villageIndex < 0; ++k)
            if (map.points[k].kind == LandPointKind::Village) villageIndex = int(k);
        if (villageIndex >= 0 && village.x >= fx0 + 8.0f && village.x <= fx1 - 8.0f && village.y >= fz0 + 8.0f && village.y <= fz1 - 8.0f) {
            const uint32_t vh = Hash32(seed + 0x76696cu);
            const int cluster = open(LandRole::Village, regionAt(village));
            {
                // The plaza is paved over the routes' first metres: it takes no lot test. Its back to the first road.
                glm::vec2 out0 = village + glm::vec2(1.0f, 0.0f);
                for (const LandRoad& r : map.roads)
                    if (int(r.from) == villageIndex && r.x.size() > 12) {
                        out0 = origin + glm::vec2(r.x[12], r.z[12]);
                        break;
                    }
                const int turn = (toward(village, out0) + 2) & 3;
                const glm::vec2 h = extent(LandStructureKind::Market, turn);
                lots.push_back({village - h, village + h, village, cluster, LandStructureKind::Market});
                out.sites.push_back(PlanLandStructureAt(map, land, LandStructureKind::Market, village, turn, vh));
                out.sites.back().role = LandRole::Village;
                out.sites.back().cluster = cluster;
                out.sites.back().group = LandStructureGroup::Village;
            }
            static constexpr LandStructureKind kOrder[] = {
                LandStructureKind::Longhouse, LandStructureKind::Chapel, LandStructureKind::Smithy, LandStructureKind::House,
                LandStructureKind::House,     LandStructureKind::Garden,     LandStructureKind::House,  LandStructureKind::House,
                LandStructureKind::House,     LandStructureKind::Garden,     LandStructureKind::House,  LandStructureKind::House,
                LandStructureKind::House,     LandStructureKind::House,      LandStructureKind::Barn,   LandStructureKind::House,
                LandStructureKind::Garden,    LandStructureKind::Field,
            };
            size_t next = 0;
            for (int k = 12; k <= 110 && next < std::size(kOrder); k += 2)
                for (size_t n = 0; n < map.roads.size() && next < std::size(kOrder); ++n) {
                    const LandRoad& r = map.roads[n];
                    if (int(r.from) != villageIndex || size_t(k) + 1 >= r.x.size()) continue;
                    const glm::vec2 p = origin + glm::vec2(r.x[size_t(k)], r.z[size_t(k)]);
                    const glm::vec2 dir(r.x[size_t(k) + 1] - r.x[size_t(k) - 1], r.z[size_t(k) + 1] - r.z[size_t(k) - 1]);
                    const float len = std::sqrt(dir.x * dir.x + dir.y * dir.y);
                    if (len < 1.0e-3f) continue;
                    const glm::vec2 normal(-dir.y / len, dir.x / len);
                    const uint32_t hk = Hash3(int(n), k, 0x76696c, seed);
                    for (int side = 0; side < 2 && next < std::size(kOrder); ++side) {
                        const float sign = ((hk >> side) & 1u) != 0u ? 1.0f : -1.0f;
                        const LandStructureKind kind = kOrder[next];
                        const float depth = kRules[size_t(kind)].halfU;
                        for (const float front : {3.0f, 4.5f, 6.0f, 8.0f, 10.0f}) {   // the far ones: beside a road that runs diagonally
                            const glm::vec2 c = p + normal * (sign * (front + depth));
                            if (place(kind, c, toward(c, p), Hash32(hk + uint32_t(side)), cluster)) {
                                ++next;
                                break;
                            }
                        }
                    }
                }
            // The yards at the edge (settlements.md "Fences and hay"): a pen, a barn and a field the street did not take stand
            // behind the homes farthest from the plaza, each turned as its house, so its gate or door faces the house's back.
            {
                std::vector<size_t> homes;
                for (size_t s = 0; s < out.sites.size(); ++s)
                    if (out.sites[s].cluster == cluster && out.sites[s].kind == LandStructureKind::House) homes.push_back(s);
                std::sort(homes.begin(), homes.end(), [&](size_t a, size_t b) {
                    const float da = villageDistance(out.sites[a].at), db = villageDistance(out.sites[b].at);
                    return da != db ? da > db : a < b;
                });
                for (const LandStructureKind kind : {LandStructureKind::Pen, LandStructureKind::Barn, LandStructureKind::Field}) {
                    bool have = false;
                    for (const LandStructureSite& s : out.sites) have = have || (s.cluster == cluster && s.kind == kind);
                    for (size_t n = 0; n < homes.size() && !have; ++n) {
                        const glm::vec2 at = out.sites[homes[n]].at;
                        const int turn = out.sites[homes[n]].turn;
                        const float back = kRules[size_t(LandStructureKind::House)].halfU + 2.5f + kRules[size_t(kind)].halfU;
                        for (const float side : {0.0f, 3.0f, -3.0f}) {
                            const uint32_t hk = Hash32(vh + 0x79617264u + 131u * uint32_t(kind) + uint32_t(homes[n]));
                            if (place(kind, at + Turned(turn, {-back, side}), turn, hk, cluster)) {
                                have = true;
                                break;
                            }
                        }
                    }
                }
            }
            // The ring (settlements.md "The village ring"): a dry-stone wall round the middle of the village's sites, 5 m past
            // the farthest of them (45 m round at least), a gate where each route from the village crosses it, 8 arcs of it
            // as sites; the wayside sites keep out.
            {
                // The corners of a site's voxels from above: 0 the lowest, 3 the highest.
                const auto corner = [vs](const LandStructureSite& s, int k) {
                    return glm::vec2(float((k & 1) != 0 ? s.max.x : s.min.x), float((k & 2) != 0 ? s.max.z : s.min.z)) * vs;
                };
                std::vector<glm::vec2> corners;
                for (const LandStructureSite& s : out.sites)
                    if (s.cluster == cluster)
                        for (int k = 0; k < 4; ++k) corners.push_back(corner(s, k));
                const auto farthest = [&](glm::vec2 c) {
                    glm::vec2 far = c;
                    float best = -1.0f;
                    for (const glm::vec2& p : corners) {
                        const glm::vec2 d = p - c;
                        const float d2 = d.x * d.x + d.y * d.y;
                        if (d2 > best) {
                            best = d2;
                            far = p;
                        }
                    }
                    return far;
                };
                // The smallest circle round every corner of the sites (40 m at least), then 5 m more: no other ring round a
                // street that runs across its bounds keeps its gates this near the middle (the village zone's doors reach
                // 105 m). Its middle is found by steps towards the farthest corner, each shorter than the last.
                RingSpec ring;
                glm::vec2 middle = corners.front();
                for (int step = 1; step <= 1000; ++step) middle += (farthest(middle) - middle) / float(step + 1);
                ring.centre = glm::floor(middle + 0.5f);
                const glm::vec2 out0 = farthest(ring.centre) - ring.centre;
                const float reach = std::max(40.0f, std::sqrt(out0.x * out0.x + out0.y * out0.y));
                ring.radii = glm::vec2(reach + 5.0f);
                // The ring's own distance: 1 on the ring.
                const auto fromCentre = [&](glm::vec2 p) {
                    const glm::vec2 d = (p - ring.centre) / ring.radii;
                    return std::sqrt(d.x * d.x + d.y * d.y);
                };
                for (const LandRoad& r : map.roads) {
                    for (size_t k = 0; k < r.x.size(); ++k) {
                        const glm::vec2 p = origin + glm::vec2(r.x[k], r.z[k]);
                        if (std::abs(fromCentre(p) - 1.0f) * std::min(ring.radii.x, ring.radii.y) < 12.0f) ring.clear.push_back(p);
                    }
                    if (int(r.from) != villageIndex) continue;
                    for (size_t k = 1; k < r.x.size(); ++k) {
                        const glm::vec2 p = origin + glm::vec2(r.x[k - 1], r.z[k - 1]), q = origin + glm::vec2(r.x[k], r.z[k]);
                        const float dp = fromCentre(p), dq = fromCentre(q);
                        if (dp < 1.0f && dq >= 1.0f) {
                            // Where the route crosses the ring, on the ring: its direction from the middle at the crossing.
                            const glm::vec2 x = p + (q - p) * ((1.0f - dp) / std::max(dq - dp, 1.0e-6f));
                            const glm::vec2 d = x - ring.centre;
                            ring.openings.push_back({ring.centre + d / fromCentre(x), r.trail ? 1.5f : 2.5f, !r.trail});
                            break;
                        }
                    }
                }
                // 8 arcs of 8 chords; a boundary that falls within 8 m of an opening moves on a chord, so no gate is cut.
                const auto& dirs = RingDirections();
                std::array<int, 9> bounds{};
                for (int a = 0; a < 8; ++a) {
                    int b = 8 * a;
                    for (int tries = 0; tries < 3; ++tries) {
                        const glm::vec2 v = ring.centre + dirs[size_t(b % kRingChords)] * ring.radii;
                        bool near = false;
                        for (const RingOpening& o : ring.openings)
                            near = near || (o.at.x - v.x) * (o.at.x - v.x) + (o.at.y - v.y) * (o.at.y - v.y) < 64.0f;
                        if (!near) break;
                        ++b;
                    }
                    bounds[size_t(a)] = b;
                }
                bounds[8] = bounds[0] + kRingChords;
                for (int a = 0; a < 8; ++a) {
                    ring.k0 = bounds[size_t(a)];
                    ring.k1 = bounds[size_t(a) + 1];
                    // The arc's site: its middle vertex, or the dry vertex nearest it.
                    glm::vec2 at(0.0f);
                    bool dry = false;
                    for (int step = 0; step <= ring.k1 - ring.k0 && !dry; ++step)
                        for (const int k : {(ring.k0 + ring.k1) / 2 + step, (ring.k0 + ring.k1) / 2 - step}) {
                            if (dry || k < ring.k0 || k > ring.k1) continue;
                            at = ring.centre + dirs[size_t(k % kRingChords)] * ring.radii;
                            dry = LandWaterLevel(map, land, at.x, at.y) <= kNoLandWater;
                        }
                    if (!dry) continue;
                    LandStructureSite site;
                    site.kind = LandStructureKind::VillageWall;
                    site.at = glm::floor(at / vs + 0.5f) * vs;
                    site.turn = toward(ring.centre, at);
                    Builder builder(map, land, site);
                    builder.SetRing(&ring);
                    builder.Build(Hash32(vh + 0x72696e67u));
                    if (site.plan.records.empty()) continue;
                    // Hollowkeep's 30 m and its approach stay clear, as for every site.
                    if (map.site.placed) {
                        const glm::vec2 k = site.at - keep;
                        if (std::sqrt(k.x * k.x + k.y * k.y) < castle + site.radius) continue;
                        const glm::vec2 q = site.at - gate;
                        const float along = q.x * axis.x + q.y * axis.y, across = q.x * -axis.y + q.y * axis.x;
                        if (along > -20.0f - site.radius && along < 100.0f + site.radius && std::abs(across) < 50.0f + site.radius) continue;
                        if (meetsFort(site.at - site.radius, site.at + site.radius)) continue;
                    }
                    const glm::vec2 h = glm::vec2(site.radius);
                    lots.push_back({site.at - h, site.at + h, site.at, cluster, LandStructureKind::VillageWall});
                    site.role = LandRole::Village;
                    site.cluster = cluster;
                    site.group = LandStructureGroup::Village;
                    out.sites.push_back(std::move(site));
                }
                points.push_back({ring.centre, std::max(ring.radii.x, ring.radii.y) + 12.0f});
            }
        }

        // The goblin dungeon (land.md "The goblin dungeon ([land-7c])"): in the cave's chamber, its front turned from the mouth
        // into the hill, unless its rooms would reach Hollowkeep's 30 m; the wayside sites keep clear of its rooms.
        if (map.cave.placed) {
            const glm::vec2 mouth = origin + glm::vec2(map.cave.x[0], map.cave.z[0]), chamber = origin + glm::vec2(map.cave.x[1], map.cave.z[1]);
            const glm::vec2 d = chamber - mouth;
            const int turn = std::abs(d.x) >= std::abs(d.y) ? (d.x >= 0.0f ? 0 : 2) : (d.y >= 0.0f ? 1 : 3);
            LandStructureSite dungeon = PlanLandStructureAt(map, land, LandStructureKind::GoblinDungeon, chamber, turn, Hash32(seed + 0x676f62u));
            const glm::vec2 k = dungeon.at - keep;
            const glm::vec2 dlo = glm::vec2(float(dungeon.min.x), float(dungeon.min.z)) * vs, dhi = glm::vec2(float(dungeon.max.x), float(dungeon.max.z)) * vs;
            if (!map.site.placed || (std::sqrt(k.x * k.x + k.y * k.y) >= castle + dungeon.radius && !meetsFort(dlo, dhi))) {
                const int cluster = open(LandRole::Dungeon, regionAt(chamber));
                out.sites.push_back(std::move(dungeon));
                LandStructureSite& site = out.sites.back();
                site.role = LandRole::Dungeon;
                site.cluster = cluster;
                site.group = LandStructureGroup::Dungeon;
                const glm::vec2 lo = glm::vec2(float(site.min.x), float(site.min.z)) * vs, hi = glm::vec2(float(site.max.x), float(site.max.z)) * vs;
                lots.push_back({lo, hi, site.at, cluster, LandStructureKind::GoblinDungeon});
                // The wayside sites keep clear of its yard and of the halls near the surface.
                points.push_back({site.at + Turned(turn, {13.5f, 0.0f}), 24.0f});
                // The maze under it, where the hill leaves 8 m of rock over it. It lies under the mine's lot and takes none.
                LandStructureSite maze = PlanLandStructureAt(map, land, LandStructureKind::MineMaze, site.at + Turned(turn, {60.0f, -21.25f}), turn, Hash32(seed + 0x6d617a65u));
                bool covered = true;
                for (const FortRecord& r : maze.plan.records)
                    for (float z = float(r.min.z) * vs; covered && z <= float(r.max.z) * vs; z += 2.0f)
                        for (float x = float(r.min.x) * vs; covered && x <= float(r.max.x) * vs; x += 2.0f)
                            covered = ground({x, z}) >= float(r.max.y) * vs + kMineRockCover;
                if (covered) {
                    maze.role = LandRole::Dungeon;
                    maze.cluster = cluster;
                    maze.group = LandStructureGroup::Dungeon;
                    out.sites.push_back(std::move(maze));
                }
            }
        }

        // Wayposts: a waystone beside each junction and crossing; at a dry junction a well across the route.
        for (size_t w = 0; w < wayposts.size(); ++w) {
            const RoutePoint& p = wayposts[w];
            if (villageDistance(p.at) < 120.0f || used(LandRole::Waypost, regionAt(p.at)) >= 4) continue;
            const uint32_t hk = Hash3(int(w), 0, 0x7770, seed);
            const glm::vec2 normal(-p.dir.y, p.dir.x);
            const float sign = (hk & 1u) != 0u ? 1.0f : -1.0f;
            const size_t sites = out.sites.size(), lotCount = lots.size();
            const int cluster = open(LandRole::Waypost, regionAt(p.at));
            bool stone = false;
            for (int k = 0; k < 4 && !stone; ++k) {
                const glm::vec2 c = p.at + normal * ((k & 1 ? -sign : sign) * (k < 2 ? 4.5f : 6.0f));
                stone = place(LandStructureKind::Waystone, c, toward(c, p.at), hk, cluster);
            }
            if (!stone) {
                drop(cluster, sites, lotCount);
                continue;
            }
            bool river = false;
            if (!p.crossing && waterNear(p.at, river) > 1.0e8f)
                for (int k = 0; k < 4; ++k) {
                    const glm::vec2 c = p.at - normal * (sign * 6.0f) + p.dir * (k < 2 ? 0.0f : (k == 2 ? 6.0f : -6.0f)) - normal * (k == 1 ? sign * 2.0f : 0.0f);
                    if (place(LandStructureKind::Well, c, toward(c, p.at), Hash32(hk + 7u), cluster)) break;
                }
        }

        // A hamlet: a well, 2-5 houses round it facing it, a chime tower, gardens behind 2 houses and a field.
        {
            const auto idx = candidates(
                [&](const Spot& s) {
                    return (s.biome == LandBiome::Grassland || (s.wood >= 2 && s.wood <= 6)) && s.relief <= 2.0f && s.road <= 40.0f && s.village >= 250.0f;
                },
                [](const Spot& s) { return s.relief; });
            for (const uint32_t n : idx) {
                const Spot& s = spots[n];
                if (used(LandRole::Hamlet, s.region) >= 1) continue;
                const size_t sites = out.sites.size(), lotCount = lots.size();
                const int cluster = open(LandRole::Hamlet, s.region);
                if (!place(LandStructureKind::Well, s.at, roadTurn(s.at), s.hash, cluster)) {
                    drop(cluster, sites, lotCount);
                    continue;
                }
                const glm::vec2 well = out.sites.back().at;
                int houses = 0, gardens = 0;
                // The 4 sides first, then the 4 corners; each house's front to the well.
                for (int k = 0; k < 8 && houses < 5; ++k) {
                    const int d = (k < 4 ? 2 * k : 2 * (k - 4) + 1);
                    const glm::vec2 dir(kDir8[d][0], kDir8[d][1]);
                    const glm::vec2 c = well + dir * (k < 4 ? 11.0f : 15.0f);
                    const int turn = toward(c, well);
                    if (!place(LandStructureKind::House, c, turn, Hash32(s.hash + 31u * uint32_t(k)), cluster)) continue;
                    ++houses;
                    if (gardens < 2 && place(LandStructureKind::Garden, c + Turned(turn, {-10.0f, 0.0f}), turn, Hash32(s.hash + 97u * uint32_t(k)), cluster))
                        ++gardens;
                }
                if (houses < 2) {
                    drop(cluster, sites, lotCount);
                    continue;
                }
                for (int k = 0; k < 4; ++k) {
                    const glm::vec2 c = well + glm::vec2(kDir8[2 * k + 1][0], kDir8[2 * k + 1][1]) * 9.0f;
                    if (place(LandStructureKind::ChimeTower, c, toward(c, well), Hash32(s.hash + 401u), cluster)) break;
                }
                for (int k = 0; k < 8; ++k) {
                    const glm::vec2 dir(kDir8[k][0], kDir8[k][1]);
                    const glm::vec2 c = well + dir * 34.0f;
                    if (place(LandStructureKind::Field, c, toward(c, well), Hash32(s.hash + 503u), cluster)) break;
                }
            }
        }

        // A farm: a farmhouse to the road, a garden beside it, 1-2 fields and a pen behind it.
        const auto farmSpot = [&](const Spot& s) {
            return s.biome == LandBiome::Grassland && s.relief <= 1.5f && s.water <= 36.0f && s.road >= 15.0f && s.road <= 60.0f && s.village >= 150.0f;
        };
        {
            const auto idx = candidates(farmSpot, [](const Spot& s) { return s.relief; });
            for (const uint32_t n : idx) {
                const Spot& s = spots[n];
                if (used(LandRole::Farm, s.region) >= 2) continue;
                const size_t sites = out.sites.size(), lotCount = lots.size();
                const int cluster = open(LandRole::Farm, s.region);
                const int turn = roadTurn(s.at);
                if (!place(LandStructureKind::House, s.at, turn, s.hash, cluster)) {
                    drop(cluster, sites, lotCount);
                    continue;
                }
                const glm::vec2 house = out.sites.back().at;
                const float side = (s.hash & 2u) != 0u ? 1.0f : -1.0f;
                for (const float sv : {side, -side})
                    if (place(LandStructureKind::Garden, house + Turned(turn, {0.0f, sv * 12.0f}), turn, Hash32(s.hash + 3u), cluster)) break;
                int fields = 0;
                for (const float fv : {0.0f, 18.0f, -18.0f})
                    if (fields < 1 + int(s.hash >> 8 & 1u) && place(LandStructureKind::Field, house + Turned(turn, {-15.0f, fv}), turn, Hash32(s.hash + 5u + uint32_t(fields)), cluster))
                        ++fields;
                for (const float sv : {-side, side})
                    if (place(LandStructureKind::Pen, house + Turned(turn, {-2.0f, sv * 12.0f}), turn, Hash32(s.hash + 9u), cluster)) break;
                for (const glm::vec2 b : {glm::vec2(-2.0f, -side * 23.0f), glm::vec2(-2.0f, side * 23.0f), glm::vec2(-30.0f, 0.0f)})
                    if (place(LandStructureKind::Barn, house + Turned(turn, b), turn, Hash32(s.hash + 11u), cluster)) break;
            }
        }

        // A burned farm of the Unmaking: a farmstead or a burned row to the road on farm land (other spots: by hash).
        singles(LandRole::BurnedFarm, 2, candidates([&](const Spot& s) { return farmSpot(s) && s.village >= 200.0f; }, [](const Spot& s) { return float(s.hash >> 8); }),
                [](const Spot& s) { return (s.hash & 1u) != 0u ? LandStructureKind::Farmstead : LandStructureKind::BurnedRow; },
                [&](LandStructureKind, glm::vec2 c) { return roadTurn(c); }, LandStructureKind::Farmstead);
        // A lookout on a hill over a road: a hill tower on a slope, else a tower stump.
        singles(LandRole::Lookout, 2,
                candidates([](const Spot& s) { return s.rise >= 4.0f && s.relief <= 6.0f && s.road >= 30.0f && s.road <= 150.0f; },
                           [](const Spot& s) { return -s.rise; }),
                [](const Spot& s) { return s.relief >= 1.5f ? LandStructureKind::HillTower : LandStructureKind::TowerStump; },
                [&](LandStructureKind kind, glm::vec2 c) { return kind == LandStructureKind::HillTower ? downhill(c) : roadTurn(c); },
                LandStructureKind::TowerStump);
        // A woodcutter's camp at a forest edge within reach of a route.
        singles(LandRole::Woodcutter, 2,
                candidates([](const Spot& s) { return s.wood >= 1 && s.wood <= 7 && s.relief <= 2.0f && s.road <= 80.0f && s.village >= 120.0f; },
                           [](const Spot& s) { return s.road + 10.0f * float(s.wood > 4 ? s.wood - 4 : 4 - s.wood); }),
                [](const Spot&) { return LandStructureKind::WoodcutterCamp; }, [&](LandStructureKind, glm::vec2 c) { return roadTurn(c); },
                LandStructureKind::WoodcutterCamp);
        // A shepherd's hut on pasture slopes far from roads.
        singles(LandRole::Shepherd, 2,
                candidates([](const Spot& s) { return s.biome == LandBiome::Grassland && s.relief >= 1.0f && s.relief <= 3.0f && s.road >= 40.0f; },
                           [](const Spot& s) { return -s.road; }),
                [](const Spot&) { return LandStructureKind::ShepherdHut; }, [&](LandStructureKind, glm::vec2 c) { return downhill(c); },
                LandStructureKind::ShepherdHut);
        // An old site on a rise far from every road: a stone ring, then a ruined hall.
        singles(LandRole::OldSite, 2,
                candidates([](const Spot& s) { return s.rise >= 2.0f && s.road >= 80.0f; }, [](const Spot& s) { return -s.road; }),
                [&](const Spot& s) { return used(LandRole::OldSite, s.region) == 0 ? LandStructureKind::StoneRing : LandStructureKind::RuinedHall; },
                [&](LandStructureKind, glm::vec2 c) { return roadTurn(c); }, LandStructureKind::StoneRing);
        // A border wall on a ridge far from roads, across the slope.
        singles(LandRole::Border, 2,
                candidates([](const Spot& s) { return s.rise >= 4.0f && s.relief <= 3.0f && s.road >= 60.0f; }, [](const Spot& s) { return -s.rise; }),
                [](const Spot&) { return LandStructureKind::WallRun; }, [&](LandStructureKind, glm::vec2 c) { return downhill(c); }, LandStructureKind::WallRun);

        // A summit lookout near the village (the owner's hot fix of 2026-12-04): on the highest spot within 300 m of the
        // village point where one fits, a hill tower, else a chime tower, else a tower stump; tried at the spot and 4 and
        // 8 m round it.
        if (village.x < 1.0e8f) {
            groundCap = 120.0f;
            const auto idx = candidates([](const Spot& s) { return s.village <= 300.0f && s.village >= 60.0f; },
                                        [&](const Spot& s) { return -ground(s.at); });
            bool placed = false;
            for (size_t n = 0; n < idx.size() && n < 64 && !placed; ++n) {
                const Spot& s = spots[idx[n]];
                const size_t sites = out.sites.size(), lotCount = lots.size();
                const int cluster = open(LandRole::Lookout, s.region);
                for (const LandStructureKind kind : {LandStructureKind::HillTower, LandStructureKind::ChimeTower, LandStructureKind::TowerStump}) {
                    for (int k = 0; k < 17 && !placed; ++k) {
                        const glm::vec2 c = k == 0 ? s.at : s.at + glm::vec2(kDir8[(k - 1) % 8][0], kDir8[(k - 1) % 8][1]) * (k <= 8 ? 4.0f : 8.0f);
                        const int turn = kind == LandStructureKind::HillTower ? downhill(c) : toward(c, village);
                        placed = place(kind, c, turn, Hash32(s.hash + 0x73756du), cluster);
                        // The top 2 m under the build ceiling (128 m) stay clear.
                        if (placed && float(out.sites.back().max.y) * vs > 126.0f) {
                            out.sites.pop_back();
                            lots.pop_back();
                            placed = false;
                        }
                    }
                    if (placed) break;
                }
                if (!placed) drop(cluster, sites, lotCount);
            }
            groundCap = 80.0f;
        }

        // The summit tower at the landmark (summit-tower.md "The site"), its door to the trail's last metres.
        for (size_t pi = 0; pi < map.points.size(); ++pi) {
            const LandPoint& p = map.points[pi];
            if (p.kind != LandPointKind::Landmark) continue;
            const glm::vec2 at = origin + glm::vec2(p.x, p.z);
            glm::vec2 toward(1.0f, 0.0f);
            for (const LandRoad& r : map.roads) {
                if (!r.trail || r.x.empty() || (size_t(r.to) != pi && size_t(r.from) != pi)) continue;
                // Along the trail from its end at the point until 30 m from it.
                const size_t n = r.x.size();
                const glm::vec2 first = origin + glm::vec2(r.x[0], r.z[0]) - at, last = origin + glm::vec2(r.x[n - 1], r.z[n - 1]) - at;
                const bool fromEnd = last.x * last.x + last.y * last.y <= first.x * first.x + first.y * first.y;
                for (size_t k = 0; k < n; ++k) {
                    const size_t i = fromEnd ? n - 1 - k : k;
                    const glm::vec2 q = origin + glm::vec2(r.x[i], r.z[i]) - at;
                    if (q.x * q.x + q.y * q.y >= 900.0f) {
                        toward = q;
                        break;
                    }
                }
            }
            int turn = 0;
            float best = -1.0e30f;
            for (int t = 0; t < 4; ++t) {
                const glm::vec2 f = Turned(t, {1.0f, 0.0f});
                const float d = f.x * toward.x + f.y * toward.y;
                if (d > best) {
                    best = d;
                    turn = t;
                }
            }
            LandStructureSite tower = PlanLandStructureAt(map, land, LandStructureKind::SummitTower, at, turn, Hash32(seed + 0x746f77u));
            tower.group = LandStructureGroup::Landmark;
            tower.role = LandRole::Summit;
            tower.cluster = open(LandRole::Summit, regionAt(at));
            out.sites.push_back(std::move(tower));
            break;
        }

        // The tally shrines (structures.md "Placement", [site-1]): on high ground (2 m over its ring) or a lake shore
        // 40-150 m from a road, at most kShrines on a region, kShrineApart from each other shrine, 48 m and their reach
        // from the village and the landing (the spawns), facing the nearest road. Each gets a footpath from its steps
        // straight to a road point (the nearest whose line is clear, of those within 30 m of the nearest and 60 degrees of
        // the front): pieces of 8 m (Footpath sites of its cluster), clear of water, routes, Hollowkeep and every other
        // lot, no steeper than kPathSlope. A shrine whose path finds no way is tried at the next place.
        {
            std::vector<glm::vec2> spawns;
            for (const LandPoint& p : map.points)
                if (p.kind == LandPointKind::Village || p.kind == LandPointKind::Landing) spawns.push_back(origin + glm::vec2(p.x, p.z));
            const auto lake = [](const Spot& s) { return s.water <= 24.0f && !s.river; };
            const auto idx = candidates(
                [&](const Spot& s) { return s.road >= 40.0f && s.road <= 150.0f && s.village >= 150.0f && s.relief <= 4.0f && (s.rise >= 2.0f || lake(s)); },
                [&](const Spot& s) { return -s.rise - (lake(s) ? 6.0f : 0.0f); });
            // The path's line from `from` to the road point `to`, ending 2 m short of it: points every 2 m on the natural
            // ground; empty when it meets what it must keep clear of.
            const auto pathLine = [&](glm::vec2 from, glm::vec2 to, size_t ownLot) {
                std::vector<glm::vec3> line;
                const glm::vec2 d = to - from;
                const float len = std::sqrt(d.x * d.x + d.y * d.y) - 2.0f;
                if (len < 2.0f) return line;
                const glm::vec2 dir = d / (len + 2.0f);
                const int n = std::max(1, int(std::ceil(len / 2.0f)));
                for (int k = 0; k <= n; ++k) {
                    const glm::vec2 p = from + dir * (len * float(k) / float(n));
                    line.emplace_back(p.x, p.y, ground(p));
                    if (k > 0 && std::abs(line[size_t(k)].z - line[size_t(k) - 1].z) > kPathSlope * len / float(n)) return std::vector<glm::vec3>{};
                }
                for (float t = 0.0f; t <= len; t += 1.0f) {
                    const glm::vec2 p = from + dir * t;
                    if (LandWaterLevel(map, land, p.x, p.y) > kNoLandWater || meetsFort(p - 1.5f, p + 1.5f)) return std::vector<glm::vec3>{};
                    // The road's own cells are allowed in the last 3 m.
                    if (t < len - 3.0f && FineSurface(map, p.x - origin.x, p.y - origin.y) != LandSurface::Natural) return std::vector<glm::vec3>{};
                    for (size_t l = 0; l < lots.size(); ++l)
                        if (l != ownLot && p.x > lots[l].lo.x - 1.5f && p.x < lots[l].hi.x + 1.5f && p.y > lots[l].lo.y - 1.5f && p.y < lots[l].hi.y + 1.5f)
                            return std::vector<glm::vec3>{};
                }
                return line;
            };
            groundCap = 100.0f;
            for (const uint32_t n : idx) {
                const Spot& s = spots[n];
                if (used(LandRole::Shrine, s.region) >= kShrines) continue;
                const Rule& rule = kRules[size_t(LandStructureKind::TallyShrine)];
                const float reach = std::sqrt(rule.halfU * rule.halfU + rule.halfV * rule.halfV);
                bool nearSpawn = false;
                for (const glm::vec2& p : spawns) nearSpawn = nearSpawn || glm::length(p - s.at) < 48.0f + reach;
                if (nearSpawn) continue;
                const size_t sites = out.sites.size(), lotCount = lots.size();
                const int cluster = open(LandRole::Shrine, s.region);
                bool done = false;
                for (int k = 0; k < 17 && !done; ++k) {
                    const int d = k <= 4 ? 2 * (k - 1) : (k <= 8 ? 2 * (k - 5) + 1 : k - 9);
                    const glm::vec2 c = k == 0 ? s.at : s.at + glm::vec2(kDir8[d][0], kDir8[d][1]) * (k <= 4 ? 4.0f : (k <= 8 ? 8.0f : 12.0f));
                    if (!place(LandStructureKind::TallyShrine, c, roadTurn(c), Hash32(s.hash + 0x7368u + uint32_t(k)), cluster)) continue;
                    LandStructureSite& shrine = out.sites.back();
                    shrine.group = LandStructureGroup::Puzzle;
                    // The top 2 m under the build ceiling (128 m) stay clear.
                    std::vector<glm::vec3> line;
                    if (float(shrine.max.y) * vs <= 126.0f) {
                        const glm::vec2 front = Turned(shrine.turn, {1.0f, 0.0f});
                        const glm::vec2 from = glm::vec2(shrine.plan.walkFrom.x, shrine.plan.walkFrom.z) + front * 0.75f;
                        // The road points within 30 m of the nearest one, nearest first: the first whose line is clear.
                        std::vector<std::pair<float, glm::vec2>> ends;
                        for (const glm::vec2& p : roadEvery2) {
                            const glm::vec2 d = p - from;
                            ends.emplace_back(std::sqrt(d.x * d.x + d.y * d.y), p);
                        }
                        std::sort(ends.begin(), ends.end(), [](const auto& a, const auto& b) {
                            return a.first != b.first ? a.first < b.first : (a.second.x != b.second.x ? a.second.x < b.second.x : a.second.y < b.second.y);
                        });
                        // Only ends ahead of the steps (within 60 degrees of the front): a line back would cross the shrine.
                        for (size_t e = 0; e < ends.size() && e < 16 && ends[e].first <= ends[0].first + 30.0f && line.empty(); ++e) {
                            const glm::vec2 d = ends[e].second - from;
                            if (d.x * front.x + d.y * front.y >= 0.5f * ends[e].first) line = pathLine(from, ends[e].second, lots.size() - 1);
                        }
                    }
                    if (line.empty()) {
                        out.sites.pop_back();
                        lots.pop_back();
                        continue;
                    }
                    const uint32_t hash = shrine.hash;
                    for (size_t a = 0; a + 1 < line.size(); a += 4) {
                        const size_t b = std::min(a + 4, line.size() - 1);
                        const std::vector<glm::vec3> piece(line.begin() + std::ptrdiff_t(a), line.begin() + std::ptrdiff_t(b) + 1);
                        const glm::vec2 mid = 0.5f * (glm::vec2(piece.front().x, piece.front().y) + glm::vec2(piece.back().x, piece.back().y));
                        LandStructureSite path;
                        path.kind = LandStructureKind::Footpath;
                        path.at = glm::floor(mid / vs + 0.5f) * vs;
                        path.hash = Hash32(hash + uint32_t(a));
                        Builder builder(map, land, path);
                        builder.SetPath(&piece);
                        builder.Build(path.hash);
                        path.group = LandStructureGroup::Puzzle;
                        path.role = LandRole::Shrine;
                        path.cluster = cluster;
                        const glm::vec2 lo = glm::vec2(float(path.min.x), float(path.min.z)) * vs, hi = glm::vec2(float(path.max.x), float(path.max.z)) * vs;
                        lots.push_back({lo, hi, path.at, cluster, LandStructureKind::Footpath});
                        out.sites.push_back(std::move(path));
                    }
                    done = true;
                }
                if (!done) drop(cluster, sites, lotCount);
            }
            groundCap = 80.0f;
        }

        // The ruins' cellars (structures.md "The ruin's cellar"): about 1 ruin in 3 has one, the halls and the burned rows
        // first. It is a lot of the ruin's own cluster beside it, the top of its stair towards the ruin, and keeps clear of
        // the castle event's dome and of the village's border (a server refuses a puzzle there).
        {
            constexpr float kDomeClear = 132.0f, kVillageClear = 136.0f;
            static constexpr std::array kRuins = {LandStructureKind::RuinedHall, LandStructureKind::BurnedRow, LandStructureKind::TowerStump,
                                                  LandStructureKind::Farmstead, LandStructureKind::HillTower};
            std::vector<size_t> ruins;
            for (const LandStructureKind kind : kRuins)
                for (size_t n = 0; n < out.sites.size(); ++n)
                    if (out.sites[n].kind == kind) ruins.push_back(n);
            size_t want = std::min<size_t>((ruins.size() + 1) / 3, 8);   // sim::kPuzzleKeysOfAKind
            const Rule& cellar = kRules[size_t(LandStructureKind::RuinCellar)];
            const float reach = std::sqrt(cellar.halfU * cellar.halfU + cellar.halfV * cellar.halfV);
            const auto length = [](glm::vec2 d) { return std::sqrt(d.x * d.x + d.y * d.y); };
            groundCap = 100.0f;
            for (size_t k = 0; k < ruins.size() && want > 0; ++k) {
                const glm::vec2 at = out.sites[ruins[k]].at;
                const int cluster = out.sites[ruins[k]].cluster;
                const uint32_t hash = Hash32(out.sites[ruins[k]].hash + 0x63656cu);
                const Rule& body = kRules[size_t(out.sites[ruins[k]].kind)];
                bool done = false;
                for (int t = 0; t < 4 * 15 && !done; ++t) {
                    const int turn = (t + int(hash & 3u)) & 3;   // its front's direction: the ruin lies before it
                    const int ring = t / 4;
                    const float back = std::max(body.halfU, body.halfV) + cellar.halfU + 2.5f + 4.0f * float(ring / 5);
                    static constexpr float kAside[5] = {0.0f, 5.0f, -5.0f, 10.0f, -10.0f};
                    const glm::vec2 c = at + Turned(turn, {-back, kAside[ring % 5]});
                    if (map.site.placed && length(c - keep) < kDomeClear + reach) continue;
                    if (length(c - village) < kVillageClear + reach) continue;
                    const size_t sites = out.sites.size(), lotCount = lots.size();
                    if (!place(LandStructureKind::RuinCellar, c, turn, hash, cluster)) continue;
                    const LandStructureSite& made = out.sites.back();
                    done = made.plan.walkFrom.y - made.ground <= kCellarStair && made.ground > 2.0f;
                    if (!done) {
                        out.sites.resize(sites);
                        lots.resize(lotCount);
                        continue;
                    }
                    out.sites.back().group = LandStructureGroup::Puzzle;
                    --want;
                }
            }
            groundCap = 80.0f;
        }

        PlanSmugglers(map, land, out);
        PlanFloodedCave(map, land, out);
        IndexLandStructures(out, vs);
        return out;
    }
}
