// Hollowkeep v2's plan and stamper (docs/design/castle-siege.md, fortress.md): the plan is pinned by a golden hash; the
// terrain records make the mound, the crags and the road; walls stand on battered granite foundations with ashlar faces
// and a rubble core; blocks are hollow with floors; the column classes still bound the stamped castle.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <tuple>
#include <set>
#include <string>
#include <vector>

import vortex.voxel;

using namespace vortex::voxel;

namespace {
    /// FortPlan::terraces indices (the planner's wards: the barbican, the outer ward, the core, the Horn, the keep).
    constexpr size_t kTerraceBarbican = 0, kTerraceOuter = 1, kTerraceCore = 2, kTerraceKeep = 4;
    /// A plain (the starter region) with a mountain knoll on it, a ridge to the west, the sea to the south.
    LandSource FortKnoll() {
        LandSource s;
        s.width = 200;
        s.height = 160;
        s.metresPerPixel = 5.0f;
        s.heights.resize(size_t(200) * 160);
        s.biomes.resize(s.heights.size());
        s.regions.resize(s.heights.size());
        for (int z = 0; z < 160; ++z)
            for (int x = 0; x < 200; ++x) {
                const size_t i = size_t(z) * 200 + size_t(x);
                if (z >= 140) {
                    s.heights[i] = -6.0f;
                    s.biomes[i] = uint8_t(LandBiome::Sea);
                    continue;
                }
                if (x < 70) {
                    s.heights[i] = 20.0f + float(std::min(70 - x, 30)) * 3.0f;
                    s.biomes[i] = uint8_t(LandBiome::Mountain);
                    s.regions[i] = 6;
                    continue;
                }
                s.heights[i] = 3.0f + float(x - 70) * 0.02f + float(140 - z) * 0.03f;
                s.biomes[i] = uint8_t(LandBiome::Grassland);
                s.regions[i] = 2;
                const float dx = float(x - 110), dz = float(z - 60);
                const float d = std::sqrt(dx * dx + dz * dz);
                if (d < 18.0f) {
                    s.heights[i] += 32.0f * (1.0f - d / 18.0f) - (dz > 0.0f ? dz * 0.2f : 0.0f);
                    s.biomes[i] = uint8_t(LandBiome::Mountain);
                    s.regions[i] = 6;
                }
            }
        s.starterRegion = 2;
        return s;
    }

    struct FortWorld {
        std::shared_ptr<const LandMap> map;
        LandGeneratorSettings land;
        FortPlan plan;
        std::shared_ptr<IWorldGenerator> generator;
    };

    const FortWorld& FortSetup() {
        static const FortWorld w = [] {
            FortWorld out;
            out.map = std::make_shared<const LandMap>(BakeLand(FortKnoll()));
            MaterialLibrary library;
            out.land.materials = RegisterDefaultWorldMaterials(library);
            out.land.origin = LandWorldOrigin(*out.map);
            out.plan = PlanFort(*out.map, out.land);
            out.generator = CreateLandGenerator(out.map, out.land);
            return out;
        }();
        return w;
    }

    uint8_t VoxelAt(const IWorldGenerator& generator, float voxelSize, glm::vec3 world) {
        const glm::ivec3 v(int(std::floor(world.x / voxelSize)), int(std::floor(world.y / voxelSize)), int(std::floor(world.z / voxelSize)));
        const glm::ivec3 c(v.x >> 5, v.y >> 5, v.z >> 5);
        auto chunk = std::make_unique<Chunk>();
        const ChunkContent content = generator.Generate(c, *chunk);
        if (content.kind != ChunkKind::Dense) return content.uniformId;   // an empty or uniform chunk leaves its ids unset
        return chunk->Get(v.x - c.x * kChunkSize, v.y - c.y * kChunkSize, v.z - c.z * kChunkSize);
    }

    /// The longest curtain run without a gap, or nullptr.
    const FortRecord* LongCurtainRun(const FortPlan& plan) {
        const FortRecord* best = nullptr;
        float bestLen = 0.0f;
        for (const FortRecord& r : plan.records) {
            if (r.shape != FortShape::Wall || r.half < 1.2f || r.gapHi >= r.gapLo || r.part != FortPart::Curtain) continue;
            const float len = glm::length(r.b - r.a);
            if (len > bestLen) {
                bestLen = len;
                best = &r;
            }
        }
        return best;
    }

    /// Hollowkeep's stamped voxels around a point: the chunk's hash (part of the golden hash).
    uint64_t StampedChunk(const FortWorld& w, glm::vec3 world) {
        const float vs = w.land.voxelSize;
        const glm::ivec3 v(int(std::floor(world.x / vs)), int(std::floor(world.y / vs)), int(std::floor(world.z / vs)));
        auto chunk = std::make_unique<Chunk>();
        w.generator->Generate(glm::ivec3(v.x >> 5, v.y >> 5, v.z >> 5), *chunk);
        return ChunkHash(*chunk);
    }
}

namespace {
    struct CachedVoxels {
        const FortWorld& w;
        std::map<std::tuple<int, int, int>, std::pair<std::unique_ptr<Chunk>, ChunkContent>> chunks;
        uint8_t At(glm::vec3 world) {
            const float vs = w.land.voxelSize;
            const glm::ivec3 v(int(std::floor(world.x / vs)), int(std::floor(world.y / vs)), int(std::floor(world.z / vs)));
            const glm::ivec3 c(v.x >> 5, v.y >> 5, v.z >> 5);
            auto& [chunk, content] = chunks[{c.x, c.y, c.z}];
            if (!chunk) {
                chunk = std::make_unique<Chunk>();
                content = w.generator->Generate(c, *chunk);
            }
            if (content.kind != ChunkKind::Dense) return content.uniformId;
            return chunk->Get(v.x - c.x * kChunkSize, v.y - c.y * kChunkSize, v.z - c.z * kChunkSize);
        }
        /// A point of the plan's frame (x east, the design's height over its ward, z south): lifted by its ward's lift.
        uint8_t Plan(float x, float h, float z) { return At(FortFramePoint(w.plan, glm::vec3(x, h, z))); }
        /// A point of the plan's frame at a height over the base (the outer ward's terrace), with no lift.
        uint8_t Over(float x, float h, float z) {
            const glm::vec3 p = FortFramePoint(w.plan, glm::vec3(x, 0.0f, z));
            return At(glm::vec3(p.x, w.plan.base + h, p.z));
        }
    };

    /// The ground after the plan's terrain records at world (x, z).
    float Designed(const FortWorld& w, glm::vec2 p) { return FortGroundAt(w.plan, p.x, p.y, LandHeight(*w.map, w.land, p.x, p.y)); }

    /// A wall's outward normal as the stamper takes it.
    glm::vec2 Outward(const FortWorld& w, const FortRecord& r) {
        const glm::vec2 d = glm::normalize(r.b - r.a);
        glm::vec2 n(d.y, -d.x);
        if (r.out.x != 0.0f || r.out.y != 0.0f) {
            if (glm::dot(n, r.out) < 0.0f) n = -n;
        } else if (glm::dot(n, (r.a + r.b) * 0.5f - w.plan.keep) < 0.0f) {
            n = -n;
        }
        return n;
    }
}

TEST(Fort, GoldenHash) {
    const FortWorld& w = FortSetup();
    ASSERT_TRUE(w.plan.placed);
    EXPECT_EQ(FortPlanHash(w.plan), FortPlanHash(PlanFort(*w.map, w.land)));
    // The plan's records and the stamper's voxels at G1, G2, a tower, the core and the keep: a change to either changes it.
    uint64_t hash = FortPlanHash(w.plan);
    for (const glm::vec3 at : {glm::vec3(0.0f, 1.0f, 12.0f), glm::vec3(19.0f, 2.0f, 5.0f), glm::vec3(54.0f, 4.0f, 0.0f), glm::vec3(60.0f, 5.0f, 40.0f),
                               glm::vec3(102.0f, 14.0f, 40.0f), glm::vec3(60.0f, -6.0f, 64.0f)})
        hash = hash * 0x100000001b3ull ^ StampedChunk(w, FortFramePoint(w.plan, at));
    std::printf("Fort golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, kFortGoldenHash);
}

TEST(Fort, TheFrameStandsOnTheSummitAndMovesTheLeastGround) {
    const FortWorld& w = FortSetup();
    const FortPlan& p = w.plan;
    EXPECT_NEAR(glm::length(p.east), 1.0f, 1.0e-6f);
    EXPECT_TRUE(std::abs(p.east.x) == 1.0f || std::abs(p.east.y) == 1.0f) << "the frame turns in quarter turns";
    EXPECT_NEAR(glm::dot(p.east, p.south), 0.0f, 1.0e-6f);
    EXPECT_NEAR(p.east.x * p.south.y - p.east.y * p.south.x, 1.0f, 1.0e-6f) << "a turn, never a mirror: the road keeps the wall on its right";
    const glm::vec3 keep = FortFramePoint(p, glm::vec3(102.0f, 12.0f, 40.0f));
    EXPECT_NEAR(keep.x, p.keep.x, 1.0e-3f);
    EXPECT_NEAR(keep.z, p.keep.y, 1.0e-3f);
    // castle-siege.md "The castle on its hill" 5: the keep up to 8 m from the site's summit along each axis.
    EXPECT_LE(std::abs(p.keep.x - (w.land.origin.x + p.site.x)), 8.0f + 1.0e-3f) << "the keep near the site's summit";
    EXPECT_LE(std::abs(p.keep.y - (w.land.origin.y + p.site.z)), 8.0f + 1.0e-3f) << "the keep near the site's summit";
    EXPECT_GE(p.base, p.site.keepGround - 24.0f - 1.0e-3f);
    EXPECT_LE(p.base, p.site.keepGround - 8.0f + 1.0e-3f);
    EXPECT_EQ(p.keepGround, p.base + p.terraces[kTerraceKeep]) << "the keep's floor on the Anvil's terrace";
}

TEST(Fort, TheWardsFloorsLieAtTheirLevels) {
    // castle-siege.md "Heights and sections": the barbican -1 m, the outer ward 0, the core +4, the Horn +10 and the
    // Anvil +12 over the outer ward's floor; each floor's top 0.25 m is its cover and air stands over it.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    CachedVoxels voxels{w, {}};
    struct Floor {
        float x, z, level;
        uint8_t cover;
    };
    for (const Floor f : {Floor{6.0f, 4.0f, -1.0f, m.gravel}, Floor{60.0f, 14.0f, 0.0f, m.dirt}, Floor{47.0f, 36.0f, 4.0f, m.dirt},
                          Floor{17.0f, 43.0f, 10.0f, m.basalt}, Floor{112.5f, 40.0f, 12.0f, m.dirt}}) {
        const glm::vec3 at = FortFramePoint(w.plan, glm::vec3(f.x, f.level, f.z));
        EXPECT_NEAR(Designed(w, glm::vec2(at.x, at.z)), at.y, 1.0e-3f) << "the floor at (" << f.x << ", " << f.z << ")";
        EXPECT_EQ(voxels.Plan(f.x, f.level - 0.125f, f.z), f.cover) << "the cover at (" << f.x << ", " << f.z << ")";
        EXPECT_EQ(voxels.Plan(f.x, f.level + 0.5f, f.z), 0) << "air over (" << f.x << ", " << f.z << ")";
    }
}

TEST(Fort, CragAndScarpFacesAreBasaltTooSteepToWalkUp) {
    // A face rises more than the bench's walk step (0.5 m) from one voxel column to the next: no foot path climbs a crag
    // or the mound's scarp (castle-siege.md "Plan": "no foot path, a spell climbs it").
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    int faces = 0;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Crag) continue;
        // Along the ray from each corner outward, the face steps more than 0.5 m from one column to the next.
        glm::vec2 mid(0.0f);
        for (int i = 0; i < int(r.corners); ++i) mid += glm::vec2(r.points[size_t(i)].x, r.points[size_t(i)].y);
        mid /= float(r.corners);
        for (int i = 0; i < int(r.corners); ++i) {
            const glm::vec2 c(r.points[size_t(i)].x, r.points[size_t(i)].y), out = glm::normalize(c - mid);
            float prev = Designed(w, c - out * 0.5f);
            for (float s = 0.0f; s < 6.0f; s += vs) {
                const float g = Designed(w, c + out * s);
                if (std::abs(g - prev) > 0.5f) ++faces;   // more than the walk step between 2 columns
                prev = g;
            }
        }
    }
    EXPECT_GT(faces, 20);
    // The outer ward's terrace between T2 and T3 (its edge at -2.5), under its cover: its granite retaining wall.
    EXPECT_EQ(voxels.Plan(65.0f, -0.5f, -2.25f), w.land.materials.granite) << "the terrace's retaining wall";
}

