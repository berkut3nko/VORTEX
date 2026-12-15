// The baked world map as voxels (docs/design/land.md "From the map to voxels", [land-3]): the sampling is pinned bit for
// bit, the column classes agree with the voxel loop, and water stands at the map's levels.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <vector>

import vortex.voxel;

using namespace vortex::voxel;

namespace {
    constexpr int kW = 24, kH = 20;
    constexpr int kLakeA = 10 + 8 * kW, kLakeB = 11 + 8 * kW;   // cells (10, 8) and (11, 8)
    constexpr float kLakeLevel = 20.0f;

    /// A hand-made map (no bake: the bake may differ between platforms, the sampling may not): a round island of
    /// forest, mountain and desert with hard bands, a two-cell lake, and the sea around it.
    std::shared_ptr<LandMap> SampleMap() {
        auto m = std::make_shared<LandMap>();
        m->width = kW;
        m->height = kH;
        m->cellSize = 4.0f;
        const size_t n = size_t(kW) * kH;
        m->heights.resize(n);
        m->water.assign(n, 0.0f);
        m->waterKind.assign(n, WaterKind::None);
        m->biomes.resize(n);
        m->regions.resize(n);
        m->hardness.resize(n);
        m->lakeOf.assign(n, 0);
        for (int z = 0; z < kH; ++z) {
            for (int x = 0; x < kW; ++x) {
                const uint32_t i = m->Index(x, z);
                const int r2 = (x - 12) * (x - 12) + (z - 10) * (z - 10);
                if (r2 > 64) {
                    m->heights[i] = -2.0f - float(r2 - 64) * 0.25f;
                    m->biomes[i] = uint8_t(LandBiome::Sea);
                    m->waterKind[i] = WaterKind::Sea;
                    continue;
                }
                m->heights[i] = 0.5f + float(64 - r2) * 0.4f;
                const LandBiome b = x < 12 ? LandBiome::Forest : (z < 10 ? LandBiome::Mountain : LandBiome::Desert);
                m->biomes[i] = uint8_t(b);
                m->regions[i] = uint8_t(b);
                m->hardness[i] = x % 3 == 0 ? 10 : 3;
            }
        }
        m->lakes.push_back({kLakeLevel, 2, 2.0f, true});
        for (uint32_t i : {uint32_t(kLakeA), uint32_t(kLakeB)}) {
            m->heights[i] = 18.0f;
            m->waterKind[i] = WaterKind::Lake;
            m->water[i] = kLakeLevel;
            m->biomes[i] = uint8_t(LandBiome::Lake);
            m->regions[i] = 0;
            m->lakeOf[i] = 1;
        }
        m->starterRegion = int(LandBiome::Forest);
        return m;
    }

    LandGeneratorSettings SampleSettings(const LandMap& m) {
        LandGeneratorSettings s;
        MaterialLibrary library;
        s.materials = RegisterDefaultWorldMaterials(library);
        s.origin = CenteredLandOrigin(m);
        return s;
    }

    glm::vec2 CellCentre(const LandMap& m, const LandGeneratorSettings& s, uint32_t cell) {
        return s.origin + glm::vec2((float(cell % uint32_t(m.width)) + 0.5f) * m.cellSize, (float(cell / uint32_t(m.width)) + 0.5f) * m.cellSize);
    }

    uint64_t Mix(uint64_t h, uint64_t v) {
        h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
        h ^= h >> 31;
        h *= 0xbf58476d1ce4e5b9ull;
        return h ^ (h >> 29);
    }
}

