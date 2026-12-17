// Hollowkeep v2's plan and stamper (docs/design/castle-siege.md, fortress.md): the plan is pinned by a golden hash; the
// terrain records make the terraces and the road; walls stand on battered granite foundations with ashlar faces
// and a rubble core; blocks are hollow with floors; the column classes still bound the stamped castle.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <string_view>
#include <tuple>
#include <set>
#include <string>
#include <vector>

import vortex.voxel;

using namespace vortex::voxel;

namespace {
    /// A plain (the starter region) with a mountain spur on it, the ridge it comes from to the west, the sea to the south.
    LandSource FortSpur() {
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
                // The spur falls away to the east and to both sides and climbs on west into the ridge.
                const float dx = float(x - 110), dz = float(z - 60);
                const float d = dx < 0.0f ? std::abs(dz) : std::sqrt(dx * dx + dz * dz);
                if (d < 18.0f) {
                    s.heights[i] += (40.0f + (dx < 0.0f ? -dx * 2.0f : 0.0f)) * (1.0f - d / 18.0f) - (dz > 0.0f ? dz * 0.2f : 0.0f);
                    s.biomes[i] = uint8_t(LandBiome::Mountain);
                    s.regions[i] = 6;
                }
            }
        s.points.push_back({LandPointKind::Castle, 550.0f, 300.0f, true});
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
            out.map = std::make_shared<const LandMap>(BakeLand(FortSpur()));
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
        /// A room's design point (castle-interiors.md), set down by its pad.
        uint8_t Plan(float x, float h, float z) { return At(FortFramePoint(w.plan, glm::vec3(x, h, z))); }
        /// World metres: `along` down the hill, `h` up and `z` along the hill from `from`.
        uint8_t From(glm::vec3 from, float along, float h, float z) {
            const glm::vec2 q = w.plan.east * along + w.plan.south * z;
            return At(from + glm::vec3(q.x, h, q.y));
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
    // The plan's records and the stamper's voxels at G1, G2, the old gate, the hall, the keep and the camp: a change to
    // either changes it.
    uint64_t hash = FortPlanHash(w.plan);
    const glm::vec3 g1(w.plan.gatePoint.x, w.plan.gateGround + 1.0f, w.plan.gatePoint.y);
    for (const glm::vec3 at : {g1, w.plan.gates.at(0).a, w.plan.routes.at(1).from, FortFramePoint(w.plan, glm::vec3(60.0f, 5.0f, 40.0f)),
                               FortFramePoint(w.plan, glm::vec3(102.0f, 14.0f, 40.0f)), w.plan.camp})
        hash = hash * 0x100000001b3ull ^ StampedChunk(w, at);
    std::printf("Fort golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, kFortGoldenHash);
}

TEST(Fort, TheFrameLooksDownTheHillAndTheTerracesClimbToTheKeep) {
    const FortWorld& w = FortSetup();
    const FortPlan& p = w.plan;
    EXPECT_NEAR(glm::length(p.east), 1.0f, 1.0e-6f);
    EXPECT_TRUE(std::abs(p.east.x) == 1.0f || std::abs(p.east.y) == 1.0f) << "the frame lies on the voxel grid";
    EXPECT_NEAR(glm::dot(p.east, p.south), 0.0f, 1.0e-6f);
    EXPECT_NEAR(p.east.x * p.south.y - p.east.y * p.south.x, 1.0f, 1.0e-6f) << "a turn, never a mirror";
    const glm::vec3 keep = FortFramePoint(p, glm::vec3(102.0f, 12.0f, 40.0f));
    EXPECT_NEAR(keep.x, p.keep.x, 1.0e-3f);
    EXPECT_NEAR(keep.z, p.keep.y, 1.0e-3f);
    EXPECT_NEAR(keep.y, p.keepGround, 1.0e-3f) << "the sanctum's floor on the highest terrace";
    ASSERT_EQ(p.levels.size(), 7u);
    EXPECT_FLOAT_EQ(p.levels.front(), 0.0f);
    for (size_t i = 1; i < p.levels.size(); ++i) EXPECT_GE(p.levels[i] - p.levels[i - 1], 3.0f) << "terrace " << i;
    EXPECT_FLOAT_EQ(p.keepGround, p.base + p.levels.back());
    EXPECT_GT(glm::dot(p.gatePoint - p.keep, p.east), 40.0f) << "the gate lies down the hill from the keep";
}

TEST(Fort, EachPadSetsItsRoomDownAsOneRigidPiece) {
    // castle-siege.md "The castle on its hill" 10: a pad turns and lifts a room's design metres and never bends them; a
    // point that no pad holds is a point of the plan.
    const FortPlan& p = FortSetup().plan;
    ASSERT_GE(p.pads.size(), 6u);
    for (const FortPad& pad : p.pads) {
        const glm::vec2 mid = 0.5f * (pad.lo + pad.hi), x = FortPadPoint(pad, mid + glm::vec2(1.0f, 0.0f)) - FortPadPoint(pad, mid),
                        z = FortPadPoint(pad, mid + glm::vec2(0.0f, 1.0f)) - FortPadPoint(pad, mid);
        EXPECT_NEAR(x.x * z.y - x.y * z.x, 1.0f, 1.0e-4f) << "a quarter turn";
        EXPECT_NEAR(glm::length(FortPadPoint(pad, pad.from) - pad.to), 0.0f, 1.0e-4f);
        EXPECT_GE(pad.lift, -12.0f);
        const glm::vec3 at = FortFramePoint(p, glm::vec3(mid.x, 1.0f, mid.y)), want = FortPlanPoint(p, glm::vec3(FortPadPoint(pad, mid).x, pad.lift + 1.0f, FortPadPoint(pad, mid).y));
        EXPECT_NEAR(glm::length(at - want), 0.0f, 1.0e-3f);
    }
    const glm::vec3 free(200.0f, 3.0f, 200.0f);
    EXPECT_NEAR(glm::length(FortFramePoint(p, free) - FortPlanPoint(p, free)), 0.0f, 1.0e-3f);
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
        // The curtain on a step holds the hill outside it, up to half of its height: the wall is the retaining wall.
        constexpr float kHeldCut = 6.5f;
        const auto underWall = [&](glm::vec2 p) {
            for (const FortRecord& r : w.plan.records) {
                if (r.shape != FortShape::Wall || (r.part != FortPart::Curtain && r.part != FortPart::KeepWall)) continue;
                const glm::vec2 e = r.b - r.a;
                const float t = std::clamp(glm::dot(p - r.a, e) / glm::dot(e, e), 0.0f, 1.0f);
                if (glm::length(p - r.a - e * t) <= r.half) return true;
            }
            return false;
        };
        SheerCuts out;
        const auto pair = [&](size_t a, size_t b, glm::vec2 p) {
            if (designed[a] < designed[b]) std::swap(a, b);   // a the higher
            const bool shaped = level[b] || std::abs(designed[b] - natural[b]) > 0.25f;
            const float drop = designed[a] - designed[b];
            if (ward[a] || flank[a] || !shaped || drop <= 2.0f * step + vs) return;
            if (designed[a] > natural[a] + 0.25f) return;   // the edge of a fill (the road's last bend), no cut in the hill
            if (natural[a] - natural[b] >= drop) return;   // the land's own cliff, no steeper than it was
            // A step from a record's level part down to ground another record shaped is a face the plan lays out.
            if (level[a]) {
                const glm::vec2 pb = lo + glm::vec2(float(b % size_t(nx)), float(b / size_t(nx))) * step;
                const FortRecord* who = shapedBy(pb, natural[b]);
                if (who && who != rec[a]) return;
            }
            if (drop <= kHeldCut && underWall(p)) return;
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

TEST(Fort, EachTerraceIsLevelAndStandsAtItsHeight) {
    // castle-siege.md "Heights and sections": 7 terraces, each level from edge to edge at its own height over the lowest; the
    // points the siege checks name in each ward are floors with air over them.
    const FortWorld& w = FortSetup();
    CachedVoxels voxels{w, {}};
    std::vector<float> heights;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Crag || (r.trim & FortTrim_Ward) == 0) continue;
        heights.push_back(r.hi - w.plan.base);
        glm::vec2 lo(1.0e30f), hi(-1.0e30f);
        for (const glm::vec3& q : r.points) {
            lo = glm::min(lo, glm::vec2(q.x, q.y));
            hi = glm::max(hi, glm::vec2(q.x, q.y));
        }
        int inside = 0;
        for (float z = lo.y; z <= hi.y; z += 1.0f)
            for (float x = lo.x; x <= hi.x; x += 1.0f) {
                if (LevelDistance(r, glm::vec2(x, z)) > -0.5f) continue;
                ++inside;
                ASSERT_NEAR(Designed(w, glm::vec2(x, z)), r.hi, 1.0e-3f) << "the terrace " << heights.size() << " at (" << x << ", " << z << ")";
            }
        EXPECT_GT(inside, 200) << "terrace " << heights.size();
    }
    std::sort(heights.begin(), heights.end());
    ASSERT_EQ(heights.size(), w.plan.levels.size());
    for (size_t i = 0; i < heights.size(); ++i) EXPECT_NEAR(heights[i], w.plan.levels[i], 1.0e-3f);
    ASSERT_EQ(w.plan.wards.size(), 5u);
    for (const glm::vec3& p : w.plan.wards) {
        EXPECT_NE(voxels.At(p - glm::vec3(0.0f, 0.125f, 0.0f)), 0) << "a floor at " << p.x << " " << p.y << " " << p.z;
        for (float h = 0.125f; h < 2.0f; h += 0.25f) EXPECT_EQ(voxels.At(p + glm::vec3(0.0f, h, 0.0f)), 0) << "air at " << p.x << " " << p.y + h << " " << p.z;
    }
}

TEST(Fort, NoTerraceWallIsALowStep) {
    // Each retaining wall stands 3 m and more over the terrace at its foot, so the stairs and the gates are the only ways up,
    // and each low one has its stair: a gap in its parapet with head room over the upper terrace.
    const FortWorld& w = FortSetup();
    CachedVoxels voxels{w, {}};
    int walls = 0, stairs = 0;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Wall || (r.part != FortPart::Terraces && r.part != FortPart::InnerWall)) continue;
        ++walls;
        const float len = glm::length(r.b - r.a);
        const glm::vec2 d = (r.b - r.a) / len, n = Outward(w, r);
        for (float t = 2.0f; t < len - 2.0f; t += 1.0f) EXPECT_GE(r.hi - Designed(w, r.a + d * t + n * (r.half + 1.5f)), 3.0f) << "wall " << walls << " at " << t << " m";
        if (r.gapHi <= r.gapLo) continue;
        ++stairs;
        const glm::vec2 gap = r.a + d * (0.5f * (r.gapLo + r.gapHi));
        EXPECT_NE(voxels.At(glm::vec3(gap.x, r.hi - 0.125f, gap.y)), 0) << "the sill of wall " << walls << " at " << gap.x << " " << r.hi << " " << gap.y;
        for (float h = 0.125f; h < 2.0f; h += 0.25f) EXPECT_EQ(voxels.At(glm::vec3(gap.x, r.hi + h, gap.y)), 0) << "the stair's way over wall " << walls << " at " << h << " m";
    }
    EXPECT_GE(walls, 12);
    EXPECT_EQ(stairs, 4) << "the other 2 edges carry the ward walls and their gates";
}