namespace {
    /// The signed distance from p to a terrain record's level part: a Crag's outline, a Road's bed (negative or 0 on it).
    float LevelDistance(const FortRecord& r, glm::vec2 p) {
        float best = 1.0e30f;
        bool inside = false;
        const int n = int(r.corners);
        for (int i = 0; i < n; ++i) {
            if (r.shape == FortShape::Road && i + 1 >= n) break;
            const glm::vec3 a3 = r.points[size_t(i)], b3 = r.points[size_t((i + 1) % n)];
            const glm::vec2 a(a3.x, a3.y), b(b3.x, b3.y), d = b - a;
            if (r.shape == FortShape::Crag && (a.y > p.y) != (b.y > p.y) && p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y)) inside = !inside;
            const float t = std::clamp(glm::dot(p - a, d) / std::max(glm::dot(d, d), 1.0e-6f), 0.0f, 1.0f);
            best = std::min(best, glm::length(p - (a + d * t)));
        }
        if (r.shape == FortShape::Road) return best - r.half;
        return inside ? -best : best;
    }

    /// Where the castle's terrain meets the natural hill (castle-siege.md "The castle on its hill" 8): a sample off every
    /// level part of the plan whose neighbour 0.5 m away lies on the plan's ground (shaped by it) more than a bank of 2 in
    /// 1 (and a voxel) lower. That is a sheer cut into the hill: the "box of chunks" of the owner's report.
    struct SheerCuts {
        int count = 0;
        float worst = 0.0f;
        int high = -1, low = -1;   // the worst step's records whose level part each side is on (-1: none)
        float highGround = 0.0f, lowGround = 0.0f, lowNatural = 0.0f;
        glm::vec2 at{0.0f};
    };
    SheerCuts FindSheerCuts(const FortWorld& w) {
        std::vector<const FortRecord*> terrain;
        glm::vec2 lo(1.0e30f), hi(-1.0e30f);
        const float vs = w.land.voxelSize;
        for (const FortRecord& r : w.plan.records) {
            if (r.shape != FortShape::Crag && r.shape != FortShape::Road) continue;
            terrain.push_back(&r);
            lo = glm::min(lo, glm::vec2(float(r.min.x), float(r.min.z)) * vs);
            hi = glm::max(hi, glm::vec2(float(r.max.x), float(r.max.z)) * vs);
        }
        const float step = 0.5f;
        const int nx = int((hi.x - lo.x) / step) + 1, nz = int((hi.y - lo.y) / step) + 1;
        std::vector<float> designed(size_t(nx) * size_t(nz)), natural(designed.size());
        std::vector<uint8_t> level(designed.size()), ward(designed.size()), flank(designed.size());   // flank: rock built up in ledges, no cut
        FortPlan bare = w.plan;
        std::erase_if(bare.records, [](const FortRecord& r) { return !r.runs.empty(); });
        std::vector<const FortRecord*> rec(designed.size(), nullptr);
        for (int z = 0; z < nz; ++z)
            for (int x = 0; x < nx; ++x) {
                const glm::vec2 p = lo + glm::vec2(float(x), float(z)) * step;
                const size_t i = size_t(z) * size_t(nx) + size_t(x);
                natural[i] = LandHeight(*w.map, w.land, p.x, p.y);
                designed[i] = FortGroundAt(w.plan, p.x, p.y, natural[i]);
                flank[i] = designed[i] > FortGroundAt(bare, p.x, p.y, natural[i]) + 1.0e-3f ? 1 : 0;
                // On a level part, or on its sheer face's rim: the last such record owns the point; on any ward's it is
                // that ward's face (a retaining wall).
                for (const FortRecord* r : terrain)
                    if (LevelDistance(*r, p) <= 0.5f * vs) {
                        level[i] = 1;
                        ward[i] |= r->shape == FortShape::Crag && (r->trim & FortTrim_Ward) != 0 ? 1 : 0;
                        rec[i] = r;
                    }
            }
        // The terrain records each prefix of the plan holds: the last record that changes a point's ground shaped it.
        std::vector<FortPlan> prefix(terrain.size());
        for (size_t k = 0; k < terrain.size(); ++k) {
            prefix[k] = w.plan;
            prefix[k].records.clear();
            for (size_t j = 0; j <= k; ++j) prefix[k].records.push_back(*terrain[j]);
        }
        const auto shapedBy = [&](glm::vec2 p, float natural) {
            const FortRecord* who = nullptr;
            float g = natural;
            for (size_t k = 0; k < terrain.size(); ++k) {
                const float next = FortGroundAt(prefix[k], p.x, p.y, natural);
                if (std::abs(next - g) > 1.0e-4f) who = terrain[k];
                g = next;
            }
            return who;
        };
        SheerCuts out;
        const auto pair = [&](size_t a, size_t b, glm::vec2 p) {
            if (designed[a] < designed[b]) std::swap(a, b);   // a the higher
            const bool shaped = level[b] || std::abs(designed[b] - natural[b]) > 0.25f;
            const float drop = designed[a] - designed[b];
            if (ward[a] || flank[a] || !shaped || drop <= 2.0f * step + vs) return;
            // A step from a record's level part down to ground another record shaped is a face the plan lays out.
            if (level[a]) {
                const glm::vec2 pb = lo + glm::vec2(float(b % size_t(nx)), float(b / size_t(nx))) * step;
                const FortRecord* who = shapedBy(pb, natural[b]);
                if (who && who != rec[a]) return;
            }
            ++out.count;
            if (drop > out.worst) {
                out.worst = drop;
                out.at = p;
                out.high = rec[a] ? int(rec[a] - w.plan.records.data()) : -1;
                out.low = rec[b] ? int(rec[b] - w.plan.records.data()) : -1;
                out.highGround = designed[a];
                out.lowGround = designed[b];
                out.lowNatural = natural[b];
            }
        };
        for (int z = 0; z < nz; ++z)
            for (int x = 0; x < nx; ++x) {
                const size_t i = size_t(z) * size_t(nx) + size_t(x);
                const glm::vec2 p = lo + glm::vec2(float(x), float(z)) * step;
                if (x + 1 < nx) pair(i, i + 1, p);
                if (z + 1 < nz) pair(i, i + size_t(nx), p);
            }
        return out;
    }
}

TEST(Fort, TheHillMeetsTheTerracesInBanksNotSheerCuts) {
    // castle-siege.md "The castle on its hill" 8 (the owner's playtest of 2026-12-10: the castle does not adapt to its
    // hill): where a terrace, a berm, a ditch, the camp or a road cuts into the natural hill, the hill falls to it in a
    // bank (1 in 1 in earth, 2 in 1 in rock), never in a sheer cut. A terrace's face over a lower ward or over the land
    // (its retaining wall) is the plan's own level part and stays sheer.
    const FortWorld& w = FortSetup();
    const SheerCuts cuts = FindSheerCuts(w);
    EXPECT_EQ(cuts.count, 0) << "worst drop " << cuts.worst << " m at (" << cuts.at.x << ", " << cuts.at.y << "): ground "
                             << cuts.highGround << " m (on record " << cuts.high << ") over " << cuts.lowGround << " m (natural "
                             << cuts.lowNatural << " m, on record " << cuts.low << ")";
}

TEST(Fort, TheKeepsRockFallsToTheHillInLedgesNotAsABox) {
    // castle-siege.md "The castle on its hill" 9 (the owner's playtest of 2026-12-15: a solid box of rock with a tower on
    // it): on the sides that face the land and the outer ward the keep's rock leans. Out from the yard's edge the ground
    // falls less than 7 m in any metre, never in one face from the yard to the foot; the hill beside it is not dug away.
    const FortWorld& w = FortSetup();
    const float top = w.plan.base + w.plan.terraces[kTerraceKeep];
    const auto at = [&](float x, float z) {
        const glm::vec3 p = FortFramePoint(w.plan, glm::vec3(x, 0.0f, z));
        return Designed(w, glm::vec2(p.x, p.z));
    };
    struct Ray {
        float x, z, dx, dz;
    };
    std::vector<Ray> rays;
    for (float x = 96.0f; x <= 114.0f; x += 1.0f) rays.push_back({x, 50.0f, 0.0f, 1.0f});    // south
    for (float z = 40.0f; z <= 48.0f; z += 1.0f) rays.push_back({115.0f, z, 1.0f, 0.0f});    // east
    for (float x = 97.0f; x <= 103.0f; x += 1.0f) rays.push_back({x, 30.0f, 0.0f, -1.0f});   // north
    int faces = 0;
    std::set<int> profile;
    for (const Ray& r : rays) {
        float steepest = 0.0f, reach = 0.0f;
        for (float s = 0.0f; s <= 13.0f; s += 0.25f) {
            const float g = at(r.x + r.dx * s, r.z + r.dz * s), next = at(r.x + r.dx * (s + 1.0f), r.z + r.dz * (s + 1.0f));
            steepest = std::max(steepest, g - next);
            if (g > top - 4.0f) reach = s;
        }
        faces += steepest > 7.0f ? 1 : 0;
        profile.insert(int(reach * 4.0f));
    }
    EXPECT_EQ(faces, 0) << "rays of " << rays.size() << " that meet a sheer face of the keep's rock";
    EXPECT_GE(profile.size(), 6u) << "the rock's edge is not one straight line";
    // East and south of the rock, the hill stands as the land left it (no ditch).
    for (float z = 44.0f; z <= 52.0f; z += 2.0f) {
        const glm::vec3 p = FortFramePoint(w.plan, glm::vec3(124.0f, 0.0f, z));
        EXPECT_GE(Designed(w, glm::vec2(p.x, p.z)), LandHeight(*w.map, w.land, p.x, p.z) - 3.0f) << "the hill east of the keep at z " << z;
    }
}

TEST(Fort, TheKeepsWallStepsAlongTheRockAndClosesIt) {
    // castle-siege.md "The castle on its hill" 9: a chain of pieces round the south, east and north of the keep, each joined
    // to the next at one height of their walks, each too high to jump from the ground outside it, and not all at one height;
    // a pier joins it to the east curtain.
    const FortWorld& w = FortSetup();
    std::vector<const FortRecord*> wall;
    for (const FortRecord& r : w.plan.records)
        if (r.part == FortPart::KeepWall) wall.push_back(&r);
    ASSERT_GE(wall.size(), 15u);
    EXPECT_NEAR(glm::dot(wall.front()->a - w.plan.frameOrigin, w.plan.east), 112.0f, 1.0e-2f) << "the pier on the curtain's line";
    wall.erase(wall.begin());
    std::set<int> walks;
    for (size_t i = 0; i < wall.size(); ++i) {
        const FortRecord& r = *wall[i];
        if (i > 0) {
            EXPECT_LT(glm::length(r.a - wall[i - 1]->b), 1.0e-2f) << "piece " << i << " starts where the one before it ends";
            EXPECT_EQ(r.lo, wall[i - 1]->hi) << "the walk goes on at joint " << i;
        }
        walks.insert(int(std::lround(r.hi * 4.0f)));
        const glm::vec2 d = glm::normalize(r.b - r.a), n = Outward(w, r);
        for (float t = 0.0f; t <= glm::length(r.b - r.a); t += 0.5f) EXPECT_GE(FortWalk(r, t), Designed(w, r.a + d * t + n * (r.half + 1.0f)) + 2.0f) << "piece " << i;
        EXPECT_GT(glm::dot(n, (r.a + r.b) * 0.5f - w.plan.keep), 0.0f) << "its outer face turns from the keep";
    }
    EXPECT_GE(walks.size(), 4u) << "the wall steps with the rock";
    // It starts on the end of the core's south wall and ends at the inner gate.
    const auto planX = [&](glm::vec2 p) { return glm::dot(p - w.plan.frameOrigin, w.plan.east); };
    EXPECT_LE(planX(wall.front()->a), 90.5f);
    EXPECT_LE(planX(wall.back()->b), 92.0f);
}

TEST(Fort, TheTerracesCutIntoTheKnollAndTheirBanksReachTheHill) {
    // The knoll is a real hill for the castle: some terrace stands under its land (a cut), so the bank test above has
    // something to judge; and each banked terrace's record reaches as far as its bank climbs to the hill, or the bank would
    // end in a sheer step at the record's bounds.
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    int banked = 0;
    float deepest = 0.0f;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Crag || (r.trim & FortTrim_Ward) == 0) continue;
        for (int i = 0; i < int(r.corners); ++i) {
            const glm::vec3 a = r.points[size_t(i)], b = r.points[size_t((i + 1) % int(r.corners))];
            if (a.z <= 0.0f) continue;   // a sheer edge: another ward's face
            ++banked;
            // Out from the edge's middle: the land over the terrace there, and the bank's top at the record's bounds.
            const glm::vec2 mid = 0.5f * (glm::vec2(a.x, a.y) + glm::vec2(b.x, b.y)), along = glm::normalize(glm::vec2(b.x - a.x, b.y - a.y));
            for (const glm::vec2 out : {glm::vec2(along.y, -along.x), glm::vec2(-along.y, along.x)}) {
                if (LevelDistance(r, mid + out * 1.0f) <= 0.0f) continue;   // the inward normal
                deepest = std::max(deepest, LandHeight(*w.map, w.land, mid.x + out.x, mid.y + out.y) - r.hi);
                for (float s = 1.0f; s < 80.0f; s += 1.0f) {
                    const glm::vec2 p = mid + out * s;
                    const bool inBounds = p.x >= float(r.min.x) * vs && p.x < float(r.max.x) * vs && p.y >= float(r.min.z) * vs && p.y < float(r.max.z) * vs;
                    if (inBounds) continue;
                    // Past the bounds the record writes nothing: the land there must stand under the bank's top.
                    EXPECT_LE(LandHeight(*w.map, w.land, p.x, p.y), r.hi + a.z * s + vs) << "a bank ends at the bounds of the terrace at (" << mid.x << ", " << mid.y << ")";
                    break;
                }
            }
        }
    }
    EXPECT_GE(banked, 8) << "the edges of the terraces that meet the land bank";
    EXPECT_GT(deepest, 2.0f) << "some terrace is cut into the knoll";
}