TEST(LandSampling, GoldenHash) {
    const auto map = SampleMap();
    const LandGeneratorSettings s = SampleSettings(*map);
    uint64_t h = 0;
    // Heights and water on a 0.73 m grid over the map and 10 m past its edge.
    for (int k = 0; k < 160; ++k)
        for (int i = 0; i < 160; ++i) {
            const float x = -58.0f + float(i) * 0.73f, z = -50.0f + float(k) * 0.73f;
            h = Mix(h, std::bit_cast<uint32_t>(LandHeight(*map, s, x, z)));
            h = Mix(h, std::bit_cast<uint32_t>(LandWaterLevel(*map, s, x, z)));
        }
    // Every voxel of a few columns of chunks: the forest (with its trees), the lake, the mountain, the desert and the shore.
    const auto generator = CreateLandGenerator(map, s);
    auto chunk = std::make_unique<Chunk>();
    for (const glm::ivec2 column : {glm::ivec2(-2, -1), glm::ivec2(-1, -1), glm::ivec2(2, -2), glm::ivec2(1, 2), glm::ivec2(-7, 0), glm::ivec2(-3, 0)})
        for (int row = -4; row <= 8; ++row) {
            *chunk = Chunk{};
            const ChunkContent c = generator->Generate(glm::ivec3(column.x, row, column.y), *chunk);
            h = Mix(h, uint64_t(c.kind) << 8 | c.uniformId);
            if (c.kind == ChunkKind::Dense) h = Mix(h, ChunkHash(*chunk));
        }
    std::printf("LandSampling golden hash: 0x%016llxull\n", static_cast<unsigned long long>(h));
    EXPECT_EQ(h, kLandSamplingGoldenHash);
}

TEST(LandSampling, ClassifiedRowsAgreeWithTheVoxelLoop) {
    const auto map = SampleMap();
    LandGeneratorSettings s = SampleSettings(*map);
    const auto generator = CreateLandGenerator(map, s);
    s.skipClassifiedRows = false;
    const auto full = CreateLandGenerator(map, s);
    auto a = std::make_unique<Chunk>(), b = std::make_unique<Chunk>();
    int checked = 0;
    for (int cz = -11; cz <= 11; cz += 2)
        for (int cx = -13; cx <= 13; cx += 2) {
            const ColumnClass c = generator->ClassifyColumn(cx, cz);
            ASSERT_TRUE(c.known);
            ASSERT_LT(c.solidBelow, c.emptyFrom);
            for (int row = c.solidBelow - 2; row <= c.emptyFrom + 1; ++row) {
                *a = Chunk{};
                *b = Chunk{};
                const ChunkContent ca = generator->Generate(glm::ivec3(cx, row, cz), *a);
                const ChunkContent cb = full->Generate(glm::ivec3(cx, row, cz), *b);
                if (row >= c.emptyFrom || row < c.solidBelow) {
                    ASSERT_EQ(cb.kind, ChunkKind::Dense);
                    const uint8_t expected = row >= c.emptyFrom ? 0 : c.solidId;
                    for (uint8_t id : b->ids) ASSERT_EQ(id, expected) << cx << " " << row << " " << cz;
                    EXPECT_EQ(ca.kind, row >= c.emptyFrom ? ChunkKind::Empty : ChunkKind::Uniform);
                    ++checked;
                } else {
                    EXPECT_EQ(ChunkHash(*a), ChunkHash(*b));
                }
            }
        }
    EXPECT_GT(checked, 100);
}

TEST(LandSampling, WaterStandsAtTheMapsLevels) {
    const auto map = SampleMap();
    const LandGeneratorSettings s = SampleSettings(*map);
    for (uint32_t cell : {uint32_t(kLakeA), uint32_t(kLakeB)}) {
        const glm::vec2 p = CellCentre(*map, s, cell);
        EXPECT_EQ(LandWaterLevel(*map, s, p.x, p.y), kLakeLevel);
        EXPECT_LT(LandHeight(*map, s, p.x, p.y), kLakeLevel);
    }
    // The open sea, past the map's edge too.
    for (const glm::vec2 p : {glm::vec2(-45.0f, -38.0f), glm::vec2(500.0f, 0.0f)}) {
        EXPECT_EQ(LandWaterLevel(*map, s, p.x, p.y), 0.0f);
        EXPECT_LT(LandHeight(*map, s, p.x, p.y), 0.0f);
    }
    // Dry land in the middle of the island: no water, above the sea.
    const glm::vec2 dry = CellCentre(*map, s, map->Index(14, 12));
    EXPECT_EQ(LandWaterLevel(*map, s, dry.x, dry.y), kNoLandWater);
    EXPECT_GT(LandHeight(*map, s, dry.x, dry.y), 0.0f);
}