TEST(Fort, TheHillMeetsTheTerracesInBanksNotSheerCuts) {
    // castle-siege.md "The castle on its hill" 8 (the owner's playtest of 2026-12-10: the castle does not adapt to its
    // hill): where a terrace, a berm, a ditch, the camp or a road cuts into the natural hill, the hill falls to it in a
    // bank (1 in 1 in earth, 2 in 1 in rock), never in a sheer cut. A terrace's face over a lower ward or over the land
    // (its retaining wall) is the plan's own level part and stays sheer, and so does a step the curtain stands on.
    const FortWorld& w = FortSetup();
    const SheerCuts cuts = FindSheerCuts(w);
    EXPECT_EQ(cuts.count, 0) << "worst drop " << cuts.worst << " m at (" << cuts.at.x << ", " << cuts.at.y << "): ground "
                             << cuts.highGround << " m (on record " << cuts.high << ") over " << cuts.lowGround << " m (natural "
                             << cuts.lowNatural << " m, on record " << cuts.low << ")";
}

TEST(Fort, TheCurtainClimbsTheHillInStepsNoOneJumps) {
    // castle-siege.md "The castle on its hill": each run of the curtain follows its own slope; the walk stands 5 m and more
    // over the ground outside it, and the runs join at the towers.
    const FortWorld& w = FortSetup();
    std::vector<const FortRecord*> runs;
    for (const FortRecord& r : w.plan.records)
        if (r.shape == FortShape::Wall && (r.part == FortPart::Curtain || r.part == FortPart::KeepWall)) runs.push_back(&r);
    ASSERT_EQ(runs.size(), 14u);
    float lowest = 1.0e30f, highest = -1.0e30f;
    for (size_t i = 0; i < runs.size(); ++i) {
        const FortRecord &r = *runs[i], &next = *runs[(i + 1) % runs.size()];
        EXPECT_LT(glm::length(r.b - next.a), 1.0e-2f) << "run " << i << " ends where the next one starts";
        const float len = glm::length(r.b - r.a);
        const glm::vec2 d = (r.b - r.a) / len, n = Outward(w, r);
        for (float t = 0.0f; t <= len; t += 0.5f) EXPECT_GE(FortWalk(r, t), Designed(w, r.a + d * t + n * (r.half + 1.0f)) + 5.0f) << "run " << i << " at " << t << " m";
        lowest = std::min({lowest, r.lo, r.hi});
        highest = std::max({highest, r.lo, r.hi});
    }
    EXPECT_GT(highest - lowest, 12.0f) << "the walls climb with the hill";
}