TEST(Fort, WallsAndTowersStandOnTheirGround) {
    // No gap under a wall or a tower (land.md "Foundations" 5, for the castle): along each wall run's middle and in each
    // block's shell the voxel a quarter metre under the designed ground is solid, so the part stands on its footing where a
    // bank or a terrace meets it. A passage, a trench or a stair cut under the ground is the plan's own way and is left
    // out; doors through a wall's foot are the bench's (its floating check follows what holds a part up).
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    const auto carved = [&](glm::vec3 q) {
        const glm::ivec3 v(int(std::floor(q.x / vs)), int(std::floor(q.y / vs)), int(std::floor(q.z / vs)));
        for (const FortRecord& c : w.plan.records) {
            const bool cut = c.shape == FortShape::Trench || c.shape == FortShape::Tunnel || c.shape == FortShape::Vault || c.shape == FortShape::Spiral ||
                             ((c.shape == FortShape::Box || c.shape == FortShape::Beam) && c.id == 0);
            if (cut && v.x >= c.min.x && v.x < c.max.x && v.y >= c.min.y && v.y < c.max.y && v.z >= c.min.z && v.z < c.max.z) return true;
        }
        return false;
    };
    int probes = 0, gaps = 0;
    for (const FortRecord& r : w.plan.records) {
        std::vector<glm::vec2> at;
        if (r.shape == FortShape::Wall && (r.part == FortPart::Curtain || r.part == FortPart::Barbican || r.part == FortPart::InnerWall || r.part == FortPart::KeepWall)) {
            const float len = glm::length(r.b - r.a);
            for (float t = 1.0f; t < len - 1.0f; t += 2.0f)
                if (t < r.gapLo - 1.0f || t > r.gapHi + 1.0f) at.push_back(r.a + (r.b - r.a) * (t / len));
        } else if (r.shape == FortShape::Block && r.block != FortBlock::MageTower) {
            at.push_back(r.a + r.b * (r.half - 0.5f));   // in the shell, half a metre in from its front
        }
        for (const glm::vec2 p : at) {
            const float g = Designed(w, p);
            const glm::vec3 q(p.x, g - 0.25f, p.y);
            if (carved(q)) continue;
            ++probes;
            if (voxels.At(q) == 0) {
                ++gaps;
                ADD_FAILURE() << "a gap at (" << p.x << ", " << g << ", " << p.y << ") under record part " << FortPartName(r.part);
                if (gaps > 5) return;
            }
        }
    }
    EXPECT_GT(probes, 60);
}

TEST(Fort, TheRingRoadClimbsAtMostOneInNineToTheDrawbridge) {
    // The first road record is the ring road; the second the north path (castle-siege.md "The castle on its hill" 7).
    const FortWorld& w = FortSetup();
    std::vector<const FortRecord*> roads;
    for (const FortRecord& r : w.plan.records)
        if (r.shape == FortShape::Road) roads.push_back(&r);
    ASSERT_EQ(roads.size(), 2u);
    const FortRecord* road = roads[0];
    ASSERT_GE(road->corners, 3);
    float length = 0.0f;
    for (int i = 0; i + 1 < int(road->corners); ++i) {
        const glm::vec3 a = road->points[size_t(i)], b = road->points[size_t(i + 1)];
        const float run = glm::length(glm::vec2(b.x - a.x, b.y - a.y));
        length += run;
        EXPECT_LE(std::abs(b.z - a.z), run / 9.0f + 1.0e-3f) << "leg " << i;
        EXPECT_NEAR(Designed(w, glm::vec2(b.x, b.y)), b.z, 1.0e-3f) << "the bed at point " << i + 1;
    }
    EXPECT_GE(length, 100.0f) << "100 m or more round the hill (castle-siege.md: about 200 m; the planner starts it in the open)";
    const glm::vec3 last = road->points[size_t(road->corners - 1)];
    EXPECT_NEAR(last.z, w.plan.gateGround, 1.0e-3f) << "level with the drawbridge";
    CachedVoxels voxels{w, {}};
    const glm::vec3 mid = (road->points[0] + road->points[1]) * 0.5f;
    EXPECT_EQ(voxels.At(glm::vec3(mid.x, mid.z - 0.125f, mid.y)), w.land.materials.gravel) << "a gravel bed";
    // The north path: from the bridge's apron, at most 1 in 9, on its designed bed.
    const FortRecord& path = *roads[1];
    ASSERT_GE(path.corners, 3);
    EXPECT_NEAR(path.points[0].z, w.plan.base + w.plan.terraces[kTerraceBarbican], 1.0e-3f) << "level with the apron";
    for (int i = 0; i + 1 < int(path.corners); ++i) {
        const glm::vec3 a = path.points[size_t(i)], b = path.points[size_t(i + 1)];
        EXPECT_LE(std::abs(b.z - a.z), glm::length(glm::vec2(b.x - a.x, b.y - a.y)) / 9.0f + 1.0e-3f) << "the path's leg " << i;
        EXPECT_NEAR(Designed(w, glm::vec2(b.x, b.y)), b.z, 1.0e-3f) << "the path's bed at point " << i + 1;
    }
}

TEST(Fort, WallsStandOnBatteredGraniteFoundationsWithAshlarFacesAndARubbleCore) {
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const FortRecord* longest = LongCurtainRun(w.plan);
    ASSERT_NE(longest, nullptr);
    const FortRecord& run = *longest;
    const float len = glm::length(run.b - run.a);
    ASSERT_GT(len, 6.0f);
    const glm::vec2 d = (run.b - run.a) / len, n = Outward(w, run);
    // Half way between the run's first and second buttress (the stamper's spacing), clear of the towers at its ends.
    const int buttresses = len > 10.0f ? int(std::floor(len / 7.0f)) : 0;
    const float along = len / float(buttresses + 1) * 1.5f;
    const glm::vec2 p = run.a + d * along;
    const float walk = FortWalk(run, along);
    const float g = Designed(w, p);
    const float vs = w.land.voxelSize;
    const auto at = [&](float s, float y) {
        const glm::vec2 q = p + n * s;
        return VoxelAt(*w.generator, vs, glm::vec3(q.x, y, q.y));
    };
    EXPECT_EQ(at(0.0f, g - 1.0f), m.granite) << "the foundation reaches under the ground";
    const glm::vec2 foot = p + n * (run.half + 0.5f);
    {
        const uint8_t flare = at(run.half + 0.5f, Designed(w, foot) + 0.4f);
        EXPECT_TRUE(flare == m.granite || flare == m.graniteDamp) << "the batter flares at the foot (damp on a shaded face)";
    }
    EXPECT_NE(at(run.half + 0.5f, walk - 3.0f), m.granite) << "the batter stops above the foot";
    EXPECT_EQ(at(run.half - 0.3f, walk - 3.0f), m.ashlar) << "the outer face";
    EXPECT_EQ(at(0.0f, walk - 3.0f), m.rubbleCore) << "the core";
    EXPECT_EQ(at(-run.half + 0.3f, walk - 3.0f), m.ashlar) << "the inner face";
    EXPECT_EQ(at(run.half - 0.25f, walk + 0.5f), m.ashlar) << "the parapet";
    EXPECT_EQ(at(-run.half + 0.5f, walk + 0.5f), 0) << "the wall walk is open";
}

TEST(Fort, TheWallWalksAreLevelPerWardAndTheRampClimbsOneInThirteen) {
    // The curtain's walk stands 8.8 m over the outer ward, the barbican's 8.8 m over its terrace (its walks climb to the
    // curtain's at G2), the core's 8.8 m over the core; the ramp's walk (the way up) climbs from the outer ward's floor to
    // the core's terrace at G3's passage (castle-siege.md "The castle on its hill" 4).
    const FortWorld& w = FortSetup();
    const auto& t = w.plan.terraces;
    const float curtainWalk = w.plan.base + t[kTerraceOuter] + 8.8f, barbicanWalk = w.plan.base + t[kTerraceBarbican] + 1.0f + 8.8f;   // its lift: terrace - (-1)
    int curtain = 0, core = 0, ramps = 0;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Wall) continue;
        if (r.part == FortPart::Curtain) {
            EXPECT_NEAR(r.lo, curtainWalk, 1.0e-3f);
            EXPECT_NEAR(r.hi, curtainWalk, 1.0e-3f);
            ++curtain;
        } else if (r.part == FortPart::Barbican) {
            for (const float end : {r.lo, r.hi})
                EXPECT_TRUE(std::abs(end - barbicanWalk) < 1.0e-3f || std::abs(end - curtainWalk) < 1.0e-3f) << "a barbican walk's end at " << end;
            ++curtain;
        } else if (r.part == FortPart::InnerWall) {
            EXPECT_NEAR(r.hi, w.plan.base + t[kTerraceCore] + 8.8f, 1.0e-3f);   // the Horn's west wall rises to it from the barbican's walk
            ++core;
        } else if (r.part == FortPart::Ramp) {
            EXPECT_NEAR(r.lo, w.plan.base, 1.0e-3f);
            EXPECT_NEAR(r.hi, w.plan.base + t[kTerraceCore], 1.0e-3f);
            const float ramp = glm::length(r.b - r.a) - r.flatA - r.flatB;
            EXPECT_LE((r.hi - r.lo) / ramp, 1.0f / 12.5f);
            ++ramps;
        }
    }
    EXPECT_GE(curtain, 13);
    EXPECT_EQ(core, 4);
    EXPECT_EQ(ramps, 1);
}

TEST(Fort, TheKeepIsHollowOnItsKeelWithTimberFloors) {
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize, g0 = w.plan.keepGround;
    const glm::vec2 c = w.plan.keep;
    EXPECT_EQ(VoxelAt(*w.generator, vs, glm::vec3(c.x, g0 - 0.25f, c.y)), m.bedrock) << "the sanctum's keel floor";
    EXPECT_EQ(VoxelAt(*w.generator, vs, glm::vec3(c.x, g0 + 2.0f, c.y)), 0) << "the sanctum is open";
    EXPECT_EQ(VoxelAt(*w.generator, vs, glm::vec3(c.x, g0 + 5.1f, c.y)), m.planks) << "the first timber floor";
    EXPECT_EQ(VoxelAt(*w.generator, vs, glm::vec3(c.x + 7.9f, g0 + 2.0f, c.y + 7.9f)), m.granite) << "the lower shell";
}

TEST(Fort, ColumnClassesBoundTheStampedCastle) {
    // Every chunk the castle crosses is the same whether or not classified rows are skipped: the column classes
    // (empty above, solid below) never cut a stamped voxel off.
    const FortWorld& w = FortSetup();
    LandGeneratorSettings full = w.land;
    full.skipClassifiedRows = false;
    const auto every = CreateLandGenerator(w.map, full);
    int castle = 0;
    auto a = std::make_unique<Chunk>(), b = std::make_unique<Chunk>();
    for (const FortRecord& r : w.plan.records) {
        if (r.shape == FortShape::Box) continue;
        int compared = 0;   // per record, so every wall, tower and the keep is compared, not only the terrain
        const glm::ivec2 lo(r.min.x >> 5, r.min.z >> 5), hi((r.max.x - 1) >> 5, (r.max.z - 1) >> 5);
        const int stride = r.shape == FortShape::Crag || r.shape == FortShape::Road ? 3 : 1;
        for (int cz = lo.y; cz <= hi.y; cz += stride)
            for (int cx = lo.x; cx <= hi.x; cx += stride) {
                const ColumnClass c = w.generator->ClassifyColumn(cx, cz);
                ASSERT_TRUE(c.known);
                for (int row = c.solidBelow - 1; row <= c.emptyFrom && compared < 40; ++row) {
                    *a = Chunk{};
                    *b = Chunk{};
                    const ChunkContent ca = w.generator->Generate(glm::ivec3(cx, row, cz), *a);
                    every->Generate(glm::ivec3(cx, row, cz), *b);
                    if (row >= c.emptyFrom || row < c.solidBelow) {
                        const uint8_t expected = row >= c.emptyFrom ? 0 : c.solidId;
                        for (uint8_t id : b->ids) ASSERT_EQ(id, expected) << cx << " " << row << " " << cz;
                        EXPECT_NE(ca.kind, ChunkKind::Dense);
                    } else {
                        EXPECT_EQ(ChunkHash(*a), ChunkHash(*b)) << cx << " " << row << " " << cz;
                    }
                    for (uint8_t id : b->ids) castle += id == w.land.materials.ashlar ? 1 : 0;
                    ++compared;
                }
            }
    }
    EXPECT_GT(castle, 10);
}