TEST(LandSampling, TheSpawnIsDryLevelGroundInTheStarterRegion) {
    const auto map = SampleMap();
    const LandGeneratorSettings s = SampleSettings(*map);
    const glm::vec2 p = LandSpawn(*map, s);
    const int x = int(std::floor((p.x - s.origin.x) / map->cellSize)), z = int(std::floor((p.y - s.origin.y) / map->cellSize));
    ASSERT_TRUE(x >= 0 && z >= 0 && x < map->width && z < map->height);
    EXPECT_EQ(map->regions[map->Index(x, z)], uint8_t(LandBiome::Forest));
    EXPECT_EQ(LandWaterLevel(*map, s, p.x, p.y), kNoLandWater);
}

TEST(LandSampling, EveryTreeVoxelJoinsTheGroundByFaces) {
    // A blast frees what no face path ties to the ground; a tree voxel that only touches its tree by an edge or a corner
    // (a thin branch, a ragged leaf rim) would stay in the air when its tree falls. Every wood and foliage voxel of the
    // trees in a block of the forest reaches the ground, or the block's edge, through faces.
    const auto map = SampleMap();
    const LandGeneratorSettings s = SampleSettings(*map);
    const auto generator = CreateLandGenerator(map, s);
    const WorldMaterials& m = s.materials;
    constexpr int kCx0 = -7, kCz0 = -3, kRow0 = -1, kNx = 6, kNz = 6, kNy = 12;
    constexpr int kX = kNx * kChunkSize, kY = kNy * kChunkSize, kZ = kNz * kChunkSize;
    std::vector<uint8_t> ids(size_t(kX) * kY * kZ, 0);
    const auto at = [&](int x, int y, int z) { return size_t(x) + size_t(kX) * (size_t(y) + size_t(kY) * size_t(z)); };
    auto chunk = std::make_unique<Chunk>();
    for (int cz = 0; cz < kNz; ++cz)
        for (int row = 0; row < kNy; ++row)
            for (int cx = 0; cx < kNx; ++cx) {
                *chunk = Chunk{};
                const ChunkContent c = generator->Generate(glm::ivec3(kCx0 + cx, kRow0 + row, kCz0 + cz), *chunk);
                for (int z = 0; z < kChunkSize; ++z)
                    for (int y = 0; y < kChunkSize; ++y)
                        for (int x = 0; x < kChunkSize; ++x)
                            ids[at(cx * kChunkSize + x, row * kChunkSize + y, cz * kChunkSize + z)] =
                                c.kind == ChunkKind::Dense ? chunk->ids[Chunk::VoxelIndex(x, y, z)] : c.uniformId;
            }
    const auto tree = [&](uint8_t v) {
        return v != 0 && (v == m.wood || v == m.barkPale || v == m.deadwood || v == m.leaves || v == m.leavesAutumn || v == m.needles);
    };
    // Seeds: every solid voxel that is not a tree's (the ground, rocks, ground plants) and every voxel on the block's edge.
    std::vector<uint8_t> reached(ids.size(), 0);
    std::vector<glm::ivec3> open;
    size_t trees = 0;
    for (int z = 0; z < kZ; ++z)
        for (int y = 0; y < kY; ++y)
            for (int x = 0; x < kX; ++x) {
                const uint8_t v = ids[at(x, y, z)];
                if (v == 0 || v == m.water) continue;
                trees += tree(v) ? 1 : 0;
                const bool edge = x == 0 || y == 0 || z == 0 || x == kX - 1 || y == kY - 1 || z == kZ - 1;
                if (!tree(v) || edge) {
                    reached[at(x, y, z)] = 1;
                    open.push_back(glm::ivec3(x, y, z));
                }
            }
    ASSERT_GT(trees, 2000u) << "the block holds trees";
    while (!open.empty()) {
        const glm::ivec3 p = open.back();
        open.pop_back();
        for (const glm::ivec3 d : {glm::ivec3(1, 0, 0), glm::ivec3(-1, 0, 0), glm::ivec3(0, 1, 0), glm::ivec3(0, -1, 0), glm::ivec3(0, 0, 1),
                                   glm::ivec3(0, 0, -1)}) {
            const glm::ivec3 q = p + d;
            if (q.x < 0 || q.y < 0 || q.z < 0 || q.x >= kX || q.y >= kY || q.z >= kZ) continue;
            const size_t i = at(q.x, q.y, q.z);
            if (reached[i] || ids[i] == 0 || ids[i] == m.water) continue;
            reached[i] = 1;
            open.push_back(q);
        }
    }
    size_t loose = 0;
    glm::ivec3 first(0);
    for (int z = 0; z < kZ; ++z)
        for (int y = 0; y < kY; ++y)
            for (int x = 0; x < kX; ++x)
                if (tree(ids[at(x, y, z)]) && !reached[at(x, y, z)] && loose++ == 0) first = glm::ivec3(x, y, z);
    EXPECT_EQ(loose, 0u) << "of " << trees << " tree voxels; the first at block voxel " << first.x << " " << first.y << " " << first.z;
}