TEST(Fort, TheTerracesCutIntoTheSpurAndTheirBanksReachTheHill) {
    // The spur is a real hill for the castle: some terrace stands under its land (a cut), so the bank test above has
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
            // Out from the edge's middle: the land over the terrace there, and the bank's top at the record's bounds.
            const glm::vec2 mid = 0.5f * (glm::vec2(a.x, a.y) + glm::vec2(b.x, b.y)), along = glm::normalize(glm::vec2(b.x - a.x, b.y - a.y));
            for (const glm::vec2 out : {glm::vec2(along.y, -along.x), glm::vec2(-along.y, along.x)}) {
                if (LevelDistance(r, mid + out * 1.0f) <= 0.0f) continue;   // the inward normal
                deepest = std::max(deepest, LandHeight(*w.map, w.land, mid.x + out.x, mid.y + out.y) - r.hi);
                if (a.z <= 0.0f) continue;   // a sheer edge: a wall holds it
                ++banked;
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
    (void)banked;   // an edge under the curtain is sheer: the wall holds it
    EXPECT_GT(deepest, 2.0f) << "some terrace is cut into the spur";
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
            // Inside a tower a wall ends at the tower's shell, and the tower's lowest room is hollow.
            if (r.shape == FortShape::Wall && std::any_of(w.plan.records.begin(), w.plan.records.end(), [&](const FortRecord& b) {
                    return b.shape == FortShape::Block && glm::length(b.a - p) < b.half * 1.4143f;
                }))
                continue;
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

TEST(Fort, TheRoadsLastBendClimbsToTheOuterGate) {
    // The plan's one road record takes the land's road to the outer gate: level before the gate, at most 1 in 8, on its
    // designed bed.
    const FortWorld& w = FortSetup();
    std::vector<const FortRecord*> roads;
    for (const FortRecord& r : w.plan.records)
        if (r.shape == FortShape::Road) roads.push_back(&r);
    ASSERT_EQ(roads.size(), 1u);
    const FortRecord& road = *roads[0];
    ASSERT_GE(road.corners, 3);
    EXPECT_NEAR(road.points[0].z, w.plan.gateGround, 1.0e-3f) << "level with the gate";
    EXPECT_NEAR(road.points[1].z, w.plan.gateGround, 1.0e-3f);
    for (int i = 0; i < 3; ++i) {
        const glm::vec3 a = road.points[size_t(i)];
        EXPECT_NEAR(Designed(w, glm::vec2(a.x, a.y)), a.z, 1.0e-3f) << "the bed at point " << i;
    }
    const glm::vec3 a = road.points[1], b = road.points[2];
    EXPECT_LE(a.z - b.z, glm::length(glm::vec2(b.x - a.x, b.y - a.y)) / 8.0f + 1.0e-3f);
    EXPECT_NEAR(w.plan.arrive.y, b.z, 1.0e-3f);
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

TEST(Fort, TheWardWallsStandOverTheirTerraces) {
    // The 2 ward walls part the castle in 3 wards: each one's walk is level, 5.5 m over the terrace behind it.
    const FortWorld& w = FortSetup();
    std::set<int> heights;
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Wall || r.part != FortPart::InnerWall) continue;
        EXPECT_EQ(r.lo, r.hi) << "a level walk";
        heights.insert(int(std::lround((r.hi - w.plan.base) * 1000.0f)));
    }
    EXPECT_EQ(heights, (std::set<int>{int(std::lround((w.plan.levels[2] + 5.5f) * 1000.0f)), int(std::lround((w.plan.levels[4] + 5.5f) * 1000.0f))}));
}

TEST(Fort, TheKeepIsHollowOnItsKeelWithTimberFloors) {
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize, g0 = w.plan.keepGround;
    const glm::vec2 c = w.plan.keep;
    EXPECT_EQ(VoxelAt(*w.generator, vs, glm::vec3(c.x, g0 - 0.25f, c.y)), m.bedrock) << "the sanctum's keel floor";
    EXPECT_EQ(VoxelAt(*w.generator, vs, glm::vec3(c.x, g0 + 2.0f, c.y)), 0) << "the sanctum is open";
    EXPECT_EQ(VoxelAt(*w.generator, vs, glm::vec3(c.x, g0 + 5.1f, c.y)), m.planks) << "the first timber floor";
    EXPECT_EQ(VoxelAt(*w.generator, vs, glm::vec3(c.x + 7.9f, g0 + 2.0f, c.y + 5.0f)), m.ashlar) << "the lower shell's plain face";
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
        const int k = i % 12, s = ((k - FortStairOf(*tower).phase) % 12 + 12) % 12;
        const float top = float(i / 12) * 3.0f + float(k + 1) * 0.25f;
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
    EXPECT_GE(stairs, 17) << "6 flank towers, 6 gate towers, the mage tower, the keep, the drain, the undercroft and the secret way";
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
            for (const float depth : {0.2f, -1.0f}) {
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
    EXPECT_GE(doors, 25) << "the 6 flank towers (12), the 6 gate towers (12), the mage tower (1)";
}

TEST(Fort, TheGatePassagesLeadFromTheRoadToTheUpperWard) {
    // G1 and its ramp up to the lowest terrace, then G2 and G3 through the ward walls: each passage is open to 2 m over its
    // floor (castle-siege.md "Gates and doors").
    const FortWorld& w = FortSetup();
    CachedVoxels voxels{w, {}};
    const auto open = [&](glm::vec3 from, float along) {
        for (float h = 0.125f; h < 2.0f; h += 0.25f)
            if (voxels.From(from, along, h, 0.0f) != 0) return false;
        return voxels.From(from, along, -0.125f, 0.0f) != 0;
    };
    const glm::vec3 g1(w.plan.gatePoint.x, w.plan.gateGround, w.plan.gatePoint.y);
    for (float x = -1.0f; x <= 4.0f; x += 1.0f) EXPECT_TRUE(open(g1, x)) << "G1 at " << x << " m before it";
    ASSERT_EQ(w.plan.gates.size(), 3u);
    for (const size_t k : {size_t(0), size_t(2)}) {
        const glm::vec3 groove = 0.5f * (w.plan.gates[k].a + w.plan.gates[k].b);   // the outer groove, 1 m before the wall's middle
        for (float x = 1.0f; x >= (k == 0 ? -8.5f : -5.5f); x -= 0.5f) EXPECT_TRUE(open(groove, x)) << "G" << (k == 0 ? 2 : 3) << " at " << x << " m from its groove";
        EXPECT_EQ(voxels.From(groove, -2.0f, 3.3f, 0.0f), 0) << "under the vault's crown";
        EXPECT_NE(voxels.From(groove, -2.0f, 3.3f, 1.4f), 0) << "the vault's haunch";
    }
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

TEST(Fort, G2TrapsBetweenTwoPortcullisesUnderItsMurderHoles) {
    // castle-siege.md "Gates and doors": 2 grooves across G2's passage with the murder holes between them, 1 groove and 1
    // hole in G3; each hole runs from the chamber's floor to the passage, each groove up beside the chamber. The jamb beside
    // a groove is ashlar, which the gate by force breaks.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    CachedVoxels voxels{w, {}};
    ASSERT_EQ(w.plan.gates.size(), 3u);
    ASSERT_EQ(w.plan.jambs.size(), 3u);
    const auto mid = [&](size_t k) { return 0.5f * (w.plan.gates[k].a + w.plan.gates[k].b); };
    EXPECT_NEAR(glm::length(mid(0) - mid(1)), 5.5f, 1.0e-3f) << "the trap between G2's portcullises";
    for (size_t k = 0; k < 3; ++k) {
        for (const float z : {-1.625f, 1.625f}) EXPECT_EQ(voxels.From(mid(k), 0.0f, 3.0f, z), 0) << "groove " << k << " runs into the wall";
        EXPECT_EQ(voxels.From(mid(k), 0.0f, 6.5f, 0.0f), 0) << "the slot over groove " << k;
        EXPECT_EQ(voxels.At(0.5f * (w.plan.jambs[k].box.min + w.plan.jambs[k].box.max) + glm::vec3(w.plan.east.x, 0.0f, w.plan.east.y) * 0.75f), m.ashlar) << "jamb " << k;
    }
    ASSERT_EQ(w.plan.cauldrons.size(), 3u);
    for (const FortCauldron& c : w.plan.cauldrons) {
        EXPECT_EQ(c.hole.x, c.floor.x);
        EXPECT_EQ(c.hole.z, c.floor.z);
        for (float y = c.floor.y + 0.125f; y < c.hole.y + 2.0f; y += 0.25f) EXPECT_EQ(voxels.At(glm::vec3(c.hole.x, y, c.hole.z)), 0) << "the murder hole at " << y - c.floor.y << " m";
        EXPECT_NE(voxels.At(c.at - glm::vec3(0.0f, 0.125f, 0.0f)), 0) << "the cauldron stands on the chamber's floor";
        EXPECT_EQ(voxels.At(c.at + glm::vec3(0.0f, 0.5f, 0.0f)), 0) << "in the open";
    }
}

TEST(Fort, TheWeakSpotsAreWhereTheDesignPutsThem) {
    // castle-siege.md "Weak spots on walls": the filled-in gate is brick in a granite arch with a niche behind; the repair
    // patch is brick in the gate yard's curtain; the latrine chute drops from its plank seat; the well reaches water; the
    // shored bay stands on 2 props over a cellar in tuff.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    CachedVoxels voxels{w, {}};
    ASSERT_EQ(std::string(w.plan.routes.at(1).name), "R2 old gate");
    const FortBox infill = w.plan.routes[1].open.at(0);
    const glm::vec3 gate(0.5f * (infill.min.x + infill.max.x), infill.min.y, 0.5f * (infill.min.z + infill.max.z));
    const float half = 0.5f * std::abs(glm::dot(glm::vec2(infill.max.x - infill.min.x, infill.max.z - infill.min.z), w.plan.east));
    EXPECT_EQ(voxels.From(gate, 0.0f, 1.5f, 0.0f), m.brick) << "the old gate's infill";
    EXPECT_EQ(voxels.From(gate, 0.0f, 1.5f, 2.0f), 0) << "its old passage, a niche";
    EXPECT_EQ(voxels.From(gate, half + 0.4f, 1.5f, 0.0f), m.granite) << "its arch";
    int patch = 0;
    for (const FortRecord& r : w.plan.records) patch += r.shape == FortShape::Wall && r.patchHi > r.patchLo ? 1 : 0;
    EXPECT_EQ(patch, 1) << "the repair patch";
    EXPECT_EQ(voxels.Plan(60.0f, 3.875f, 47.5f), m.planks) << "the chute's seat";
    for (float y = -1.5f; y < 3.5f; y += 1.0f) EXPECT_EQ(voxels.Plan(60.0f, y, 47.5f), 0) << "the chute at " << y;
    EXPECT_EQ(voxels.Plan(50.0f, -23.0f, 40.0f), m.water) << "the well's water";
    EXPECT_EQ(voxels.Plan(50.0f, -10.0f, 40.0f), 0) << "its shaft";
    const glm::vec3 bay = w.plan.shoredBay;   // between the tops of the 2 props
    for (const float x : {-0.5f, 0.5f}) EXPECT_EQ(voxels.From(bay, x, -1.0f, 0.0f), m.wood) << "a prop";
    EXPECT_EQ(voxels.From(bay, 0.0f, -1.0f, 1.0f), 0) << "the cellar";
    EXPECT_EQ(voxels.From(bay, 0.0f, -3.25f, 0.0f), m.tuff) << "its floor";
    // The joint either side of the bay steps a voxel out and back each metre: cut through at every height, and no slot of
    // it as high as a man.
    for (const float side : {-1.0f, 1.0f}) {
        EXPECT_EQ(voxels.From(bay, side * 1.0625f, 5.0f, 0.0f), 0) << "the bay's joint";
        EXPECT_EQ(voxels.From(bay, side * 1.1875f, 6.0f, 0.0f), 0) << "the bay's joint, a course higher";
        EXPECT_NE(voxels.From(bay, side * 1.1875f, 5.0f, 0.0f), 0);
        EXPECT_NE(voxels.From(bay, side * 1.0625f, 6.0f, 0.0f), 0);
    }
}

TEST(Fort, TheSecretTunnelLeadsFromTheCisternToItsTuffPlug) {
    // castle-siege.md "Room list": from the foot of the stair under the cistern, 1 m wide and 2.25 m high, down along the
    // hill, then level to a tuff plug where the hill ends over it.
    const FortWorld& w = FortSetup();
    CachedVoxels voxels{w, {}};
    std::vector<const FortRecord*> legs;
    for (const FortRecord& r : w.plan.records)
        if (r.shape == FortShape::Tunnel && r.part == FortPart::Tunnel && r.height == 2.25f) legs.push_back(&r);
    ASSERT_EQ(legs.size(), 2u) << "the sloping leg and the level one to the plug";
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
    const glm::vec3 inside = mouth - glm::vec3(w.plan.east.x, 0.0f, w.plan.east.y) * 0.75f;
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

namespace {
    /// The chunk at the origin (4 m a side) that `records` stamp into air far over the ground.
    std::unique_ptr<Chunk> StampRecords(const std::vector<FortRecord>& records, std::vector<std::string> texts, const WorldMaterials& m) {
        FortPlan plan;
        plan.placed = true;
        plan.records = records;
        plan.texts = std::move(texts);
        std::vector<float> ground(size_t(kChunkSize) * kChunkSize, -1000.0f);
        auto chunk = std::make_unique<Chunk>();
        StampFort(plan, m, 0.125f, glm::ivec3(0), ground.data(), *chunk);
        return chunk;
    }
    FortRecord Block(FortShape shape, glm::ivec3 min, glm::ivec3 max, uint8_t id) {
        FortRecord r;
        r.part = FortPart::Interiors;
        r.shape = shape;
        r.id = id;
        r.min = min;
        r.max = max;
        r.a = glm::vec2(float(min.x), float(min.z)) * 0.125f;
        r.b = glm::vec2(float(max.x), float(max.z)) * 0.125f;
        r.lo = float(min.y) * 0.125f;
        r.hi = float(max.y) * 0.125f;
        return r;
    }
}

// A Carve with a `half` writes each voxel of its font as a square of that size.
TEST(Fort, CarveScalesItsGlyphs) {
    MaterialLibrary library;
    const WorldMaterials m = RegisterDefaultWorldMaterials(library);
    FortRecord r = Block(FortShape::Carve, {0, 0, 0}, {32, 16, 3}, m.gold);
    r.a = {0.0f, 0.125f};
    r.b = {1.0f, 0.0f};
    r.hi = 2.0f;
    r.half = 0.25f;
    const auto chunk = StampRecords({r}, {"HI"}, m);
    int written = 0;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            const bool glyph = FortGlyph("HI"[(x / 2) / kFortGlyphAdvance], (x / 2) % kFortGlyphAdvance, (15 - y) / 2);
            EXPECT_EQ(chunk->Get(x, y, 0), glyph ? m.gold : 0) << x << " " << y;
            written += glyph ? 1 : 0;
        }
    EXPECT_EQ(written, 4 * (11 + 9));
}

// goblin-mines.md "The visual style": the rock round a Cavern shows dark and pale layers, its roof stays dark, and nothing
// but plain rock is painted. Without the 2 ids the rock stays as it was.
TEST(Fort, CavernPaintsTheRockRoundItInBands) {
    MaterialLibrary library;
    const WorldMaterials m = RegisterDefaultWorldMaterials(library);
    const FortRecord rock = Block(FortShape::Box, {0, 0, 0}, {32, 32, 32}, m.stone), post = Block(FortShape::Box, {5, 0, 15}, {7, 20, 17}, m.wood);
    FortRecord hall = Block(FortShape::Cavern, {3, 0, 3}, {29, 26, 29}, 0);
    hall.a = glm::vec2(1.0f);
    hall.b = glm::vec2(3.0f);
    hall.hi = 2.75f;
    hall.half = 0.375f;
    hall.height = 0.25f;
    for (const bool bands : {false, true}) {
        hall.fill = bands ? m.stoneDark : uint8_t(0);
        hall.cover = bands ? m.tuff : uint8_t(0);
        const auto chunk = StampRecords({rock, post, hall}, {}, m);
        int dark = 0, pale = 0, plain = 0;
        for (int z = 0; z < 32; ++z)
            for (int y = 0; y < 32; ++y)
                for (int x = 0; x < 32; ++x) {
                    const uint8_t id = chunk->Get(x, y, z);
                    dark += id == m.stoneDark ? 1 : 0;
                    pale += id == m.tuff ? 1 : 0;
                    plain += id == m.stone ? 1 : 0;
                    if (y >= 20) { EXPECT_NE(id, m.tuff) << "the vault and the roof hold no weak rock"; }
                    EXPECT_TRUE(id == 0 || id == m.stone || id == m.stoneDark || id == m.tuff || id == m.wood);
                }
        EXPECT_GT(plain, 0);
        if (!bands) { EXPECT_EQ(dark + pale, 0); continue; }
        EXPECT_GT(dark, pale);
        EXPECT_GT(pale, 0);
        EXPECT_EQ(chunk->Get(5, 4, 15), m.wood) << "timber in the wall stays timber";
    }
}

// A Vein turns plain rock to ore in lumps and touches nothing else: no air, no timber, and not every voxel of its band.
TEST(Fort, VeinReplacesRockOnly) {
    MaterialLibrary library;
    const WorldMaterials m = RegisterDefaultWorldMaterials(library);
    FortRecord vein = Block(FortShape::Vein, {0, 4, 4}, {32, 28, 12}, m.gold);
    vein.a = {0.0f, 1.0f};
    vein.b = {4.0f, 1.0f};
    vein.half = 0.5f;
    vein.lo = 1.0f;
    vein.hi = 1.5f;
    vein.height = 1.0f;
    const auto chunk = StampRecords({Block(FortShape::Box, {0, 0, 0}, {24, 32, 8}, m.stone), Block(FortShape::Box, {24, 0, 0}, {28, 32, 8}, m.planks), vein}, {}, m);
    int ore = 0;
    for (int z = 0; z < 32; ++z)
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x) {
                const uint8_t id = chunk->Get(x, y, z);
                if (id == m.gold) {
                    ++ore;
                    EXPECT_TRUE(x < 24 && z >= 4 && z < 8) << x << " " << y << " " << z;
                } else {
                    EXPECT_EQ(id, z < 8 && x < 28 ? (x < 24 ? m.stone : m.planks) : 0);
                }
            }
    const int band = 24 * 4 * 4;
    EXPECT_GT(ore, band * 2 / 5);
    EXPECT_LT(ore, band * 4 / 5);
}

// Over the chunks round the world's origin, in the 4 directions: a Carve's letters go on across a border, and a Vein is whole
// inside its own bounds (the same record with wider bounds stamps the same voxels).
TEST(Fort, LettersAndVeinsCrossChunkBorders) {
    MaterialLibrary library;
    const WorldMaterials m = RegisterDefaultWorldMaterials(library);
    const float vs = 0.125f;
    const std::vector<float> ground(size_t(kChunkSize) * kChunkSize, -1000.0f);
    const auto stamp = [&](const std::vector<FortRecord>& records, const glm::ivec3& coord) {
        FortPlan plan;
        plan.placed = true;
        plan.records = records;
        plan.texts = {"LOWBELL"};
        auto chunk = std::make_unique<Chunk>();
        StampFort(plan, m, vs, coord, ground.data(), *chunk);
        return chunk;
    };
    const FortRecord rock = Block(FortShape::Box, glm::ivec3(-32), glm::ivec3(32), m.stone);
    for (const glm::vec2 dir : {glm::vec2(1, 0), glm::vec2(0, 1), glm::vec2(-1, 0), glm::vec2(0, -1)}) {
        FortRecord text = Block(FortShape::Carve, glm::ivec3(-32), glm::ivec3(32), m.soot);
        text.a = -3.5f * dir;
        text.b = dir;
        text.hi = 0.75f;
        text.half = 0.25f;
        FortRecord vein = Block(FortShape::Vein, {0, 0, 0}, {0, 0, 0}, m.gold);
        vein.a = -3.5f * dir;
        vein.b = 3.5f * dir;
        vein.half = 0.5f;
        vein.lo = -1.0f;
        vein.hi = -0.5f;
        vein.height = 1.5f;
        // The bounds of FortVeinRecord: the band with a voxel round it, and a lump of 0.25 m up and down.
        const glm::ivec3 reach(dir.x != 0.0f ? 29 : 5, 0, dir.y != 0.0f ? 29 : 5);
        vein.min = -reach + glm::ivec3(0, -8 - 2, 0);
        vein.max = reach + glm::ivec3(0, 8 + 2 + 1, 0);
        FortRecord wide = vein;
        wide.min = glm::ivec3(-32);
        wide.max = glm::ivec3(32);
        int ore = 0, differ = 0, wrong = 0;
        for (int k = 0; k < 8; ++k) {
            const glm::ivec3 coord((k & 1) - 1, ((k >> 1) & 1) - 1, (k >> 2) - 1);
            const auto own = stamp({rock, vein}, coord), all = stamp({rock, wide}, coord), letters = stamp({text}, coord);
            for (int z = 0; z < kChunkSize; ++z)
                for (int y = 0; y < kChunkSize; ++y)
                    for (int x = 0; x < kChunkSize; ++x) {
                        ore += own->Get(x, y, z) == m.gold ? 1 : 0;
                        differ += own->Get(x, y, z) != all->Get(x, y, z) ? 1 : 0;
                        const glm::vec3 p = (glm::vec3(coord * kChunkSize + glm::ivec3(x, y, z)) + 0.5f) * vs;
                        const float along = (p.x - text.a.x) * dir.x + (p.z - text.a.y) * dir.y, depth = (p.x - text.a.x) * dir.y - (p.z - text.a.y) * dir.x;
                        const int column = int(std::floor(along / 0.25f)), row = int(std::floor((text.hi - p.y) / 0.25f)), letter = column / kFortGlyphAdvance;
                        const bool ink = depth >= 0.0f && depth < vs && column >= 0 && letter < 7 && FortGlyph("LOWBELL"[letter], column % kFortGlyphAdvance, row);
                        wrong += (letters->Get(x, y, z) == m.soot) != ink ? 1 : 0;
                    }
        }
        EXPECT_GT(ore, 56 * 8 * 4 * 2 / 5);
        EXPECT_EQ(differ, 0) << "the vein's bounds cut it";
        EXPECT_EQ(wrong, 0);
    }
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
    glm::vec3 lo(1.0e30f), hi(-1.0e30f);
    for (const FortRecord& r : w.plan.records) {
        if (r.shape != FortShape::Wall || (r.part != FortPart::Curtain && r.part != FortPart::KeepWall)) continue;
        lo = glm::min(lo, glm::vec3(r.a.x, w.plan.base - 12.0f, r.a.y));
        hi = glm::max(hi, glm::vec3(r.a.x, w.plan.keepGround + 24.0f, r.a.y));
    }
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

TEST(Fort, TheMarketLeavesTheRampAndTheStairClear) {
    // castle-interiors.md "The market": 7 stalls in the gate yard with their counters 1 m high, and the market cross. No
    // fit-out stands on the ramp up from the outer gate, and a lane 2 m wide runs on from it to the back row of stalls.
    const FortWorld& w = FortSetup();
    const WorldMaterials& m = w.land.materials;
    const float vs = w.land.voxelSize;
    CachedVoxels voxels{w, {}};
    const glm::vec2 fromGate = w.plan.gatePoint - w.plan.frameOrigin;
    const glm::vec2 gate(glm::dot(fromGate, w.plan.east), glm::dot(fromGate, w.plan.south));
    for (float x = gate.x - 8.5f; x < gate.x - 2.0f; x += 4.0f * vs)
        for (float z = gate.y - 1.0f; z < gate.y + 1.0f; z += 2.0f * vs) {
            int solid = 0;
            for (float y = 0.5f * vs + 0.125f; y < 2.5f; y += vs) solid += voxels.At(FortPlanPoint(w.plan, glm::vec3(x, y, z))) != 0 ? 1 : 0;
            ASSERT_EQ(solid, 0) << "the way in from the gate at " << x << " " << z;
        }
    struct Stall {
        float x, z, back;   // the counter's middle on the street's side; the way to the stall's back
        uint8_t awning;
    };
    for (const Stall& s : {Stall{36.25f, -16.25f, -1.0f, m.clothOchre}, Stall{36.25f, -12.75f, -1.0f, m.clothIndigo}, Stall{36.25f, -9.25f, -1.0f, m.clothCrimson},
                           Stall{36.25f, -5.75f, -1.0f, m.clothOchre}, Stall{39.5f, -6.25f, 1.0f, m.clothIndigo}, Stall{39.5f, -2.75f, 1.0f, m.clothCrimson},
                           Stall{40.5f, -23.25f, 1.0f, 0}}) {
        const auto at = [&](float back, float y, float along) { return voxels.At(FortPlanPoint(w.plan, glm::vec3(s.x + s.back * back, y, s.z + along))); };
        EXPECT_EQ(at(0.25f, 1.0f - 0.5f * vs, 0.0f), m.wood) << "a counter's top at " << s.x << " " << s.z;
        EXPECT_EQ(at(0.25f, 2.1f, 0.0f), 0) << "air under the awning at " << s.x << " " << s.z;
        // 5 stripes of 0.5 m: the stall's colour lies in the first, the middle and the last.
        EXPECT_EQ(at(0.25f, 2.5f - 0.5f * vs, 0.0f), s.awning) << "the awning at " << s.x << " " << s.z;
    }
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

TEST(Fort, TheMageTowerOpensToItsTerraceAndTheBridge) {
    // castle-interiors.md "The mage tower" and "Rules every room keeps" 4 and 5: 2.5 m round the well stay air to 2.5 m over
    // its terrace; both doors are 1 x 2.25 m; each floor is solid under its reach target with head room over it; the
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
    for (float z = 37.5f + 0.5f * vs; z < 42.5f; z += vs)
        for (float x = 47.5f + 0.5f * vs; x < 52.5f; x += vs) {
            const float dx = x - 50.0f, dz = z - 40.0f;
            if (dx * dx + dz * dz > 2.5f * 2.5f || (std::abs(dx) < 1.25f && std::abs(dz) < 1.25f)) continue;
            for (float y = 4.0f + 0.5f * vs; y < 6.5f; y += vs) ASSERT_EQ(voxels.Plan(x, y, z), 0) << "round the well at " << x << " " << y << " " << z;
        }
    clear(40.5f, 40.25f, 41.5f, 41.5f, 4.0f, 2.25f, "the ground door");
    clear(40.5f, 32.5f, 41.5f, 33.75f, 12.8f, 2.25f, "the north door");
    EXPECT_NE(voxels.Plan(41.0f, 4.0f - 0.5f * vs, 41.0f), 0) << "the ground door's sill";
    EXPECT_NE(voxels.Plan(41.0f, 12.8f - 0.5f * vs, 33.0f), 0) << "the north door's sill";
    EXPECT_NE(voxels.Plan(42.0f, 5.0f, 41.0f), 0) << "the shell beside the ground door";
    EXPECT_NE(voxels.Plan(42.0f, 13.5f, 33.0f), 0) << "the shell beside the north door";
    // The bridge: planks from the door down to the edge of the keep's terrace, head room over them.
    const auto deckAt = [&](float z) {
        for (float y = 13.5f + 0.5f * vs; y > 4.0f; y -= vs)
            if (voxels.Plan(41.0f, y - vs, z) != 0) return y;
        return 0.0f;
    };
    float deck = 12.8f;
    for (float z = 32.5f - 0.5f * vs; z > 30.5f; z -= vs) {
        const float y = deckAt(z);
        EXPECT_EQ(voxels.Plan(41.0f, y - vs, z), m.planks) << "the bridge at " << z;
        EXPECT_NEAR(y, deck, 0.5f) << "a step of the bridge at " << z;
        for (float h = 0.0f; h < 2.0f; h += vs) EXPECT_EQ(voxels.Plan(41.0f, y + h, z), 0) << "over the bridge at " << y + h << " " << z;
        deck = y;
    }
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