TEST(Fort, TowersHaveSplayedSlitsAndASpiralStairToTheRoof) {
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    const FortRecord* tower = nullptr;
    for (const FortRecord& r : w.plan.records)
        if (r.shape == FortShape::Block && r.block == FortBlock::Tower && tower == nullptr) tower = &r;
    ASSERT_NE(tower, nullptr);
    const glm::vec2 c = tower->a, o = tower->b, side(-o.y, o.x);
    const auto at = [&](glm::vec2 q, float y) {
        const glm::vec2 p = c + o * q.x + side * q.y;
        return VoxelAt(*w.generator, vs, glm::vec3(p.x, y, p.y));
    };
    // The second storey's front slit, 1.5 m over its floor.
    const float y = tower->lo + 3.25f + 1.5f;
    EXPECT_EQ(at(glm::vec2(tower->half - 0.06f, 0.0f), y), 0) << "the slit opens at the outer face";
    EXPECT_NE(at(glm::vec2(tower->half - 0.06f, 0.3f), y), 0) << "it is narrow outside";
    EXPECT_EQ(at(glm::vec2(tower->half - 1.44f, 0.4f), y), 0) << "it splays to 1 m inside";
    // Walk the stair: every step stands under 1.875 m of headroom, up to the roof.
    int steps = 0;
    for (int i = 0;; ++i) {
        const int s = i % 12;
        const float top = float(i / 12) * 3.0f + float(s + 1) * 0.25f;
        if (top > tower->hi - tower->lo) break;
        const float angle = (30.0f * float(s) + 15.0f) * 3.14159265f / 180.0f;
        const glm::vec2 q(0.6f * std::cos(angle), 0.6f * std::sin(angle));
        EXPECT_NE(at(q, tower->lo + top - 0.125f), 0) << "step " << i;
        for (float h = 0.125f; h < 1.875f; h += 0.25f) EXPECT_EQ(at(q, tower->lo + top + h), 0) << "headroom over step " << i;
        ++steps;
    }
    EXPECT_GE(steps, 50);
}

TEST(Fort, EverySpiralStairClimbsToItsTopAndOpensOntoEachFloor) {
    // Every Spiral record and every block's shaft: each step stands under 1.875 m of headroom up to the top, the step flush
    // with the top opens onto solid ground beside the shaft with headroom over it, and so does the step flush with each
    // storey's floor. The shafts are wide enough for a player (radius 0.3 m) beside the newel.
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    const auto clear = [&](glm::vec2 p, float floor) {
        for (float h = 0.125f; h < 1.875f; h += 0.25f)
            if (VoxelAt(*w.generator, vs, glm::vec3(p.x, floor + h, p.y)) != 0) return false;
        return true;
    };
    // The top face of the voxels whose centres lie under h: where a surface at h stands in the voxels.
    const auto snap = [&](float h) { return std::ceil(h / vs - 0.5f) * vs; };
    int stairs = 0, floorExits = 0;
    for (const FortRecord& r : w.plan.records) {
        const FortStair st = FortStairOf(r);
        if (st.radius <= 0.0f) continue;
        ++stairs;
        const bool block = r.shape == FortShape::Block;
        const std::string name = std::string(block ? "block" : "spiral") + " at (" + std::to_string(r.a.x) + ", " + std::to_string(r.a.y) + ")";
        EXPECT_GE(st.radius - 0.2f, 0.75f) << name << ": a 0.75 m ring beside the newel";
        const glm::vec2 o = block ? r.b : glm::vec2(1.0f, 0.0f), side(-o.y, o.x);
        const auto dirOf = [&](int sector) {
            const float angle = (30.0f * float(sector) + 15.0f) * 3.14159265f / 180.0f;
            return o * std::cos(angle) + side * std::sin(angle);
        };
        const float walk = 0.5f * (0.2f + st.radius);
        // The storeys' floor tops (blocks only), which a flush step must open onto.
        std::vector<float> floors;
        if (block) {
            const bool keep = r.block == FortBlock::Keep, mage = r.block == FortBlock::MageTower;
            const float first = keep ? 5.0f : mage ? kMageTowerStorey - 0.25f : 3.0f, step = keep ? 6.0f : mage ? kMageTowerStorey : 3.0f;
            for (float f = r.lo + first + 0.25f; f < r.hi - 2.5f; f += step) floors.push_back(f);
        }
        float last = st.foot;
        int lastSector = -1, steps = 0;
        for (int j = 0;; ++j) {
            const int k = j % 12;   // the step's rank in its turn: its top is 0.25 (k + 1) over the turn's foot
            const float top = st.foot + float(j / 12) * 3.0f + 0.25f * float(k + 1);
            if (top > st.top + 1.0e-3f) break;
            const float stand = snap(top);
            const int sector = ((k - st.phase) % 12 + 12) % 12;
            const glm::vec2 d = dirOf(sector), p = st.centre + d * walk;
            EXPECT_NE(VoxelAt(*w.generator, vs, glm::vec3(p.x, stand - 0.125f, p.y)), 0) << name << ": step " << j;
            EXPECT_TRUE(clear(p, stand)) << name << ": headroom over step " << j;
            for (const float f : floors) {
                if (std::abs(snap(f) - stand) > 1.0e-3f) continue;
                const glm::vec2 out = st.centre + d * (st.radius + 0.375f);
                // A floor a wall walk's landing replaces (a tower's storey under its door) may be missing.
                if (VoxelAt(*w.generator, vs, glm::vec3(out.x, stand - 0.125f, out.y)) == 0) continue;
                EXPECT_TRUE(clear(out, stand)) << name << ": headroom where the step at " << f - r.lo << " m opens onto its floor";
                ++floorExits;
            }
            last = top;
            lastSector = sector;
            ++steps;
        }
        // The last step lies at most a step (0.25 m) under the top.
        EXPECT_LE(snap(st.top) - snap(last), 0.25f + 1.0e-3f) << name << ": the last step is a step under the top";
        ASSERT_GE(lastSector, 0) << name;
        EXPECT_GE(steps, 12) << name;
        const glm::vec2 out = st.centre + dirOf(lastSector) * (st.radius + 0.375f);
        EXPECT_NE(VoxelAt(*w.generator, vs, glm::vec3(out.x, snap(st.top) - 0.125f, out.y)), 0) << name << ": ground beside the top step";
        EXPECT_TRUE(clear(out, snap(st.top))) << name << ": the top step opens into the open";
    }
    EXPECT_GE(stairs, 12) << "T1-T6, the Horn tower, G1's 2 gate towers, the keep, the drain and the undercroft";
    EXPECT_GE(floorExits, 20);
}

TEST(Fort, EveryFlankTowerOpensOntoItsWallWalks) {
    // From each walk, through the door on its centre line, there is 1.875 m of headroom just inside the tower.
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    int doors = 0;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Block || r.block == FortBlock::Keep) continue;
        const glm::vec2 side(-r.b.y, r.b.x);
        for (const int sign : {1, -1}) {
            const float walk = sign > 0 ? r.walkLeft : r.walkRight;
            if (walk < -1.0e29f) continue;
            const glm::vec2 at = sign > 0 ? glm::vec2(r.walkLeftU, r.walkLeftV) : glm::vec2(r.walkRightU, r.walkRightV);
            const glm::vec2 dir = sign > 0 ? r.walkLeftDir : r.walkRightDir;
            // The Horn tower's north door opens onto the walkway, which stands 0.375 m clear of it (a set piece).
            const bool walkwayDoor = r.lo > w.plan.base + 5.0f && sign > 0;
            for (const float depth : {0.2f, -1.0f}) {
                if (depth > 0.0f && walkwayDoor) continue;
                const glm::vec2 q = at + dir * depth;
                const glm::vec2 p = r.a + r.b * q.x + side * q.y;
                EXPECT_NE(VoxelAt(*w.generator, vs, glm::vec3(p.x, walk - 0.125f, p.y)), 0) << "the floor under the door, depth " << depth;
                for (float h = 0.125f; h < 1.875f; h += 0.25f)
                    EXPECT_EQ(VoxelAt(*w.generator, vs, glm::vec3(p.x, walk + h, p.y)), 0)
                        << "headroom at " << h << " m, depth " << depth << ", block at (" << r.a.x << ", " << r.a.y << "), side " << sign;
            }
            ++doors;
        }
    }
    EXPECT_GE(doors, 17) << "T1-T6 (12), G1's gate towers (4), the Horn tower (1)";
}

TEST(Fort, TheGatePassagesLeadFromTheRoadToTheCore) {
    // G1 through the barbican's west wall, G2's vaulted passage with its outer groove, the ramp, G3's dog-leg: open to
    // 2 m over each floor (castle-siege.md "Gates and doors").
    const FortWorld& w = FortSetup();
    CachedVoxels voxels{w, {}};
    // Floors over the base (no lift): the barbican's terrace, the outer ward's (0) and the core's.
    const auto open = [&](float x, float floor, float z) {
        for (float h = 0.125f; h < 2.0f; h += 0.25f)
            if (voxels.Over(x, floor + h, z) != 0) return false;
        return voxels.Over(x, floor - 0.125f, z) != 0;
    };
    const float barbican = w.plan.terraces[kTerraceBarbican], core = w.plan.terraces[kTerraceCore];
    for (float x = -9.0f; x <= 1.0f; x += 1.0f) EXPECT_TRUE(open(x, barbican, 12.0f)) << "the drawbridge and G1 at x " << x;
    for (float x = 14.5f; x <= 23.5f; x += 1.0f) EXPECT_TRUE(open(x, 0.0f, 5.0f)) << "G2's passage at x " << x;
    EXPECT_EQ(voxels.Plan(19.0f, 4.0f, 5.0f), 0) << "under G2's vault's crown";
    EXPECT_NE(voxels.Plan(19.0f, 4.0f, 3.1f), 0) << "the vault's haunch";
    for (const float z : {3.0f, 6.9f}) EXPECT_EQ(voxels.Plan(15.0f, 3.0f, z), 0) << "the groove runs across the passage";
    for (float x = 31.0f; x <= 82.0f; x += 3.0f) EXPECT_TRUE(open(x, core * (x - 30.5f) / 51.5f, 25.0f) || open(x, std::floor(core * (x - 30.5f) / 51.5f * 8.0f) / 8.0f, 25.0f)) << "the ramp at x " << x;
    for (float x = 84.5f; x <= 87.5f; x += 1.0f) EXPECT_TRUE(open(x, core, 25.0f)) << "G3 east at x " << x;
    for (float z = 25.0f; z <= 31.5f; z += 1.0f) EXPECT_TRUE(open(87.0f, core, z)) << "G3 south at z " << z;
    EXPECT_NE(voxels.Over(89.5f, core + 1.0f, 25.0f), 0) << "the dog-leg: no way straight on";
}

TEST(Fort, EveryRecordsBoundsHoldAllItWrites) {
    // Each shaped record alone, stamped with its bounds and with them widened by 8 m, on the ground the terrain records
    // before it left, writes the same voxels: no record writes past its bounds. A Box fills its bounds by definition and
    // is left out; a terrain record is compared on its bounds' edge chunks.
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    auto a = std::make_unique<Chunk>(), b = std::make_unique<Chunk>();
    int compared = 0;
    for (size_t i = 0; i < w.plan.records.size(); ++i) {
        const FortRecord& r = w.plan.records[i];
        if (r.shape == FortShape::Box) continue;
        FortPlan before = w.plan;
        before.records.resize(i);
        FortPlan one = w.plan, wide = w.plan;
        one.records = {r};
        wide.records = {r};
        wide.records[0].min -= glm::ivec3(64);
        wide.records[0].max += glm::ivec3(64);
        const bool terrain = r.shape == FortShape::Crag || r.shape == FortShape::Road;
        const glm::ivec3 lo = (r.min - 32) >> 5, hi = (r.max + 32) >> 5;
        for (int cz = lo.z; cz <= hi.z; ++cz)
            for (int cx = lo.x; cx <= hi.x; ++cx) {
                if (terrain && cx > lo.x + 1 && cx < hi.x - 1 && cz > lo.z + 1 && cz < hi.z - 1) continue;
                float ground[kChunkSize * kChunkSize];
                for (int z = 0; z < kChunkSize; ++z)
                    for (int x = 0; x < kChunkSize; ++x) {
                        const float px = (float(cx * kChunkSize + x) + 0.5f) * vs, pz = (float(cz * kChunkSize + z) + 0.5f) * vs;
                        ground[x + z * kChunkSize] = FortGroundAt(before, px, pz, LandHeight(*w.map, w.land, px, pz)) / vs;
                    }
                for (int cy = lo.y; cy <= hi.y; ++cy) {
                    *a = Chunk{};
                    *b = Chunk{};
                    for (uint8_t& id : a->ids) id = w.land.materials.dirt;   // a solid start: writes of air count too
                    for (uint8_t& id : b->ids) id = w.land.materials.dirt;
                    StampFort(one, w.land.materials, vs, glm::ivec3(cx, cy, cz), ground, *a);
                    StampFort(wide, w.land.materials, vs, glm::ivec3(cx, cy, cz), ground, *b);
                    ASSERT_EQ(ChunkHash(*a), ChunkHash(*b)) << "chunk (" << cx << ", " << cy << ", " << cz << "), record " << i << " of shape " << int(r.shape);
                    ++compared;
                }
            }
    }
    EXPECT_GT(compared, 500);
}