namespace {
    /// A forest without a sea (no bake): the dark forest (spruce and pine) on the near half, the forest (oak, birch,
    /// spruce) on the far half; flat at 10 m for x < 12 cells, then a slope of 0.4 rising to the east.
    std::shared_ptr<LandMap> ForestMap() {
        auto m = std::make_shared<LandMap>();
        m->width = kW;
        m->height = kH;
        m->cellSize = 4.0f;
        const size_t n = size_t(kW) * kH;
        m->heights.resize(n);
        m->water.assign(n, 0.0f);
        m->waterKind.assign(n, WaterKind::None);
        m->biomes.resize(n);
        m->regions.resize(n);
        m->hardness.assign(n, 3);
        m->lakeOf.assign(n, 0);
        for (int z = 0; z < kH; ++z)
            for (int x = 0; x < kW; ++x) {
                const uint32_t i = m->Index(x, z);
                m->heights[i] = x < 12 ? 10.0f : 10.0f + 1.6f * float(x - 11);
                const LandBiome b = z < kH / 2 ? LandBiome::DarkForest : LandBiome::Forest;
                m->biomes[i] = uint8_t(b);
                m->regions[i] = uint8_t(b);
            }
        m->starterRegion = int(LandBiome::Forest);
        return m;
    }
}