TEST(Fort, RoofShellsAreThickEnoughForTheirPitch) {
    // worldgen.md C5: a stepped shell's vertical thickness is at least its rise per voxel of run plus one voxel, so each
    // step overlaps the next and the shell holds together.
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    int roofs = 0;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Roof) continue;
        const glm::vec2 side(-r.b.y, r.b.x);
        const glm::vec2 q = r.roof == FortRoof::Gable ? r.a + r.b * (r.length * 0.5f) + side * (r.half * 0.5f) : r.a + side * (r.half * 0.5f);
        const float d = r.half * 0.5f;
        const float surface = r.lo + r.height * (r.half - d);
        float y = surface + 0.5f;
        while (y > surface - 1.0f && VoxelAt(*w.generator, vs, glm::vec3(q.x, y, q.y)) != r.id) y -= vs;
        int thick = 0;
        for (; y > surface - 2.0f && VoxelAt(*w.generator, vs, glm::vec3(q.x, y, q.y)) == r.id; y -= vs) ++thick;
        EXPECT_GE(thick, int(std::ceil(r.height)) + 1) << "the roof at (" << r.a.x << ", " << r.a.y << ")";
        ++roofs;
    }
    EXPECT_GE(roofs, 10);
}

TEST(Fort, MachicolationsHaveDropHolesBetweenTheirCorbels) {
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    const FortRecord* keep = nullptr;
    for (const FortRecord& r : w.plan.records)
        if (r.shape == FortShape::Block && r.block == FortBlock::Keep) keep = &r;
    ASSERT_NE(keep, nullptr);
    const glm::vec2 o = keep->b, side(-o.y, o.x);
    const auto at = [&](float u, float v, float y) {
        const glm::vec2 p = keep->a + o * u + side * v;
        return VoxelAt(*w.generator, vs, glm::vec3(p.x, y, p.y));
    };
    EXPECT_EQ(at(-0.125f, keep->half + 0.125f, keep->hi - 0.25f), m.ashlar) << "a corbel";
    for (float y = keep->hi - 1.5f; y < keep->hi; y += 0.25f) EXPECT_EQ(at(0.625f, keep->half + 0.125f, y), 0) << "the drop hole at " << y;
    EXPECT_EQ(at(0.625f, keep->half + 0.5f, keep->hi + 0.5f), m.ashlar) << "the parapet out on the corbels";
}

TEST(Fort, TheHallAndTheChapelStandInTheCore) {
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    CachedVoxels voxels{w, {}};
    EXPECT_EQ(voxels.Plan(64.0f, 3.875f, 40.0f), m.planks) << "the hall's floor";
    EXPECT_EQ(voxels.Plan(64.0f, 5.0f, 40.0f), 0) << "the hall is open";
    EXPECT_EQ(voxels.Plan(60.5f, 7.875f, 42.0f), m.planks) << "its loft";
    EXPECT_EQ(voxels.Plan(64.0f, 5.0f, 36.25f), 0) << "its door to the core";
    EXPECT_EQ(voxels.Plan(58.25f, 5.0f, 40.0f), m.ashlar) << "its wall";
    EXPECT_EQ(voxels.Plan(77.0f, 5.0f, 40.5f), 0) << "the chapel is open";
    const glm::vec3 d1 = w.plan.defenderSpawn;
    EXPECT_EQ(voxels.At(d1 + glm::vec3(0.0f, 1.0f, 0.0f)), 0) << "D1 stands in the hall";
    EXPECT_NE(voxels.At(d1 - glm::vec3(0.0f, 0.125f, 0.0f)), 0);
}

TEST(Fort, EveryLightHangsInTheOpenBesideItsFlame) {
    // worldgen.md C8: each light's flame is a torch voxel; the light itself is in the air, not inside a wall.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    ASSERT_GE(w.plan.lights.size(), 8u);
    for (const FortLight& l : w.plan.lights) {
        EXPECT_EQ(voxels.At(l.at), 0) << "the light at " << l.at.x << " " << l.at.y << " " << l.at.z;
        bool flame = false;
        for (float dy = -1.0f; dy <= 0.25f && !flame; dy += vs)
            for (float dz = -0.5f; dz <= 0.5f && !flame; dz += vs)
                for (float dx = -0.5f; dx <= 0.5f && !flame; dx += vs) flame = voxels.At(l.at + glm::vec3(dx, dy, dz)) == m.torch;
        EXPECT_TRUE(flame) << "a flame under the light at " << l.at.x << " " << l.at.y << " " << l.at.z;
    }
}

TEST(Fort, LeanTosStandAgainstTheCurtainOnTimberFrames) {
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    int checked = 0;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::LeanTo) continue;
        const float len = glm::length(r.b - r.a);
        const glm::vec2 d = (r.b - r.a) / len;
        const auto at = [&](float t, float across, float overFloor) {
            const glm::vec2 p = r.a + d * t + r.out * across;
            return VoxelAt(*w.generator, vs, glm::vec3(p.x, r.lo + overFloor, p.y));
        };
        EXPECT_EQ(at(0.1f, r.half - 0.1f, 1.0f), m.wood) << "a corner post";
        EXPECT_EQ(at(len * 0.5f, r.half * 0.5f, 1.0f), 0) << "inside";
        ++checked;
    }
    EXPECT_EQ(checked, 3);
}

TEST(Fort, DampStainsOnlyTheShadedBatters) {
    // Faces turned from the sun take damp low on their batter; faces toward it stay granite.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    CachedVoxels voxels{w, {}};
    const glm::vec2 shade(-0.78935f, -0.61394f);
    int shaded = 0, sunny = 0;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Wall || r.half < 1.2f || r.gapHi >= r.gapLo || r.patchHi > r.patchLo || r.part != FortPart::Curtain) continue;
        const float len = glm::length(r.b - r.a);
        const glm::vec2 d = (r.b - r.a) / len, n = Outward(w, r);
        const float facing = glm::dot(n, shade);
        if (std::abs(facing) < 0.5f) continue;
        for (float t = 4.5f; t < len - 4.5f; t += 0.5f) {   // clear of the towers' batters at the ends
            const glm::vec2 foot = r.a + d * t + n * (r.half + 0.5f);
            const float y = Designed(w, foot) + 0.25f;
            for (float s = r.half + 1.5f; s > r.half; s -= 0.0625f) {
                const glm::vec2 p = r.a + d * t + n * s;
                const uint8_t id = voxels.At(glm::vec3(p.x, y, p.y));
                if (id == 0) continue;
                if (id == m.graniteDamp) (facing > 0.0f ? shaded : sunny)++;
                break;
            }
        }
    }
    EXPECT_EQ(sunny, 0) << "no damp on the sunny batters";
    (void)shaded;
}

TEST(Fort, G2TrapsBetweenTwoPortcullisesUnderFiveMurderHoles) {
    // castle-siege.md "Gates and doors": 2 grooves 6 m apart across G2's passage and 5 holes through the vault's crown
    // between them into the murder room; G3's groove before its turn and 2 holes over the turn.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    CachedVoxels voxels{w, {}};
    ASSERT_EQ(w.plan.gates.size(), 3u);
    for (const float x : {15.0f, 21.0f}) {
        EXPECT_EQ(voxels.Plan(x, 3.0f, 3.1f), 0) << "the groove at x " << x;
        EXPECT_EQ(voxels.Plan(x, 4.75f, 5.0f), 0) << "the slot through the murder room's floor at x " << x;
        // The jamb beside each groove is ashlar 1.5 m on past it: its notch, blasted, leaves a 0.6 m body room to turn
        // back into the passage past the bars (R1).
        EXPECT_EQ(voxels.Plan(x + 1.375f, 1.0f, 2.25f), m.ashlar) << "the jamb past the groove at x " << x;
    }
    for (const float x : {16.0f, 17.0f, 18.0f, 19.0f, 20.0f}) EXPECT_EQ(voxels.Plan(x, 4.75f, 5.0f), 0) << "a murder hole at x " << x;
    EXPECT_EQ(voxels.Plan(17.5f, 4.75f, 5.0f), m.planks) << "the floor between the holes";
    EXPECT_EQ(voxels.Plan(85.0f, 5.0f, 23.4f), 0) << "G3's groove";
    for (const float z : {25.0f, 28.5f}) EXPECT_EQ(voxels.Plan(87.0f, 7.75f, z), 0) << "G3's murder hole at z " << z;
}

TEST(Fort, TheRockStairClimbsTheAnvilBesideTheTimberStair) {
    // castle-siege.md "Room list", "The castle on its hill" 4: cut in the Anvil from the core's terrace up to the keep's;
    // up to 8 m a straight cut 1 m wide in steps of 0.25 m with headroom over each, higher a spiral with its door west
    // to the core. The timber stair's landing stands at the keep's terrace.
    const FortWorld& w = FortSetup();
    CachedVoxels voxels{w, {}};
    const float core = w.plan.terraces[kTerraceCore], keep = w.plan.terraces[kTerraceKeep], rise = keep - core;
    if (rise <= 8.0f + 1.0e-3f) {
        const int count = int(std::lround(rise / 0.25f));
        for (int k = 0; k < count; ++k) {
            const float z = 32.75f + 12.25f * (float(k) + 0.5f) / float(count), top = core + 0.25f * float(k + 1);
            EXPECT_NE(voxels.Over(90.0f, top - 0.125f, z), 0) << "step " << k;
            if (z < 36.75f || z > 41.25f)
                for (float h = 0.125f; h < 2.0f; h += 0.25f) EXPECT_EQ(voxels.Over(90.0f, top + h, z), 0) << "headroom over step " << k;
        }
    } else {
        const FortRecord* spiral = nullptr;
        const glm::vec3 at = FortFramePoint(w.plan, glm::vec3(90.75f, 0.0f, 33.25f));
        for (const FortRecord& r : w.plan.records)
            if (r.shape == FortShape::Spiral && glm::length(r.a - glm::vec2(at.x, at.z)) < 1.0e-3f) spiral = &r;
        ASSERT_NE(spiral, nullptr) << "a spiral at the Anvil's west face";
        EXPECT_NEAR(spiral->lo, w.plan.base + core, 1.0e-3f);
        EXPECT_NEAR(spiral->hi, w.plan.base + keep, 1.0e-3f);
        for (float h = 0.125f; h < 2.0f; h += 0.25f) EXPECT_EQ(voxels.Over(88.5f, core + h, 33.25f), 0) << "the spiral's door at " << h << " m";
    }
    EXPECT_EQ(voxels.Over(90.0f, keep - 0.125f, 39.0f), w.land.materials.planks) << "the landing at the keep's terrace";
}

TEST(Fort, TheWeakSpotsAreWhereTheDesignPutsThem) {
    // castle-siege.md "Weak spots on walls": the filled-in gate is brick in a granite arch with a niche behind; the repair
    // patch is brick in the east curtain's face; the latrine chute drops from its plank seat; the well reaches water; the
    // shored bay stands on 2 props over a cellar in tuff.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    CachedVoxels voxels{w, {}};
    EXPECT_EQ(voxels.Plan(68.0f, 1.5f, -1.0f), m.brick) << "the old gate's infill";
    EXPECT_EQ(voxels.Plan(68.0f, 1.5f, 1.0f), 0) << "its old passage, a niche";
    EXPECT_EQ(voxels.Plan(66.25f, 1.5f, 0.0f), m.granite) << "its arch";
    int patch = 0;
    for (const FortRecord& r : w.plan.records) patch += r.shape == FortShape::Wall && r.patchHi > r.patchLo ? 1 : 0;
    EXPECT_EQ(patch, 1) << "the repair patch";
    EXPECT_EQ(voxels.Plan(60.0f, 3.875f, 46.0f), m.planks) << "the chute's seat";
    for (float y = -3.5f; y < 3.5f; y += 1.0f) EXPECT_EQ(voxels.Plan(60.0f, y, 46.0f), 0) << "the chute at " << y;
    EXPECT_EQ(voxels.Plan(50.0f, -23.0f, 40.0f), m.water) << "the well's water";
    EXPECT_EQ(voxels.Plan(50.0f, -10.0f, 40.0f), 0) << "its shaft";
    EXPECT_EQ(voxels.Plan(39.5f, -2.0f, 0.0f), m.wood) << "a prop";
    EXPECT_EQ(voxels.Plan(40.0f, -2.0f, 1.0f), 0) << "the cellar";
    EXPECT_EQ(voxels.Plan(38.9375f, 5.0f, 0.0f), 0) << "the bay's straight joint";
}

TEST(Fort, TheSecretTunnelLeadsFromTheCisternToItsTuffPlug) {
    // castle-siege.md "Room list": from the cistern under the sanctum, 1 m wide and 2 m high, down to a tuff plug at the
    // foot of the mound's face.
    const FortWorld& w = FortSetup();
    CachedVoxels voxels{w, {}};
    std::vector<const FortRecord*> legs;
    for (const FortRecord& r : w.plan.records)
        if (r.shape == FortShape::Tunnel && r.part == FortPart::WeakSpots && r.height == 2.25f) legs.push_back(&r);
    ASSERT_EQ(legs.size(), 4u) << "3 sloping legs and the level one to the plug";
    for (const FortRecord* r : legs) {
        const float len = glm::length(r->b - r->a);
        const glm::vec2 d = (r->b - r->a) / len;
        const float end = r == legs.back() ? len - 1.75f : len - 0.5f;   // the last leg ends in its plug
        for (float t = 0.5f; t < end; t += 0.5f) {
            const glm::vec2 p = r->a + d * t;
            const float floor = r->lo + (r->hi - r->lo) * t / len;
            for (const float h : {0.2f, 1.0f, 1.8f}) EXPECT_EQ(voxels.At(glm::vec3(p.x, floor + h, p.y)), 0) << "the tunnel at " << t << " m, " << h << " m up";
        }
    }
    const glm::vec3 mouth = w.plan.tunnelMouth;
    const glm::vec3 inside = mouth - glm::vec3(w.plan.south.x, 0.0f, w.plan.south.y) * 0.75f;
    EXPECT_EQ(voxels.At(inside + glm::vec3(0.0f, 1.0f, 0.0f)), w.land.materials.tuff) << "the plug";
}

TEST(Fort, NoPlantRockOrLogOfTheLandLiesInTheCastle) {
    // The land's plants, rocks and logs stand on the natural ground; the castle's terrain records cut and fill it. None
    // lies in a record's bounds (and 4 m round them), so none floats over a cut ward or lies across the road: with and
    // without them the castle's chunks hold the same voxels, from 2 m under the natural ground to 4 m over it.
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    LandGeneratorSettings bare = w.land;
    bare.trees = false;
    const std::shared_ptr<IWorldGenerator> without = CreateLandGenerator(w.map, bare);
    glm::ivec3 lo(INT32_MAX), hi(INT32_MIN);
    for (const FortRecord& r : w.plan.records) {
        lo = glm::min(lo, r.min);
        hi = glm::max(hi, r.max);
    }
    const int margin = int(std::ceil(4.0f / vs));
    auto a = std::make_unique<Chunk>(), b = std::make_unique<Chunk>();
    int compared = 0;
    for (int cz = (lo.z - margin) >> 5; cz <= (hi.z + margin - 1) >> 5; ++cz)
        for (int cx = (lo.x - margin) >> 5; cx <= (hi.x + margin - 1) >> 5; ++cx) {
            // Only columns a record's bounds (with the margin) cover entirely.
            bool covered = false;
            for (const FortRecord& r : w.plan.records)
                covered = covered || (cx * kChunkSize >= r.min.x - margin && (cx + 1) * kChunkSize <= r.max.x + margin &&
                                      cz * kChunkSize >= r.min.z - margin && (cz + 1) * kChunkSize <= r.max.z + margin);
            if (!covered) continue;
            float gLo = 1.0e30f, gHi = -1.0e30f;
            for (int z = 0; z <= kChunkSize; z += 8)
                for (int x = 0; x <= kChunkSize; x += 8) {
                    const float g = LandHeight(*w.map, w.land, float(cx * kChunkSize + x) * vs, float(cz * kChunkSize + z) * vs);
                    gLo = std::min(gLo, g);
                    gHi = std::max(gHi, g);
                }
            for (int cy = int(std::floor((gLo - 2.0f) / vs)) >> 5; cy <= int(std::floor((gHi + 4.0f) / vs)) >> 5; ++cy) {
                const glm::ivec3 c(cx, cy, cz);
                *a = Chunk{};
                *b = Chunk{};
                const ChunkContent ca = w.generator->Generate(c, *a), cb = without->Generate(c, *b);
                ++compared;
                // A uniform chunk leaves its ids unset. Only the ground the castle shaped (castle-siege.md "The castle on
                // its hill" 8: its banks reach far past its walls), from 2 m under it to 1 m over it: a crown from a tree on
                // the natural ground beside a bank may lean over the bank.
                for (int z = 0; z < kChunkSize; ++z)
                    for (int x = 0; x < kChunkSize; ++x) {
                        const float px = (float(cx * kChunkSize + x) + 0.5f) * vs, pz = (float(cz * kChunkSize + z) + 0.5f) * vs;
                        const float nat = LandHeight(*w.map, w.land, px, pz), des = Designed(w, glm::vec2(px, pz));
                        if (std::abs(des - nat) < vs) continue;
                        for (int y = 0; y < kChunkSize; ++y) {
                            const float py = (float(cy * kChunkSize + y) + 0.5f) * vs;
                            if (py < std::min(des, nat) - 2.0f || py > std::max(des, nat) + 1.0f) continue;
                            const uint32_t i = Chunk::VoxelIndex(x, y, z);
                            const uint8_t with = ca.kind == ChunkKind::Dense ? a->ids[i] : ca.uniformId;
                            const uint8_t plain = cb.kind == ChunkKind::Dense ? b->ids[i] : cb.uniformId;
                            ASSERT_EQ(with, plain) << "chunk (" << cx << ", " << cy << ", " << cz << "), voxel (" << x << ", " << y << ", " << z << "): id "
                                                   << int(with) << " with the land's nature, " << int(plain) << " without";
                        }
                    }
            }
        }
    EXPECT_GT(compared, 300);
}

TEST(Fort, TheRoadMeetsTheDrawbridgeWithoutALip) {
    // Along the gate's axis from the road's last metres onto the deck (the road turns away 2 m past its end): no rise a
    // player cannot step (0.35 m). A kerb across the road's end once stood 0.5 m proud there.
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    float prev = 0.0f;
    int samples = 0;
    for (float t = w.plan.bridgeSpan + 2.5f; t > w.plan.bridgeSpan - 3.0f; t -= vs) {
        const glm::vec2 p = w.plan.gatePoint + w.plan.axis * t;
        float top = -1.0e9f;
        for (float y = w.plan.gateGround + 3.0f; y > w.plan.gateGround - 6.0f; y -= vs)
            if (VoxelAt(*w.generator, vs, glm::vec3(p.x, y, p.y)) != 0) {
                top = y + 0.5f * vs;
                break;
            }
        ASSERT_GT(top, -1.0e8f) << "ground at " << t << " m out";
        if (samples++ > 0) EXPECT_LE(std::abs(top - prev), 0.35f) << "at " << t << " m out from the gate";
        prev = top;
    }
}

TEST(Fort, CarveWritesTheGlyphsOfItsText) {
    // castle-interiors.md "Data": a Carve record writes the 3 x 5 glyphs of its text into its face, 1 voxel deep, with 1
    // voxel between glyphs; on a wall its rows fall from `hi`, on a floor they run along `out`.
    MaterialLibrary library;
    const WorldMaterials m = RegisterDefaultWorldMaterials(library);
    const float vs = 0.125f;
    for (const bool floor : {false, true}) {
        FortPlan plan;
        plan.placed = true;
        plan.texts = {"HI 7"};
        FortRecord r;
        r.part = FortPart::Interiors;
        r.shape = FortShape::Carve;
        r.id = m.gold;
        // The wall's layer lies on the right of b, (b.y, -b.x) = -z: the face is at z = 1 voxel. The floor's is the row
        // under hi. The bounds are wider than either layer: the record decides its layer itself.
        r.a = floor ? glm::vec2(0.0f, 0.0f) : glm::vec2(0.0f, vs);
        r.b = glm::vec2(1.0f, 0.0f);
        r.hi = 1.0f;
        r.text = 0;
        if (floor) r.out = glm::vec2(0.0f, 1.0f);
        r.min = floor ? glm::ivec3(0, 4, 0) : glm::ivec3(0, 0, 0);
        r.max = floor ? glm::ivec3(16, 9, 8) : glm::ivec3(16, 8, 3);
        plan.records.push_back(r);
        std::vector<float> ground(size_t(kChunkSize) * kChunkSize, -1000.0f);
        auto chunk = std::make_unique<Chunk>();
        StampFort(plan, m, vs, glm::ivec3(0), ground.data(), *chunk);
        int written = 0;
        for (int z = 0; z < kChunkSize; ++z)
            for (int y = 0; y < kChunkSize; ++y)
                for (int x = 0; x < kChunkSize; ++x) {
                    const bool inside = x < 16 && (floor ? y == 7 && z < 8 : y < 8 && z == 0);
                    const int row = floor ? z : 7 - y;
                    const bool glyph = inside && FortGlyph(plan.texts[0][size_t(x / kFortGlyphAdvance)], x % kFortGlyphAdvance, row);
                    EXPECT_EQ(chunk->Get(x, y, z), glyph ? m.gold : 0) << (floor ? "floor " : "wall ") << x << " " << y << " " << z;
                    written += glyph ? 1 : 0;
                }
        // H 11 voxels, I 9, the space none, 7 seven.
        EXPECT_EQ(written, 11 + 9 + 0 + 7) << (floor ? "floor" : "wall");
    }
    EXPECT_TRUE(FortGlyph('H', 1, 2));
    EXPECT_FALSE(FortGlyph('H', 1, 0));
    EXPECT_FALSE(FortGlyph(' ', 1, 2));
    EXPECT_FALSE(FortGlyph('a', 1, 2)) << "capitals and digits only";
    EXPECT_FALSE(FortGlyph('H', 3, 2)) << "the gap between glyphs";
}

TEST(Fort, StampRevisionChangesThePlanHash) {
    // The hash sees the records, the carve texts and the stamper's tables through kFortStampRevision.
    const FortWorld& w = FortSetup();
    const uint64_t h = FortPlanHash(w.plan);
    EXPECT_EQ(FortPlanHashAt(w.plan, kFortStampRevision), h);
    EXPECT_NE(FortPlanHashAt(w.plan, kFortStampRevision + 1), h);
    FortPlan other = w.plan;
    other.texts.push_back("WICK");
    EXPECT_NE(FortPlanHash(other), h) << "a text is in the hash";
    FortPlan same = w.plan;
    same.rooms.clear();
    same.readables.clear();
    EXPECT_EQ(FortPlanHash(same), h) << "rooms and readables change no voxel";
}

TEST(Fort, EveryRoomBoxLiesInsideTheCastleBox) {
    // castle-interiors.md "Rules every room keeps" 7: each room, its floor and its camera lie inside the castle.
    const FortWorld& w = FortSetup();
    const glm::vec3 a = FortFramePoint(w.plan, glm::vec3(-2.5f, -24.0f, -2.5f)), b = FortFramePoint(w.plan, glm::vec3(117.5f, 40.0f, 53.0f));
    const glm::vec3 lo = glm::min(a, b), hi = glm::max(a, b);
    const auto in = [&](glm::vec3 p) { return glm::all(glm::greaterThanEqual(p, lo)) && glm::all(glm::lessThanEqual(p, hi)); };
    ASSERT_FALSE(w.plan.rooms.empty());
    std::set<std::string> names;
    for (const FortRoom& r : w.plan.rooms) {
        EXPECT_TRUE(names.insert(r.name).second) << "one room per name: " << r.name;
        EXPECT_TRUE(in(r.box.min) && in(r.box.max)) << r.name;
        EXPECT_TRUE(in(r.eye) && in(r.look)) << r.name;
        EXPECT_FLOAT_EQ(r.floor, r.box.min.y) << r.name;
        EXPECT_LT(r.box.min.x, r.box.max.x);
        EXPECT_LT(r.box.min.z, r.box.max.z);
        EXPECT_EQ(FindFortRoom(w.plan, r.name), &r);
    }
    EXPECT_NE(FindFortRoom(w.plan, "hall"), nullptr);
    EXPECT_EQ(FindFortRoom(w.plan, "dungeon"), nullptr);
    for (const FortReadable& rd : w.plan.readables) EXPECT_TRUE(in(rd.at)) << rd.id;
}

TEST(Fort, TheHallAisleAndD1StayClear) {
    // castle-interiors.md "Rules every room keeps" 1 and 2: from the north door to the aisle, the aisle z 39.5-40.75 to the
    // dais, and 1.5 m round D1 are air up to 2 m over the hall's floor, on a floor; the throne, the law and the fireplace
    // stand where the design puts them.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    const auto clear = [&](float x0, float z0, float x1, float z1, const char* what) {
        for (float z = z0 + 0.5f * vs; z < z1; z += vs)
            for (float x = x0 + 0.5f * vs; x < x1; x += vs) {
                for (float y = 4.0f + 0.5f * vs; y < 6.0f; y += vs) ASSERT_EQ(voxels.Plan(x, y, z), 0) << what << " at " << x << " " << y << " " << z;
                ASSERT_NE(voxels.Plan(x, 4.0f - 0.5f * vs, z), 0) << what << ": a floor at " << x << " " << z;
            }
    };
    clear(63.25f, 36.75f, 64.75f, 39.5f, "the way from the north door");
    clear(58.75f + 1.25f, 39.5f, 66.75f, 40.75f, "the aisle");
    for (float z = 38.5f; z < 41.5f; z += vs)
        for (float x = 62.5f; x < 65.5f; x += vs) {
            if ((x - 64.0f) * (x - 64.0f) + (z - 40.0f) * (z - 40.0f) > 1.5f * 1.5f) continue;
            for (float y = 4.0f + 0.5f * vs; y < 6.0f; y += vs) ASSERT_EQ(voxels.Plan(x, y, z), 0) << "D1's circle at " << x << " " << y << " " << z;
        }
    EXPECT_EQ(voxels.Plan(68.0f, 4.5f - 0.5f * vs, 40.0f - 0.5f * vs), m.ashlar) << "the dais";
    EXPECT_EQ(voxels.Plan(68.5f, 5.0f - 0.5f * vs, 40.0f), m.wood) << "the throne's seat";
    EXPECT_EQ(voxels.Plan(68.5f, 7.25f - 0.5f * vs, 40.0f), m.clothCrimson) << "the canopy";
    EXPECT_EQ(voxels.Plan(65.0f, 7.875f, 42.0f), 0) << "the hall is open to the roof over its middle";
    EXPECT_EQ(voxels.Plan(60.5f, 7.875f, 42.0f), m.planks) << "the loft";
    EXPECT_EQ(voxels.Plan(65.5f, 7.875f, 37.5f), m.planks) << "the gallery";
    EXPECT_EQ(voxels.Plan(65.0f, 4.5f, 43.0f), 0) << "the fireplace's opening";
    EXPECT_EQ(voxels.Plan(65.0f, 6.25f, 43.0f), m.ashlar) << "its hood";
    // The law: some voxels of the gable's inner face are carved dark, none deeper than 1 voxel.
    int carved = 0;
    for (float z = 37.5f; z < 42.5f; z += vs)
        for (float y = 8.0f; y < 11.5f; y += vs) {
            carved += voxels.Plan(69.25f + 0.5f * vs, y, z) == m.ashlarDark ? 1 : 0;
            EXPECT_NE(voxels.Plan(69.25f + 1.5f * vs, y, z), m.ashlarDark) << "1 voxel deep at " << y << " " << z;
        }
    EXPECT_GT(carved, 150) << "4 lines of letters";
}