TEST(LandSampling, TreeBranchesLeaveHeadroomOverTheGround) {
    // A player walks under a canopy or round a trunk, never into a fence of twigs (2026-12-04: G27's walker stood still
    // in a spruce stand whose lowest whorls drooped to 0.85 m over the ground, a wood collider at chest height between
    // the trunks). Away from the trunks (kTrunkClear: a trunk's jagged side, a root), no living wood lies higher than a
    // step and lower than kHeadroom (a player's 1.8 m with a margin) over the land's ground (LandHeight). Dead wood (a
    // snag's stub, a nurse log) is one obstacle to walk round, not a fence.
    constexpr float kStep = 0.35f, kHeadroom = 2.0f;
    constexpr int kTrunkClear = 4;   // voxels (0.5 m)
    const auto map = ForestMap();
    const LandGeneratorSettings s = SampleSettings(*map);
    const auto generator = CreateLandGenerator(map, s);
    const WorldMaterials& m = s.materials;
    const auto wood = [&](uint8_t v) { return v == m.wood || v == m.barkPale; };
    // The map less 2 chunks at its edges, one chunk at a time (rows 4..48 m); per voxel column: does wood stand on the
    // ground there (a trunk or a root), and the lowest wood over a step above it.
    constexpr int kCx0 = -kW / 2 + 2, kCz0 = -kH / 2 + 2, kNx = kW - 4, kNz = kH - 4, kRow0 = 1, kNy = 11;
    constexpr int kX = kNx * kChunkSize, kZ = kNz * kChunkSize;
    std::vector<uint8_t> trunk(size_t(kX) * kZ, 0);
    std::vector<float> ground(size_t(kX) * kZ), lowestOf(size_t(kX) * kZ, 1.0e9f);
    for (int z = 0; z < kZ; ++z)
        for (int x = 0; x < kX; ++x)
            ground[size_t(x) + size_t(kX) * size_t(z)] =
                LandHeight(*map, s, (float(kCx0 * kChunkSize + x) + 0.5f) * s.voxelSize, (float(kCz0 * kChunkSize + z) + 0.5f) * s.voxelSize);
    auto chunk = std::make_unique<Chunk>();
    size_t woods = 0;
    for (int cz = 0; cz < kNz; ++cz)
        for (int row = 0; row < kNy; ++row)
            for (int cx = 0; cx < kNx; ++cx) {
                *chunk = Chunk{};
                const ChunkContent c = generator->Generate(glm::ivec3(kCx0 + cx, kRow0 + row, kCz0 + cz), *chunk);
                if (c.kind != ChunkKind::Dense) continue;
                for (int z = 0; z < kChunkSize; ++z)
                    for (int y = 0; y < kChunkSize; ++y)
                        for (int x = 0; x < kChunkSize; ++x) {
                            if (!wood(chunk->ids[Chunk::VoxelIndex(x, y, z)])) continue;
                            ++woods;
                            const size_t column = size_t(cx * kChunkSize + x) + size_t(kX) * size_t(cz * kChunkSize + z);
                            const float over = float((kRow0 + row) * kChunkSize + y) * s.voxelSize - ground[column];
                            if (over <= kStep) trunk[column] = 1;
                            else lowestOf[column] = std::min(lowestOf[column], over);
                        }
            }
    ASSERT_GT(woods, 20000u) << "the forest holds trees";
    size_t low = 0;
    float lowest = 1.0e9f;
    glm::ivec2 first(0);
    for (int z = 0; z < kZ; ++z)
        for (int x = 0; x < kX; ++x) {
            const float over = lowestOf[size_t(x) + size_t(kX) * size_t(z)];
            if (over >= kHeadroom) continue;
            bool nearTrunk = false;
            for (int dz = -kTrunkClear; dz <= kTrunkClear && !nearTrunk; ++dz)
                for (int dx = -kTrunkClear; dx <= kTrunkClear && !nearTrunk; ++dx) {
                    const int qx = x + dx, qz = z + dz;
                    nearTrunk = qx >= 0 && qz >= 0 && qx < kX && qz < kZ && trunk[size_t(qx) + size_t(kX) * size_t(qz)] != 0;
                }
            if (nearTrunk) continue;
            if (low++ == 0) first = glm::ivec2(kCx0 * kChunkSize + x, kCz0 * kChunkSize + z);
            lowest = std::min(lowest, over);
        }
    EXPECT_EQ(low, 0u) << "columns with living wood " << kStep << ".." << kHeadroom << " m over the ground away from a trunk (the lowest "
                       << lowest << " m), the first at voxel x " << first.x << ", z " << first.y;
}

// The ground colour map (docs/design/land-detail.md "The ground colour map").

TEST(LandTint, TheSamplesShowTheGeneratorsTopVoxels) {
    const auto map = SampleMap();
    LandGeneratorSettings s = SampleSettings(*map);
    s.trees = false;
    s.structures = false;
    s.fort = false;
    // Voxel columns' middles, 8 voxels apart, over the whole island.
    constexpr float kStep = 1.0f;
    constexpr int kSide = 72;
    const glm::vec2 first(-36.0f + 0.5f * s.voxelSize, -36.0f + 0.5f * s.voxelSize);
    const std::vector<LandGroundSample> samples = SampleLandGround(*map, s, first, kStep, kSide, kSide);
    ASSERT_EQ(samples.size(), size_t(kSide) * kSide);
    const auto generator = CreateLandGenerator(map, s);
    auto chunk = std::make_unique<Chunk>();
    int dry = 0, same = 0;
    for (int z = 0; z < kSide; ++z)
        for (int x = 0; x < kSide; ++x) {
            const LandGroundSample& g = samples[size_t(x) + size_t(z) * kSide];
            const float wx = first.x + float(x) * kStep, wz = first.y + float(z) * kStep;
            EXPECT_EQ(std::bit_cast<uint32_t>(g.height), std::bit_cast<uint32_t>(LandHeight(*map, s, wx, wz)));
            EXPECT_EQ(g.underwater, LandWaterLevel(*map, s, wx, wz) > g.height);
            if (g.underwater || x % 4 != 0 || z % 4 != 0) continue;
            const glm::ivec3 v(int(std::floor(wx / s.voxelSize)), int(std::floor(g.height / s.voxelSize)) - 1, int(std::floor(wz / s.voxelSize)));
            const glm::ivec3 c(v.x >> 5, v.y >> 5, v.z >> 5);
            *chunk = Chunk{};
            if (generator->Generate(c, *chunk).kind != ChunkKind::Dense) continue;
            ++dry;
            same += chunk->ids[Chunk::VoxelIndex(v.x & 31, v.y & 31, v.z & 31)] == g.material;
        }
    ASSERT_GT(dry, 100);
    // The samples take the slope over 2 m and the generator over 2 voxels, so single columns at a threshold may differ.
    EXPECT_GE(same, dry * 8 / 10) << same << " of " << dry;
}