TEST(Fort, NoMarketRecordInTheStreetOrTheLanes) {
    // castle-interiors.md "The market" and "Rules every room keeps" 4: no fit-out record meets the street z 11-17.5, the
    // old gate's lane x 65.5-70.5, z 0-11, or the ramp stair's foot x 77-80.5, z 17.5-22.5; the street stays air to 3 m
    // over a floor; 7 stalls stand on the ward's floor with their counters 1 m high; the cross stands at (65.25, 18.75).
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    const auto worldBox = [&](float x0, float z0, float x1, float z1, float y0, float y1) {
        const glm::vec3 a = FortFramePoint(w.plan, glm::vec3(x0, y0, z0)), b = FortFramePoint(w.plan, glm::vec3(x1, y1, z1));
        return FortBox{glm::min(a, b), glm::max(a, b)};
    };
    const FortBox lanes[] = {worldBox(56.0f, 11.0f, 80.0f, 17.5f, 0.0f, 3.0f), worldBox(65.5f, 0.0f, 70.5f, 11.0f, 0.0f, 3.0f),
                             worldBox(77.0f, 17.5f, 80.5f, 22.5f, 0.0f, 3.0f)};
    size_t fitOut = 0;
    for (const FortRecord& r : w.plan.records) {
        if (r.part != FortPart::Interiors || r.shape != FortShape::Box) continue;
        ++fitOut;
        const glm::vec3 lo(std::min(r.a.x, r.b.x), r.lo, std::min(r.a.y, r.b.y)), hi(std::max(r.a.x, r.b.x), r.hi, std::max(r.a.y, r.b.y));
        for (const FortBox& lane : lanes) {
            const bool meets = lo.x < lane.max.x - 1.0e-3f && hi.x > lane.min.x + 1.0e-3f && lo.y < lane.max.y - 1.0e-3f && hi.y > lane.min.y + 1.0e-3f &&
                               lo.z < lane.max.z - 1.0e-3f && hi.z > lane.min.z + 1.0e-3f;
            EXPECT_FALSE(meets) << "a fit-out box at (" << lo.x << ", " << lo.y << ", " << lo.z << ") meets a kept lane";
        }
    }
    EXPECT_GT(fitOut, 100u);
    CachedVoxels voxels{w, {}};
    for (float z = 11.0f + 0.5f * vs; z < 17.5f; z += 4.0f * vs)
        for (float x = 56.0f + 0.5f * vs; x < 80.0f; x += 4.0f * vs) {
            ASSERT_NE(voxels.Plan(x, -0.5f * vs, z), 0) << "the street's floor at " << x << " " << z;
            for (float y = 0.5f * vs; y < 3.0f; y += vs) ASSERT_EQ(voxels.Plan(x, y, z), 0) << "the street at " << x << " " << y << " " << z;
        }
    // Each stall's counter is 1 m high on its street side; the torn ironmonger's stall has no awning.
    for (const glm::vec2 c : {glm::vec2(57.75f, 9.75f), glm::vec2(61.25f, 9.75f), glm::vec2(73.75f, 9.75f), glm::vec2(59.25f, 18.75f),
                              glm::vec2(63.25f, 18.75f), glm::vec2(67.25f, 18.75f), glm::vec2(71.25f, 18.75f)}) {
        EXPECT_EQ(voxels.Plan(c.x, 1.0f - 0.5f * vs, c.y), m.wood) << "a counter's top at " << c.x << " " << c.y;
        EXPECT_EQ(voxels.Plan(c.x, 1.0f + 1.5f * vs + 1.0f, c.y), 0) << "air under the awning at " << c.x << " " << c.y;
    }
    EXPECT_EQ(voxels.Plan(58.75f, 2.5f - 0.5f * vs, 9.75f), m.clothOchre) << "the baker's awning";
    for (float y = 2.25f; y < 2.5f; y += vs) EXPECT_EQ(voxels.Plan(71.375f, y + 0.5f * vs, 19.25f), 0) << "the ironmonger's stall has no awning";
    EXPECT_EQ(voxels.Plan(65.25f, 0.125f, 18.75f), m.granite) << "the cross's step";
    EXPECT_EQ(voxels.Plan(65.25f, 2.25f, 18.75f), m.granite) << "its shaft";
}

TEST(CastleFolk, AtMostFourAndEachStandsOnItsFloor) {
    // castle-interiors.md "Castle people": at most 4; at both ends of each walk the voxel under the plan floor is solid and
    // the 1.75 m over it are air, so the ray from 1.5 m over the floor lands each person on that floor.
    const FortWorld& w = FortSetup();
    const float vs = w.land.voxelSize;
    const std::vector<Villager> folk = PlanCastleFolk(w.plan);
    ASSERT_FALSE(folk.empty());
    EXPECT_LE(folk.size(), kMaxCastleFolk);
    CachedVoxels voxels{w, {}};
    for (const Villager& v : folk)
        for (const glm::vec3 at : {v.home, v.away}) {
            EXPECT_NE(voxels.At(at - glm::vec3(0.0f, 0.5f * vs, 0.0f)), 0) << v.id << ": a floor under " << at.x << " " << at.y << " " << at.z;
            for (float y = 0.5f * vs; y < 1.75f; y += vs)
                EXPECT_EQ(voxels.At(at + glm::vec3(0.0f, y, 0.0f)), 0) << v.id << ": air at " << y << " m over its floor";
        }
}

TEST(CastleFolk, OnlyPeopleWhoseRoomExistsArePlaced) {
    // castle-interiors.md "Castle people": each person waits for the room named in the table; Wick has his jail, Lessa
    // the mage tower's library.
    const FortWorld& w = FortSetup();
    const auto ids = [](const std::vector<Villager>& folk) {
        std::vector<std::string> out;
        for (const Villager& v : folk) out.push_back(v.id);
        return out;
    };
    EXPECT_EQ(ids(PlanCastleFolk(w.plan)), (std::vector<std::string>{"castle_prisoner", "castle_chaplain", "castle_scholar", "castle_peddler"}));
    FortPlan fewer = w.plan;
    std::erase_if(fewer.rooms, [](const FortRoom& r) { return std::string_view(r.name) == "tower-library"; });
    EXPECT_EQ(ids(PlanCastleFolk(fewer)), (std::vector<std::string>{"castle_prisoner", "castle_chaplain", "castle_peddler"}));
    FortPlan none = w.plan;
    none.rooms.clear();
    EXPECT_TRUE(PlanCastleFolk(none).empty());
    EXPECT_TRUE(PlanCastleFolk(FortPlan{}).empty());
    // Each person stands in its room's plan point: Dobbin by the market cross, on the street's side of it; Lessa in the
    // library, east of the table.
    const std::vector<Villager> folk = PlanCastleFolk(w.plan);
    const glm::vec3 dobbin = FortFramePoint(w.plan, glm::vec3(65.25f, 0.0f, 16.75f));
    EXPECT_NEAR(glm::length(folk[3].home - dobbin), 0.0f, 1.0e-3f);
    const glm::vec3 lessa = FortFramePoint(w.plan, glm::vec3(42.0f, 8.4f, 38.5f));
    EXPECT_NEAR(glm::length(folk[2].home - lessa), 0.0f, 1.0e-3f);
}

TEST(Fort, TheKitchenMeetsTheHallOnlyAtItsDoor) {
    // castle-interiors.md "The kitchen": the hall's floor slab (3.0-4.0) is solid over the whole kitchen except the service
    // spiral's shaft; the spiral is closed from the kitchen by its partition except the door (1 m wide, 2 m high); the
    // kitchen is open over a solid floor; the hearth lies under the hall's fireplace.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    const glm::vec2 spiral(60.0f, 42.25f);
    const auto inShaft = [&](float x, float z) { return (x - spiral.x) * (x - spiral.x) + (z - spiral.y) * (z - spiral.y) < 1.5f * 1.5f; };
    int slab = 0;
    for (float z = 36.75f + 0.5f * vs; z < 43.25f; z += vs)
        for (float x = 58.75f + 0.5f * vs; x < 69.25f; x += vs) {
            if (inShaft(x, z)) continue;
            for (float y = 3.0f + 0.5f * vs; y < 4.0f; y += vs) ASSERT_NE(voxels.Plan(x, y, z), 0) << "the slab at " << x << " " << y << " " << z;
            ++slab;
        }
    EXPECT_GT(slab, 3000);
    EXPECT_EQ(voxels.Plan(63.0f, 1.5f, 40.75f), 0) << "the kitchen is open";
    EXPECT_NE(voxels.Plan(63.0f, 0.5f - 0.5f * vs, 40.75f), 0) << "on a floor";
    EXPECT_EQ(voxels.Plan(62.0f, 1.0f, 38.625f), 0) << "under the work table";
    // The partition: solid round the spiral's corner except the door.
    for (float z = 40.5f + 0.5f * vs; z < 43.25f; z += vs) {
        const bool door = z > 41.25f && z < 42.25f;
        for (float y = 0.5f + 0.5f * vs; y < 3.0f; y += vs) {
            const bool open = door && y < 2.5f;
            EXPECT_EQ(voxels.Plan(61.875f, y, z) == 0, open) << "the partition at " << y << " " << z;
        }
    }
    for (float x = 58.75f + 0.5f * vs; x < 61.75f; x += vs) EXPECT_NE(voxels.Plan(x, 1.5f, 40.625f), 0) << "its north wall at " << x;
    EXPECT_EQ(voxels.Plan(64.875f, 0.8125f, 43.6875f), 0) << "the hearth's recess";
    EXPECT_EQ(voxels.Plan(65.5f, 1.0f, 43.875f), m.soot) << "its back";
    EXPECT_EQ(voxels.Plan(60.0f, 4.5f, 42.25f), 0) << "the spiral opens into the hall";
}

TEST(Fort, TheWellGrateIsNoWay) {
    // castle-interiors.md "The kitchen": the well passage ends in a window into the well's shaft, closed by 2 iron bars
    // that leave 3 gaps of 0.25 m; no gap in the window is as wide as a player, the shaft stays open behind it.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    int bars = 0;
    for (float y = 1.25f + 0.5f * vs; y < 2.25f; y += vs) {
        int run = 0, widest = 0;
        for (float z = 39.5f + 0.5f * vs; z < 40.5f; z += vs) {
            const uint8_t id = voxels.Plan(50.8125f, y, z);
            bars += id == m.iron ? 1 : 0;
            run = id == 0 ? run + 1 : 0;
            widest = std::max(widest, run);
        }
        EXPECT_LE(float(widest) * vs, 0.25f) << "a gap in the grate at " << y;
        EXPECT_EQ(voxels.Plan(50.9375f, y, 40.0f), 0) << "the window at " << y;
    }
    EXPECT_EQ(bars, 2 * 8);
    EXPECT_NE(voxels.Plan(50.9375f, 0.875f, 40.0f), 0) << "the sill 0.75 m over the floor";
    EXPECT_EQ(voxels.Plan(50.0f, 1.5f, 40.0f), 0) << "the well's shaft behind it";
    EXPECT_EQ(voxels.Plan(55.0f, 1.5f, 40.0f), 0) << "the passage";
    EXPECT_NE(voxels.Plan(55.0f, 0.5f - 0.5f * vs, 40.0f), 0) << "its floor";
}

TEST(Fort, TheJailStaysInsideTheBasalt) {
    // castle-interiors.md "The jail": the cell block is cut into the Anvil's basalt. A shell from 1 voxel (the carved
    // marks) to 1 m round its box is solid, except the passage to the undercroft, the undercroft's spiral and Wick's dig
    // niche; the rooms are open; the bars stand 0.25 m apart with cell 2's gate open; the cell walls between the cells
    // stay.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    const glm::vec3 lo(97.5f, 7.0f, 35.5f), hi(106.5f, 9.5f, 41.75f);
    int shell = 0;
    for (float y = lo.y - 1.0f + 0.5f * vs; y < hi.y + 1.0f; y += vs)
        for (float z = lo.z - 1.0f + 0.5f * vs; z < hi.z + 1.0f; z += vs)
            for (float x = lo.x - 1.0f + 0.5f * vs; x < hi.x + 1.0f; x += vs) {
                if (x > lo.x - vs && x < hi.x + vs && y > lo.y - vs && y < hi.y + vs && z > lo.z - vs && z < hi.z + vs) continue;
                if (x > 100.0f - vs && x < 101.0f + vs && z > hi.z && y < 9.25f + vs) continue;   // the passage
                if (x > 98.5f - vs && x < 99.5f + vs && z < lo.z && y < 8.5f + vs && y > lo.y) continue;   // the niche
                if ((x - 98.5f) * (x - 98.5f) + (z - 43.5f) * (z - 43.5f) < 1.5f * 1.5f) continue;   // the undercroft's spiral
                ASSERT_NE(voxels.Plan(x, y, z), 0) << "the shell at " << x << " " << y << " " << z;
                ++shell;
            }
    EXPECT_GT(shell, 100000);
    EXPECT_EQ(voxels.Plan(99.0f, 8.0f, 40.5f), 0) << "the guard room";
    EXPECT_EQ(voxels.Plan(106.0f, 8.0f, 40.0f), 0) << "the corridor's end";
    EXPECT_EQ(voxels.Plan(100.5f, 8.0f, 42.375f), 0) << "the passage";
    EXPECT_EQ(voxels.Plan(99.0f, 8.0f, 37.5f), 0) << "Wick's cell";
    EXPECT_NE(voxels.Plan(101.125f, 8.0f, 37.0f), 0) << "the wall between cells 1 and 2";
    int bars = 0, widest = 0, run = 0;
    for (float x = 97.5f + 0.5f * vs; x < 101.5f; x += vs) {
        const uint8_t id = voxels.Plan(x, 8.0f, 39.0625f);
        bars += id == m.iron ? 1 : 0;
        run = id == 0 ? run + 1 : 0;
        widest = std::max(widest, run);
    }
    EXPECT_EQ(bars, 16) << "1 voxel bars 0.25 m apart in front of Wick's cell";
    EXPECT_EQ(widest, 1);
    for (float x = 101.75f + 0.5f * vs; x < 102.5f; x += vs) EXPECT_EQ(voxels.Plan(x, 8.0f, 39.0625f), 0) << "cell 2's gate at " << x;
}

TEST(Fort, TheArmoryKeepsTheLeanTosShell) {
    // castle-interiors.md "The armory": the east lean-to keeps its walls, roof and posts and becomes 1 storey with a hearth
    // and its flue in the west end; a plank floor, the anvil, the quench tub and the shields stand in it; its door is clear.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    CachedVoxels voxels{w, {}};
    int armories = 0;
    for (const FortRecord& r : w.plan.records) armories += r.shape == FortShape::LeanTo && r.building == FortBuilding::Armory ? 1 : 0;
    EXPECT_EQ(armories, 1);
    EXPECT_EQ(voxels.Plan(84.375f, 0.375f, 2.625f), m.brick) << "the hearth";
    EXPECT_EQ(voxels.Plan(83.5f, 2.0f, 1.75f), m.brick) << "the hood";
    EXPECT_EQ(voxels.Plan(83.75f, 2.0f, 2.0f), 0) << "the flue";
    EXPECT_EQ(voxels.Plan(89.0f, -0.125f, 3.5f), m.planks) << "a plank floor";
    EXPECT_EQ(voxels.Plan(89.0f, 3.125f, 3.5f), 0) << "no upper floor";
    EXPECT_EQ(voxels.Plan(89.0f, 1.0f, 3.5f), 0) << "inside";
    EXPECT_EQ(voxels.Plan(85.5f, 0.625f, 2.5f), m.iron) << "the anvil";
    EXPECT_EQ(voxels.Plan(85.125f, 0.375f, 3.625f), m.water) << "the quench tub";
    EXPECT_EQ(voxels.Plan(94.9375f, 1.5f, 2.25f), m.oakIron) << "a shield";
    EXPECT_EQ(voxels.Plan(95.125f, 1.5f, 2.25f), m.wattleDaub) << "the east wall behind it";
    EXPECT_EQ(voxels.Plan(89.75f, 1.0f, 5.625f), 0) << "the door";
}

TEST(Fort, D2KeepsItsClearCircle) {
    // castle-interiors.md "Rules every room keeps" 1 and "The living rooms": 1.5 m round D2 (100, 17.25, 42) is air up to
    // 2 m over the guard hall's floor, on a floor; floor 23's partition has its door 1 m wide and 2.25 m high; the
    // furniture of the keep's floors and of the chapel stands where the design puts it; the queen's slab is carved flush.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    int inside = 0;
    for (float z = 40.5f + 0.5f * vs; z < 43.5f; z += vs)
        for (float x = 98.5f + 0.5f * vs; x < 101.5f; x += vs) {
            if ((x - 100.0f) * (x - 100.0f) + (z - 42.0f) * (z - 42.0f) > 1.5f * 1.5f) continue;
            ++inside;
            for (float y = 17.25f + 0.5f * vs; y < 19.25f; y += vs) ASSERT_EQ(voxels.Plan(x, y, z), 0) << "D2's circle at " << x << " " << y << " " << z;
            ASSERT_NE(voxels.Plan(x, 17.25f - 0.5f * vs, z), 0) << "a floor at " << x << " " << z;
        }
    EXPECT_GT(inside, 400);
    EXPECT_EQ(voxels.Plan(103.0f, 18.0625f, 38.0f), m.planks) << "the guard hall's table";
    EXPECT_EQ(voxels.Plan(97.1875f, 18.5f, 36.5625f), m.wood) << "a spear on the guard hall's rack";
    EXPECT_EQ(voxels.Plan(102.125f, 26.0f, 36.0f), m.planks) << "floor 23's partition";
    for (float z = 38.5f + 0.5f * vs; z < 39.5f; z += vs)
        for (float y = 23.25f + 0.5f * vs; y < 25.5f; y += vs) EXPECT_EQ(voxels.Plan(102.125f, y, z), 0) << "the partition's door at " << y << " " << z;
    EXPECT_EQ(voxels.Plan(96.5625f, 24.5f, 34.0625f), m.wood) << "the king's bed's post";
    EXPECT_EQ(voxels.Plan(97.5f, 25.3125f, 35.0f), m.clothCrimson) << "the king's canopy";
    EXPECT_EQ(voxels.Plan(106.5f, 25.3125f, 35.0f), m.clothIndigo) << "the queen's canopy";
    EXPECT_EQ(voxels.Plan(100.5f, 24.3125f, 44.5f), m.clothCrimson) << "the crown stand's empty cushion";
    EXPECT_EQ(voxels.Plan(103.25f, 30.0625f, 40.0f), m.planks) << "the solar's table";
    EXPECT_EQ(voxels.Plan(102.0f, 31.0f, 34.0625f), m.clothIndigo) << "the tapestry";
    EXPECT_EQ(voxels.Plan(78.875f, 4.5f, 40.5f), m.ashlar) << "the altar";
    EXPECT_EQ(voxels.Plan(79.5625f, 6.5f, 40.5f), m.glass) << "the glazed window";
    int carved = 0;
    for (float z = 40.125f + 0.5f * vs; z < 41.0f; z += vs)
        for (float x = 75.875f + 0.5f * vs; x < 78.0f; x += vs) {
            const uint8_t top = voxels.Plan(x, 4.0f - 0.5f * vs, z);
            carved += top == m.ashlarDark ? 1 : 0;
            EXPECT_TRUE(top == m.ashlar || top == m.ashlarDark) << "the slab at " << x << " " << z;
            EXPECT_EQ(voxels.Plan(x, 4.0f - 1.5f * vs, z), m.ashlar) << "carved 1 voxel deep at " << x << " " << z;
            EXPECT_EQ(voxels.Plan(x, 4.0f + 0.5f * vs, z), 0) << "flush with the floor at " << x << " " << z;
        }
    EXPECT_GT(carved, 30) << "ELSA";
}

TEST(Fort, TheMageTowerKeepsTheShoredBayLaneClear) {
    // castle-interiors.md "The mage tower" and "Rules every room keeps" 4 and 5: the shored bay's lane x 38-42 from the core's
    // north wall to the tower, the lane x 33.5-36.5 by the stone stair and 3.75 m round the well stay air to 2.5 m over the
    // core's floor; both doors are 1 x 2.25 m; each floor is solid under its reach target with head room over it; the
    // bridge carries the walk to the north door; the ring is plain iron and crystal.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    int towers = 0;
    for (const FortRecord& r : w.plan.records) towers += r.shape == FortShape::Block && r.block == FortBlock::MageTower ? 1 : 0;
    EXPECT_EQ(towers, 1);
    const auto clear = [&](float x0, float z0, float x1, float z1, float floor, float height, const char* what) {
        for (float z = z0 + 0.5f * vs; z < z1; z += vs)
            for (float x = x0 + 0.5f * vs; x < x1; x += vs)
                for (float y = floor + 0.5f * vs; y < floor + height; y += vs)
                    ASSERT_EQ(voxels.Plan(x, y, z), 0) << what << " at " << x << " " << y << " " << z;
    };
    clear(38.0f, 30.0f, 42.0f, 32.5f, 4.0f, 2.5f, "the shored bay's lane");
    clear(33.5f, 32.5f, 36.5f, 41.5f, 4.0f, 2.5f, "the lane by the stone stair");
    for (float z = 36.25f + 0.5f * vs; z < 43.75f; z += vs)
        for (float x = 46.25f + 0.5f * vs; x < 53.75f; x += vs) {
            const float dx = x - 50.0f, dz = z - 40.0f;
            if (dx * dx + dz * dz > 3.75f * 3.75f || (std::abs(dx) < 1.25f && std::abs(dz) < 1.25f)) continue;
            for (float y = 4.0f + 0.5f * vs; y < 6.5f; y += vs) ASSERT_EQ(voxels.Plan(x, y, z), 0) << "round the well at " << x << " " << y << " " << z;
        }
    clear(40.5f, 40.25f, 41.5f, 41.5f, 4.0f, 2.25f, "the ground door");
    clear(40.5f, 32.5f, 41.5f, 33.75f, 12.8f, 2.25f, "the north door");
    EXPECT_NE(voxels.Plan(41.0f, 4.0f - 0.5f * vs, 41.0f), 0) << "the ground door's sill";
    EXPECT_NE(voxels.Plan(41.0f, 12.8f - 0.5f * vs, 33.0f), 0) << "the north door's sill";
    EXPECT_NE(voxels.Plan(42.0f, 5.0f, 41.0f), 0) << "the shell beside the ground door";
    EXPECT_NE(voxels.Plan(42.0f, 13.5f, 33.0f), 0) << "the shell beside the north door";
    // The bridge: planks level with the walk from the wall's inner edge to the door, head room over them.
    for (float z = 30.0f + 0.5f * vs; z < 32.5f; z += vs) {
        EXPECT_EQ(voxels.Plan(41.0f, 12.8f - 0.5f * vs, z), m.planks) << "the bridge at " << z;
        for (float y = 12.8f + 0.5f * vs; y < 14.75f; y += vs) EXPECT_EQ(voxels.Plan(41.0f, y, z), 0) << "over the bridge at " << y << " " << z;
    }
    EXPECT_NE(voxels.Plan(41.0f, 12.8f - 0.5f * vs, 29.75f), 0) << "the walk";
    // The floors: alchemy, library, study, deck.
    for (const float floor : {4.0f, 8.4f, 12.8f, 17.2f}) {
        EXPECT_NE(voxels.Plan(43.0f, floor - 0.5f * vs, 37.0f), 0) << "the floor at " << floor;
        for (float y = floor + 0.5f * vs; y < floor + 2.0f; y += vs) EXPECT_EQ(voxels.Plan(43.0f, y, 37.0f), 0) << "head room at " << y;
    }
    EXPECT_EQ(voxels.Plan(42.5f, 21.0f, 37.0f), m.slate) << "the cupola's cone";
    EXPECT_EQ(voxels.Plan(41.0f, 18.5f, 33.0f), 0) << "the cupola is open over the parapet";
    // The ring: its west half iron, its east half crystal, nothing conjured.
    // The ring is 1 voxel thick and the frame is not on the voxel grid, so look 1 voxel round each point.
    const auto near = [&](float x, float y, uint8_t id) {
        for (float dx = -vs; dx <= vs; dx += vs)
            for (float dy = -vs; dy <= vs; dy += vs)
                for (float dz = -vs; dz <= vs; dz += vs)
                    if (voxels.Plan(x + dx, y + dy, 35.5f + dz) == id) return true;
        return false;
    };
    EXPECT_TRUE(near(41.5f, 14.0f, m.iron)) << "the ring's west half";
    EXPECT_TRUE(near(43.5f, 14.0f, m.crystal)) << "the ring's east half";
    int iron = 0, crystal = 0;
    for (float z = 35.25f + 0.5f * vs; z < 35.75f; z += vs)
        for (float y = 12.8f + 0.5f * vs; y < 15.25f; y += vs)
            for (float x = 41.25f + 0.5f * vs; x < 43.75f; x += vs) {
                const uint8_t id = voxels.Plan(x, y, z);
                EXPECT_TRUE(id == 0 || id == m.iron || id == m.crystal || id == m.wood) << "the ring at " << x << " " << y << " " << z << ": " << int(id);
                iron += id == m.iron ? 1 : 0;
                crystal += id == m.crystal ? 1 : 0;
            }
    EXPECT_GT(iron, 20);
    EXPECT_GT(crystal, 10);
    EXPECT_LT(crystal, iron) << "the crystal half has gaps";
}