TEST(LandTint, TheBakeIsRepeatableAndBounded) {
    const auto map = SampleMap();
    LandGeneratorSettings s = SampleSettings(*map);
    MaterialLibrary materials;
    RegisterDefaultWorldMaterials(materials);
    const LandTint a = BakeLandTint(*map, s, materials), b = BakeLandTint(*map, s, materials);
    ASSERT_EQ(a.width, kW);
    ASSERT_EQ(a.height, kH);
    EXPECT_EQ(a.texels, b.texels);
    EXPECT_EQ(a.corner, s.origin);
    EXPECT_EQ(a.size, glm::vec2(float(kW), float(kH)) * map->cellSize);
    for (int z = 0; z < kH; ++z)
        for (int x = 0; x < kW; ++x) {
            const glm::vec4 t = LandTintTexel(a, x, z);
            for (int k = 0; k < 3; ++k) {
                EXPECT_GT(t[k], 0.0f);
                EXPECT_LT(t[k], 1.0f);
            }
            // The texel's height is the ground at its middle, within what 4 m of this island can change.
            const glm::vec2 at = CellCentre(*map, s, map->Index(x, z));
            EXPECT_NEAR(t.a, LandHeight(*map, s, at.x, at.y), 1.5f) << x << ", " << z;
        }
}

TEST(LandTint, NeighbourTexelsBlendAcrossABiomeBorder) {
    // Forest meets desert at x = 12 in the island's south: the colour walks from one to the other over several texels.
    const auto map = SampleMap();
    const LandGeneratorSettings s = SampleSettings(*map);
    MaterialLibrary materials;
    RegisterDefaultWorldMaterials(materials);
    const LandTint tint = BakeLandTint(*map, s, materials);
    const int z = 13;
    const auto redness = [&](int x) {
        const glm::vec4 t = LandTintTexel(tint, x, z);
        return t.r / t.g;
    };
    const float forest = redness(8), desert = redness(16);
    ASSERT_GT(desert, forest + 0.3f);
    float largest = 0.0f;
    for (int x = 8; x < 16; ++x) largest = std::max(largest, std::abs(redness(x + 1) - redness(x)));
    EXPECT_LT(largest, 0.75f * (desert - forest));   // without the blur one step holds all of it
}

TEST(LandTint, OnlyNaturalGroundHasAShare) {
    MaterialLibrary materials;
    const WorldMaterials m = RegisterDefaultWorldMaterials(materials);
    const auto share = [&](uint8_t id) { return materials.Get(kWorldPalette, id).landTint; };
    for (const uint8_t id : {m.grass, m.grassDry, m.moss, m.litter, m.mud, m.sand, m.snow}) {
        EXPECT_GT(share(id), 0.0f);
        EXPECT_LE(share(id), 1.0f);
        EXPECT_FALSE(materials.Name(kWorldPalette, id).empty());
    }
    for (const uint8_t id : {m.dirt, m.gravel, m.stone}) {
        EXPECT_GT(share(id), 1.0f);   // near the natural surface only
        EXPECT_LE(share(id), 2.0f);
    }
    for (const uint8_t id : {m.stoneDark, m.granite, m.ashlar, m.basalt, m.brick, m.planks, m.wood, m.leaves, m.water, m.scorched, m.stoneRimed, m.ice})
        EXPECT_EQ(share(id), 0.0f) << materials.Name(kWorldPalette, id);
}
