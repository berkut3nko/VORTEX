// The structure bench (docs/design/land.md "Structure bench"): its field is the land generator's own output, and each
// check fires on a planted fault and stays quiet on the same plan without it.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

import vortex.core;
import vortex.voxel;

using namespace vortex::voxel;

namespace {
    constexpr float kVs = kDefaultVoxelSize;
    constexpr float M = kBenchMiddle;
    constexpr float G = kBenchGround;

    const WorldMaterials& Ids() {
        static const WorldMaterials ids = [] {
            MaterialLibrary library;
            return RegisterDefaultWorldMaterials(library);
        }();
        return ids;
    }

    int V(float metres) { return int(std::floor(metres / kVs)); }

    /// A Box record as the wayside builder makes one (world metres).
    FortRecord Box(glm::vec3 lo, glm::vec3 hi, uint8_t id) {
        FortRecord r;
        r.shape = FortShape::Box;
        r.id = id;
        r.a = {lo.x, lo.z};
        r.b = {hi.x, hi.z};
        r.lo = lo.y;
        r.hi = hi.y;
        r.min = glm::ivec3(V(lo.x), V(lo.y), V(lo.z));
        r.max = glm::max(glm::ivec3(V(hi.x), V(hi.y), V(hi.z)), r.min + 1);
        return r;
    }

    /// A level Beam record from a to b, `half` either side.
    FortRecord Beam(glm::vec2 a, glm::vec2 b, float half, float y0, float y1, uint8_t id) {
        FortRecord r;
        r.shape = FortShape::Beam;
        r.a = a;
        r.b = b;
        r.half = half;
        r.lo = y0;
        r.hi = y1;
        r.id = id;
        const glm::vec2 lo = glm::min(a, b) - half - kVs, hi = glm::max(a, b) + half + kVs;
        r.min = glm::ivec3(V(lo.x), V(y0), V(lo.y));
        r.max = glm::ivec3(V(hi.x) + 1, V(y1) + 1, V(hi.y) + 1);
        return r;
    }

    BenchResult RunBench(std::vector<FortRecord> records, std::vector<FortOpening> openings = {}, std::vector<FortFooting> footings = {}) {
        auto plan = std::make_shared<FortPlan>();
        plan->records = std::move(records);
        plan->openings = std::move(openings);
        plan->footings = std::move(footings);
        plan->keep = {M, M};
        BenchStructure s;
        s.custom = plan;
        BenchOptions options;
        options.threads = 2;
        BenchResult r = RunStructureBench(s, BenchTerrain{}, options);
        EXPECT_EQ(r.error, "");
        return r;
    }

    uint32_t Count(const BenchResult& r, BenchCheck check) { return r.counts[size_t(check)]; }

    bool Has(const BenchResult& r, BenchCheck check, const std::string& what) {
        return std::any_of(r.defects.begin(), r.defects.end(), [&](const BenchDefect& d) { return d.check == check && d.what == what; });
    }

    std::string Lines(const BenchResult& r) {
        std::string s = BenchSummary(r);
        for (const BenchDefect& d : r.defects) s += "\n" + BenchDefectLine(r, d);
        return s;
    }

    /// The fort tests' map in small: a plain with a knoll (the site) and the sea to the south.
    LandSource Knoll() {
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
}

TEST(Bench, NamesRoundTrip) {
    for (const BenchTerrain& t : BenchPresetTerrains()) {
        BenchTerrain back;
        std::string error;
        ASSERT_TRUE(ParseBenchTerrain(BenchTerrainName(t), back, error)) << BenchTerrainName(t) << ": " << error;
        EXPECT_EQ(BenchTerrainName(back), BenchTerrainName(t));
    }
    EXPECT_EQ(BenchPresetTerrains().size(), 21u);
    for (int k = 0; k < kLandStructureKinds; ++k) {
        BenchStructure s;
        std::string error;
        ASSERT_TRUE(ParseBenchStructure(BenchKindName(LandStructureKind(k)), s, error)) << error;
        EXPECT_EQ(s.kind, LandStructureKind(k));
    }
    BenchStructure s;
    std::string error;
    ASSERT_TRUE(ParseBenchStructure("fort:curtain", s, error));
    EXPECT_TRUE(s.fort);
    EXPECT_EQ(s.part, FortPart::Curtain);
    EXPECT_FALSE(ParseBenchStructure("castle", s, error));
    BenchTerrain t;
    EXPECT_FALSE(ParseBenchTerrain("slope:20:up", t, error));
    ASSERT_TRUE(ParseBenchTerrain("world:12.5,-40", t, error));
    EXPECT_EQ(t.ground, BenchGround::World);
    EXPECT_FLOAT_EQ(t.at.y, -40.0f);
}

// The bench stamps each record alone, in plan order, on the generator's ground: the field must be the land generator's
// chunks with Hollowkeep stamped, voxel for voxel.
TEST(Bench, FieldEqualsTheLandGenerator) {
    const auto map = std::make_shared<const LandMap>(BakeLand(Knoll()));
    ASSERT_TRUE(map->site.placed);
    BenchStructure fort;
    fort.fort = true;
    BenchTerrain site;
    site.ground = BenchGround::Site;
    BenchOptions options;
    options.world = map;
    options.checks = false;
    const BenchResult r = RunStructureBench(fort, site, options);
    ASSERT_EQ(r.error, "");
    LandGeneratorSettings land;
    land.materials = Ids();
    land.origin = LandWorldOrigin(*map);
    land.trees = false;
    land.structures = false;
    land.relief = false;
    const auto generator = CreateLandGenerator(map, land);
    const BenchField& f = *r.field;
    auto chunk = std::make_unique<Chunk>();
    uint64_t differ = 0, compared = 0, stamped = 0;
    for (int cy = f.chunkMin.y; cy < f.chunkMax.y; ++cy)
        for (int cz = f.chunkMin.z; cz < f.chunkMax.z; ++cz)
            for (int cx = f.chunkMin.x; cx < f.chunkMax.x; ++cx) {
                *chunk = Chunk{};
                const ChunkContent c = generator->Generate({cx, cy, cz}, *chunk);
                if (c.kind == ChunkKind::Uniform) std::memset(chunk->ids, c.uniformId, sizeof(chunk->ids));
                const int i = f.ChunkIndex({cx, cy, cz});
                stamped += f.owner[size_t(i)] ? 1 : 0;
                for (int z = 0; z < kChunkSize; ++z)
                    for (int y = 0; y < kChunkSize; ++y)
                        for (int x = 0; x < kChunkSize; ++x) {
                            ++compared;
                            differ += chunk->Get(x, y, z) != f.Get(glm::ivec3(cx, cy, cz) * kChunkSize + glm::ivec3(x, y, z)) ? 1 : 0;
                        }
            }
    EXPECT_GT(stamped, 100u);
    EXPECT_EQ(differ, 0u) << "of " << compared << " voxels";
}

// A Vein and the bands of a Cavern read the rock they replace: the bench, which stamps each record alone, must still have
// the voxels that the whole plan stamps at once.
TEST(Bench, TheMinesFieldEqualsItsStampedPlan) {
    BenchTerrain flat;
    std::string error;
    ASSERT_TRUE(ParseBenchTerrain("flat", flat, error)) << error;
    BenchStructure s;
    s.kind = LandStructureKind::GoblinDungeon;
    BenchOptions options;
    options.threads = 2;
    options.checks = false;
    const BenchResult r = RunStructureBench(s, flat, options);
    ASSERT_EQ(r.error, "");
    const auto generator = CreateLandGenerator(r.map, r.land);
    const BenchField& f = *r.field;
    auto chunk = std::make_unique<Chunk>();
    std::vector<float> ground(size_t(kChunkSize) * kChunkSize);
    uint64_t differ = 0, pale = 0, ore = 0;
    for (int cz = f.chunkMin.z; cz < f.chunkMax.z; ++cz)
        for (int cx = f.chunkMin.x; cx < f.chunkMax.x; ++cx) {
            for (int z = 0; z < kChunkSize; ++z)
                for (int x = 0; x < kChunkSize; ++x)
                    ground[size_t(x + z * kChunkSize)] =
                        LandHeight(*r.map, r.land, (float(cx * kChunkSize + x) + 0.5f) * kVs, (float(cz * kChunkSize + z) + 0.5f) * kVs) / kVs;
            for (int cy = f.chunkMin.y; cy < f.chunkMax.y; ++cy) {
                if (!f.owner[size_t(f.ChunkIndex({cx, cy, cz}))]) continue;
                *chunk = Chunk{};
                const ChunkContent c = generator->Generate({cx, cy, cz}, *chunk);
                if (c.kind == ChunkKind::Uniform) std::memset(chunk->ids, c.uniformId, sizeof(chunk->ids));
                StampFort(r.plan, r.land.materials, kVs, {cx, cy, cz}, ground.data(), *chunk);
                for (int z = 0; z < kChunkSize; ++z)
                    for (int y = 0; y < kChunkSize; ++y)
                        for (int x = 0; x < kChunkSize; ++x) {
                            const uint8_t id = chunk->Get(x, y, z);
                            differ += id != f.Get(glm::ivec3(cx, cy, cz) * kChunkSize + glm::ivec3(x, y, z)) ? 1 : 0;
                            pale += id == Ids().tuff ? 1 : 0;
                            ore += id == Ids().crystal ? 1 : 0;
                        }
            }
        }
    EXPECT_EQ(differ, 0u);
    EXPECT_GT(pale, 10000u);
    EXPECT_GT(ore, 500u);
}

TEST(Bench, TheGeneratorServesTheField) {
    const BenchResult r = RunBench({Box({M - 1, G - 0.5f, M - 1}, {M + 1, G + 2, M + 1}, Ids().stone)});
    auto shared = std::make_shared<const BenchResult>(r);
    const auto generator = CreateBenchGenerator(shared);
    const BenchField& f = *r.field;
    auto chunk = std::make_unique<Chunk>();
    const glm::ivec3 inside(V(M) >> kChunkShift, V(G + 1) >> kChunkShift, V(M) >> kChunkShift);
    *chunk = Chunk{};
    ASSERT_EQ(generator->Generate(inside, *chunk).kind, ChunkKind::Dense);
    EXPECT_EQ(chunk->Get(V(M) & kChunkMask, V(G + 1) & kChunkMask, V(M) & kChunkMask), Ids().stone);
    EXPECT_EQ(generator->Generate(glm::ivec3(f.chunkMax.x + 2, inside.y, inside.z), *chunk).kind, ChunkKind::Empty);
    EXPECT_EQ(generator->Generate(glm::ivec3(inside.x, f.chunkMin.y - 1, inside.z), *chunk).kind, ChunkKind::Uniform);
    const ColumnClass c = generator->ClassifyColumn(inside.x, inside.z);
    EXPECT_EQ(c.emptyFrom, f.chunkMax.y);
}

TEST(Bench, FloatingFiresOnABoxInTheAir) {
    const uint8_t stone = Ids().stone;
    const BenchResult planted = RunBench({Box({M, G + 1, M}, {M + 1, G + 2, M + 1}, stone)});
    EXPECT_EQ(Count(planted, BenchCheck::Floating), 1u) << Lines(planted);
    const BenchResult grounded = RunBench({Box({M, G - 0.5f, M}, {M + 1, G + 2, M + 1}, stone)});
    EXPECT_EQ(Count(grounded, BenchCheck::Floating), 0u) << Lines(grounded);
}

TEST(Bench, SeamsFireOnAGapAnOverlapAndANearMiss) {
    const uint8_t stone = Ids().stone, planks = Ids().planks;
    // A box ending at 191.1 m and a beam starting there: the box ends on the voxel plane under it (191.0), the beam's
    // first voxel centre past it (191.1875): a voxel of air between.
    const BenchResult gap = RunBench({Box({M - 2, G - 0.5f, M - 1}, {M - 0.9f, G + 1, M}, stone), Beam({M - 0.9f, M - 0.5f}, {M + 1, M - 0.5f}, 0.5f, G - 0.5f, G + 1, stone)});
    EXPECT_TRUE(Has(gap, BenchCheck::Seam, "gap")) << Lines(gap);
    const BenchResult flush = RunBench({Box({M - 2, G - 0.5f, M - 1}, {M - 1, G + 1, M}, stone), Beam({M - 1, M - 0.5f}, {M + 1, M - 0.5f}, 0.5f, G - 0.5f, G + 1, stone)});
    EXPECT_EQ(Count(flush, BenchCheck::Seam), 0u) << Lines(flush);
    // The beam first: its last voxel's centre (191.0625) lies inside the box that butts it, which then writes over it.
    const BenchResult overlap = RunBench({Beam({M - 2, M - 0.5f}, {M - 0.9f, M - 0.5f}, 0.5f, G - 0.5f, G + 1, stone), Box({M - 0.9f, G - 0.5f, M - 1}, {M + 1, G + 1, M}, planks)});
    EXPECT_TRUE(Has(overlap, BenchCheck::Seam, "overlap")) << Lines(overlap);
    // A table: a top 1 voxel short of its legs.
    const BenchResult near = RunBench({Box({M - 2, G - 0.5f, M}, {M - 1.75f, G + 1, M + 0.5f}, stone), Box({M - 1.625f, G + 0.75f, M}, {M + 1, G + 1, M + 0.5f}, planks)});
    EXPECT_TRUE(Has(near, BenchCheck::Seam, "near miss")) << Lines(near);
}

TEST(Bench, BuriedFiresOnAFloorUnderTheGroundAndABlockedDoor) {
    const uint8_t stone = Ids().stone;
    const BenchResult floor = RunBench({Box({M - 1, G - 1, M - 1}, {M + 1, G - 0.75f, M + 1}, stone)});
    EXPECT_TRUE(Has(floor, BenchCheck::Buried, "floor under ground")) << Lines(floor);
    const BenchResult onGround = RunBench({Box({M - 1, G, M - 1}, {M + 1, G + 0.25f, M + 1}, stone)});
    EXPECT_EQ(Count(onGround, BenchCheck::Buried), 0u) << Lines(onGround);
    // A wall with a door the plan names but never cuts.
    FortOpening door;
    door.at = {M - 0.5f, M};
    door.across = {0.0f, 1.0f};
    door.half = 0.5f;
    door.depth = 0.5f;
    door.sill = G;
    door.head = G + 2.25f;
    const FortRecord wall = Box({M - 1, G - 0.5f, M - 2}, {M, G + 4, M + 2}, stone);
    const BenchResult blocked = RunBench({wall}, {door});
    EXPECT_TRUE(Has(blocked, BenchCheck::Buried, "opening blocked")) << Lines(blocked);
    const BenchResult cut = RunBench({wall, Box({M - 1, G, M - 0.5f}, {M, G + 2.25f, M + 0.5f}, 0)}, {door});
    EXPECT_EQ(Count(cut, BenchCheck::Buried), 0u) << Lines(cut);
}

TEST(Bench, BuriedFiresOnACurtainBankedByTheLand) {
    // A curtain run along x with its outer side to -z, and a rock crag 1.25 m out of its face: 4 m over the wall's foot
    // it banks the face (the owner's report of 2026-12-09: the hill ran onto Hollowkeep's wall); level with it, it does not.
    const uint8_t stone = Ids().stone;
    const auto run = [&](float rise) {
        FortRecord crag;
        crag.shape = FortShape::Crag;
        crag.part = FortPart::Site;
        crag.id = stone;
        crag.fill = stone;
        crag.hi = G + rise;
        for (const glm::vec2 c : {glm::vec2(M - 7, M - 9), glm::vec2(M + 7, M - 9), glm::vec2(M + 7, M - 2.5f), glm::vec2(M - 7, M - 2.5f)})
            crag.points.push_back(glm::vec3(c.x, c.y, 0.0f));
        crag.corners = 4;
        crag.min = glm::ivec3(V(M - 8), V(G - 2), V(M - 10));
        crag.max = glm::ivec3(V(M + 8), V(G + 6), V(M - 1));
        FortRecord wall;
        wall.shape = FortShape::Wall;
        wall.part = FortPart::Curtain;
        wall.a = {M - 6, M};
        wall.b = {M + 6, M};
        wall.half = 1.25f;
        wall.lo = wall.hi = G + 8.8f;
        wall.out = {0.0f, -1.0f};
        wall.flatA = wall.flatB = 1.5f;
        wall.min = glm::ivec3(V(M - 9), V(G - 3), V(M - 5));
        wall.max = glm::ivec3(V(M + 9), V(G + 12), V(M + 5));
        return RunBench({crag, wall});
    };
    const BenchResult banked = run(4.0f);
    EXPECT_TRUE(Has(banked, BenchCheck::Buried, "face banked")) << Lines(banked);
    const BenchResult level = run(0.0f);
    EXPECT_FALSE(Has(level, BenchCheck::Buried, "face banked")) << Lines(level);
}

TEST(Bench, BuriedFiresOnATerraceCutSheerIntoTheHill) {
    // castle-siege.md "The castle on its hill" 8: a castle terrace 3 m under the land, cut with sheer faces, is a box cut
    // into the hill ("hill cut sheer"); with banks of 1 in 1 on its edges the hill falls to it and nothing fires. Its
    // record reaches past its outline as far as the banks climb.
    const uint8_t stone = Ids().stone;
    const auto run = [&](float bank) {
        FortRecord crag;
        crag.shape = FortShape::Crag;
        crag.part = FortPart::Site;
        crag.trim = FortTrim_Ward;
        crag.id = stone;
        crag.fill = stone;
        crag.hi = G - 3.0f;
        for (const glm::vec2 c : {glm::vec2(M - 4, M - 4), glm::vec2(M + 4, M - 4), glm::vec2(M + 4, M + 4), glm::vec2(M - 4, M + 4)})
            crag.points.push_back(glm::vec3(c.x, c.y, bank));
        crag.corners = 4;
        crag.min = glm::ivec3(V(M - 9), V(G - 5), V(M - 9));
        crag.max = glm::ivec3(V(M + 9), V(G + 1), V(M + 9));
        return RunBench({crag});
    };
    const BenchResult sheer = run(0.0f);
    EXPECT_TRUE(Has(sheer, BenchCheck::Buried, "hill cut sheer")) << Lines(sheer);
    const BenchResult banked = run(1.0f);
    EXPECT_FALSE(Has(banked, BenchCheck::Buried, "hill cut sheer")) << Lines(banked);
}

TEST(Bench, UnsupportedFiresOnABeamEndInTheAir) {
    const uint8_t stone = Ids().stone, planks = Ids().planks;
    const FortRecord post = Box({M - 1, G - 0.5f, M - 0.25f}, {M - 0.5f, G + 2, M + 0.25f}, stone);
    const FortRecord beam = Beam({M - 0.5f, M}, {M + 2, M}, 0.25f, G + 1.5f, G + 1.75f, planks);
    const BenchResult cantilever = RunBench({post, beam});
    EXPECT_TRUE(Has(cantilever, BenchCheck::Unsupported, "beam end")) << Lines(cantilever);
    const BenchResult carried = RunBench({post, beam, Box({M + 2, G - 0.5f, M - 0.25f}, {M + 2.5f, G + 2, M + 0.25f}, stone)});
    EXPECT_EQ(Count(carried, BenchCheck::Unsupported), 0u) << Lines(carried);
}

TEST(Bench, StepsFireOnASillAboveTheGround) {
    const uint8_t stone = Ids().stone;
    const auto door = [](float sill) {
        FortOpening d;
        d.at = {M - 0.5f, M};
        d.across = {0.0f, 1.0f};
        d.half = 0.5f;
        d.depth = 0.5f;
        d.sill = sill;
        d.head = sill + 2.25f;
        return d;
    };
    const FortRecord wall = Box({M - 1, G - 0.5f, M - 2}, {M, G + 5, M + 2}, stone);
    const BenchResult high = RunBench({wall, Box({M - 1, G + 1, M - 0.5f}, {M, G + 3.25f, M + 0.5f}, 0)}, {door(G + 1)});
    EXPECT_TRUE(Has(high, BenchCheck::Step, "sill over floor")) << Lines(high);
    const BenchResult level = RunBench({wall, Box({M - 1, G, M - 0.5f}, {M, G + 2.25f, M + 0.5f}, 0)}, {door(G)});
    EXPECT_EQ(Count(level, BenchCheck::Step), 0u) << Lines(level);
}

TEST(Bench, MisalignedFiresOnTwinsOfTwoWidthsAndOffCentreJambs) {
    const uint8_t stone = Ids().stone;
    // Two posts of 0.3 m on one line: [190.0, 190.3] covers 2 voxels, [190.7, 191.0] covers 3.
    const BenchResult twins = RunBench({Box({M, G - 0.5f, M - 2}, {M + 0.3f, G + 2, M - 1.7f}, stone), Box({M, G - 0.5f, M - 1.3f}, {M + 0.3f, G + 2, M - 1}, stone)});
    EXPECT_TRUE(Has(twins, BenchCheck::Misaligned, "twins differ")) << Lines(twins);
    const BenchResult even = RunBench({Box({M, G - 0.5f, M - 2}, {M + 0.25f, G + 2, M - 1.75f}, stone), Box({M, G - 0.5f, M - 1}, {M + 0.25f, G + 2, M - 0.75f}, stone)});
    EXPECT_EQ(Count(even, BenchCheck::Misaligned), 0u) << Lines(even);
    // A door cut 0.25 m wider on one side than the opening the plan names.
    FortOpening door;
    door.at = {M - 0.5f, M};
    door.across = {0.0f, 1.0f};
    door.half = 0.5f;
    door.depth = 0.5f;
    door.sill = G;
    door.head = G + 2.25f;
    const FortRecord wall = Box({M - 1, G - 0.5f, M - 2}, {M, G + 4, M + 2}, stone);
    const BenchResult offCentre = RunBench({wall, Box({M - 1, G, M - 0.5f}, {M, G + 2.25f, M + 0.75f}, 0)}, {door});
    EXPECT_TRUE(Has(offCentre, BenchCheck::Misaligned, "jambs")) << Lines(offCentre);
    const BenchResult centred = RunBench({wall, Box({M - 1, G, M - 0.5f}, {M, G + 2.25f, M + 0.5f}, 0)}, {door});
    EXPECT_EQ(Count(centred, BenchCheck::Misaligned), 0u) << Lines(centred);
}

TEST(Bench, EveryStructureTypeRunsOnEveryPresetUnderASecond) {
    for (int k = 0; k < kLandStructureKinds; ++k)
        for (const BenchTerrain& t : BenchPresetTerrains()) {
            BenchStructure s;
            s.kind = LandStructureKind(k);
            BenchOptions options;
            options.threads = 2;
            const BenchResult r = RunStructureBench(s, t, options);
            ASSERT_EQ(r.error, "") << r.name;
            // The mine reaches over 120 m and 3 levels, the flooded cave over 170 m, and the maze under the mine is a block of
            // rock 45 m wide: they stamp the most chunks of all.
            EXPECT_LT(r.seconds, s.kind == LandStructureKind::GoblinDungeon || s.kind == LandStructureKind::FloodedCave || s.kind == LandStructureKind::MineMaze ? 3.0 : 1.0) << r.name;
            EXPECT_GT(r.denseChunks, 0u) << r.name;
        }
}

// The reach check: a walk from the plan's start must come to every walk target; a pen with no way in fails, the same pen
// with a door in its wall passes.
TEST(Bench, ReachFiresOnARoomBehindAWallAndPassesThroughADoor) {
    const uint8_t stone = Ids().stone;
    const auto run = [&](bool door) {
        auto plan = std::make_shared<FortPlan>();
        const float top = G + 3.0f;
        plan->records.push_back(Box({M + 7.5f, G - 0.5f, M - 2}, {M + 8, top, M + 2}, stone));
        plan->records.push_back(Box({M + 4.5f, G - 0.5f, M - 2}, {M + 7.5f, top, M - 1.5f}, stone));
        plan->records.push_back(Box({M + 4.5f, G - 0.5f, M + 1.5f}, {M + 7.5f, top, M + 2}, stone));
        if (door) {
            plan->records.push_back(Box({M + 4, G - 0.5f, M - 2}, {M + 4.5f, top, M - 0.75f}, stone));
            plan->records.push_back(Box({M + 4, G - 0.5f, M + 0.75f}, {M + 4.5f, top, M + 2}, stone));
        } else {
            plan->records.push_back(Box({M + 4, G - 0.5f, M - 2}, {M + 4.5f, top, M + 2}, stone));
        }
        plan->keep = {M, M};
        plan->walkFrom = {M - 6, G, M};
        plan->walkTargets = {{M + 6, G, M}};
        BenchStructure s;
        s.custom = plan;
        BenchOptions options;
        options.threads = 2;
        BenchResult r = RunStructureBench(s, BenchTerrain{}, options);
        EXPECT_EQ(r.error, "");
        return r;
    };
    const BenchResult closed = run(false);
    EXPECT_TRUE(Has(closed, BenchCheck::Reach, "room")) << Lines(closed);
    const BenchResult open = run(true);
    EXPECT_EQ(Count(open, BenchCheck::Reach), 0u) << Lines(open);
}

namespace {
    BenchResult MineOn(const char* terrain) {
        BenchTerrain t;
        std::string error;
        EXPECT_TRUE(ParseBenchTerrain(terrain, t, error)) << error;
        BenchStructure s;
        s.kind = LandStructureKind::GoblinDungeon;
        BenchOptions options;
        options.threads = 2;
        return RunStructureBench(s, t, options);
    }

    const FortRoom& Place(const FortPlan& plan, std::string_view name) {
        for (const FortRoom& r : plan.rooms)
            if (name == r.name) return r;
        ADD_FAILURE() << "no place " << name;
        return plan.rooms.front();
    }

    glm::vec3 FloorMiddle(const FortRoom& r) { return {0.5f * (r.box.min.x + r.box.max.x), r.floor, 0.5f * (r.box.min.z + r.box.max.z)}; }
}

// goblin-mines.md "The plan": dug under a preset, the mine's ramp reaches the yard and the reach check walks from it to every
// hall, both ends of each ramp, every deck and the back stair, with no defect.
TEST(Bench, TheGoblinDungeonReachesEveryRoomUnderAPreset) {
    for (const char* name : {"flat", "slope:30:north"}) {
        BenchTerrain t;
        std::string error;
        ASSERT_TRUE(ParseBenchTerrain(name, t, error)) << error;
        BenchStructure s;
        s.kind = LandStructureKind::GoblinDungeon;
        BenchOptions options;
        options.threads = 2;
        const BenchResult r = RunStructureBench(s, t, options);
        ASSERT_EQ(r.error, "") << name;
        EXPECT_EQ(r.defects.size(), 0u) << Lines(r);
    }
}

// goblin-mines.md "The level design" 3: each fight place is still reached with any one of its mouths shut (the box solid),
// the back stair's planks broken as a blast breaks them. The stair is a way out: its gallery ends in a drop onto the rock
// ramp, so the check stacks steps there.
TEST(LandStructures, TheMineHasTwoWaysToEveryFight) {
    const BenchResult mine = MineOn("flat");
    ASSERT_EQ(mine.error, "");
    const FortPlan& plan = mine.plan;
    const glm::vec2 c = mine.middle;   // turn 0: u is x, v is z
    const float F = Place(plan, "shift").floor;
    const auto box = [&](float u0, float v0, float u1, float v1, float y0, float y1) {
        return FortBox{{c.x + u0, F + y0, c.y + v0}, {c.x + u1, F + y1, c.y + v1}};
    };
    const FortBox planks = box(42.75f, 12.0f, 43.5f, 14.5f, 0.0f, 2.75f);
    const std::vector<FortBox> steps = {box(20, 11, 21, 12, -3, -0.5f), box(20, 10, 21, 11, -3, -1), box(20, 9, 21, 10, -3, -1.5f)};
    struct Mouth {
        const char* place;
        const char* name;
        FortBox box;
    };
    const std::vector<Mouth> mouths = {
        {"bunks", "from the shift hall", box(-2, 6.5f, 2, 7.5f, 0, 3.25f)},     {"bunks", "from the ledge", box(7, 9, 8, 12, 0, 3)},
        {"store", "from the shift hall", box(-2, -7.5f, 2, -6.5f, 0, 3.25f)},   {"store", "from the ledge", box(7, -12, 8, -9, 0, 3)},
        {"dig", "the shift hall's far side", box(10, -4, 11, 4, 0, 5)},         {"dig", "the rock ramp", box(24, 9, 25, 13, -8.5f, 4)},
        {"dig", "the scaffold", box(15, -12, 28, -8.5f, -8, 1)},                {"gallery", "under the ramp", box(20, 13, 24, 14, -8, -5)},
        {"gallery", "past the ramp's foot", box(36, 13, 40, 14, -8, -4.5f)},    {"smelter", "the first mouth", box(28.5f, -15, 32.5f, -14, -8, -4)},
        {"smelter", "the second mouth", box(36.5f, -15, 40.5f, -14, -8, -4)},   {"lode", "the low drift", box(43, -1.25f, 44, 1.25f, -8, -5)},
        {"lode", "the back stair", box(51, 4, 52, 6, -12, -9)},
    };
    auto custom = std::make_shared<FortPlan>(plan);
    custom->walkTargets.clear();
    for (const Mouth& m : mouths) {
        FortRoute r;
        r.name = m.name;
        r.open = {planks};
        r.build = {m.box};
        if (std::string_view(m.place) == "lode") r.build.insert(r.build.end(), steps.begin(), steps.end());
        r.from = plan.walkFrom;
        r.to = FloorMiddle(Place(plan, m.place));
        if (std::string_view(m.place) == "gallery") r.to = {c.x + 28, F - 8, c.y + 23};
        custom->routes.push_back(r);
    }
    // Both ways to the Lode shut: the check itself must fail then.
    FortRoute shut = custom->routes.back();
    shut.name = "planted: both ways shut";
    shut.build.push_back(mouths[mouths.size() - 2].box);
    custom->routes.push_back(shut);
    BenchStructure s;
    s.custom = custom;
    BenchOptions options;
    options.threads = 2;
    const BenchResult r = RunStructureBench(s, BenchTerrain{}, options);
    ASSERT_EQ(r.error, "");
    EXPECT_EQ(Count(r, BenchCheck::Route), 1u) << Lines(r);
    EXPECT_TRUE(Has(r, BenchCheck::Route, "planted: both ways shut")) << Lines(r);
}

// goblin-mines.md "The plan": the chief's capsule (1.65 x 0.53 m, sim::GoblinRules' step of 0.6 m) walks from its home to the
// corners of the Mother Lode and up the low drift to the Great Dig.
TEST(Bench, TheChiefWalksTheWholeMotherLodeAndTheLowDrift) {
    const BenchResult mine = MineOn("flat");
    ASSERT_EQ(mine.error, "");
    const BenchField& field = *mine.field;
    const float L = Place(mine.plan, "lode").floor;
    const glm::ivec3 origin(V(mine.middle.x), V(L), V(mine.middle.y));
    const auto solid = [&](int x, int y, int z) { return field.Get(origin + glm::ivec3(x, y, z)) != 0; };
    constexpr int kRadius = 4, kTall = 14, kClimb = 4, kStride = 2;   // voxels: 0.53 m, 1.65 m, 0.6 m less a part
    constexpr int kU0 = 38 * 8, kU1 = 80 * 8, kV = 11 * 8, kYs = 60;
    // The height the capsule stands at over column (x, z) near `y`: the highest top under its disc, with air over it.
    const auto stand = [&](int x, int z, int y) {
        int top = INT32_MIN;
        for (int dz = -kRadius; dz <= kRadius; ++dz)
            for (int dx = -kRadius; dx <= kRadius; ++dx) {
                if (dx * dx + dz * dz > kRadius * kRadius + 2) continue;
                int t = y + kClimb;
                if (solid(x + dx, t, z + dz)) return INT32_MIN;
                while (t > y - 9 && !solid(x + dx, t - 1, z + dz)) --t;
                top = std::max(top, t);
            }
        for (int dz = -kRadius; dz <= kRadius; ++dz)
            for (int dx = -kRadius; dx <= kRadius; ++dx) {
                if (dx * dx + dz * dz > kRadius * kRadius + 2) continue;
                for (int t = top; t < top + kTall; ++t)
                    if (solid(x + dx, t, z + dz)) return INT32_MIN;
            }
        return top;
    };
    std::set<std::array<int, 3>> seen;
    std::vector<glm::ivec3> queue = {{71 * 8, 0, 0}};
    seen.insert({71 * 8, 0, 0});
    for (size_t q = 0; q < queue.size(); ++q) {
        const glm::ivec3 p = queue[q];
        for (const glm::ivec2 d : {glm::ivec2(kStride, 0), glm::ivec2(-kStride, 0), glm::ivec2(0, kStride), glm::ivec2(0, -kStride)}) {
            const int x = p.x + d.x, z = p.z + d.y;
            if (x < kU0 || x > kU1 || z < -kV || z > kV) continue;
            const int y = stand(x, z, p.y);
            if (y == INT32_MIN || std::abs(y) > kYs || !seen.insert({x, y, z}).second) continue;
            queue.push_back({x, y, z});
        }
    }
    const auto reached = [&](float u, float v, float h) {
        for (const glm::ivec3& p : queue)
            if (std::abs(p.x - int(u * 8)) <= 8 && std::abs(p.z - int(v * 8)) <= 8 && std::abs(p.y - int(h * 8)) <= 4) return true;
        return false;
    };
    EXPECT_TRUE(reached(55.5f, -9.0f, 0.0f)) << "the near corner";
    EXPECT_TRUE(reached(55.5f, 9.0f, 0.0f));
    EXPECT_TRUE(reached(78.0f, 9.5f, 0.0f)) << "the far corner";
    EXPECT_TRUE(reached(72.0f, -9.5f, 0.0f)) << "past the scaffold";
    EXPECT_TRUE(reached(50.0f, 0.0f, 2.0f)) << "in the low drift";
    EXPECT_TRUE(reached(40.0f, 0.0f, 4.0f)) << "on the Great Dig's floor";
}

// The siege checks (castle-siege.md "Static checks first (the structure bench)"), each with a planted fault: a pen whose
// door is shut keeps the camp out and an open door lets it in (sealed); a route through a wall opens only with its breach
// (route); a defence point fires when its time is too short for the walk (interior).
TEST(Bench, TheSiegeChecksFireOnAnOpenGateABlockedRouteAndAFarDefence) {
    const uint8_t stone = Ids().stone;
    const float top = G + 3.0f;
    const auto pen = [&](bool door) {
        auto plan = std::make_shared<FortPlan>();
        plan->records.push_back(Box({M + 7.5f, G - 0.5f, M - 2}, {M + 8, top, M + 2}, stone));
        plan->records.push_back(Box({M + 4.5f, G - 0.5f, M - 2}, {M + 7.5f, top, M - 1.5f}, stone));
        plan->records.push_back(Box({M + 4.5f, G - 0.5f, M + 1.5f}, {M + 7.5f, top, M + 2}, stone));
        plan->records.push_back(Box({M + 4, G - 0.5f, M - 2}, {M + 4.5f, top, M - 0.75f}, stone));
        plan->records.push_back(Box({M + 4, G - 0.5f, M + 0.75f}, {M + 4.5f, top, M + 2}, stone));
        if (!door) plan->records.push_back(Box({M + 4, G - 0.5f, M - 0.75f}, {M + 4.5f, top, M + 0.75f}, stone));
        plan->keep = {M, M};
        plan->camp = {M - 6, G, M};
        plan->walkFrom = {M + 6, G, M};
        return plan;
    };
    const auto run = [&](std::shared_ptr<FortPlan> plan) {
        BenchStructure s;
        s.custom = plan;
        BenchOptions options;
        options.threads = 2;
        BenchResult r = RunStructureBench(s, BenchTerrain{}, options);
        EXPECT_EQ(r.error, "");
        return r;
    };
    // Sealed: the door shut by its gate's box, then left open.
    {
        auto plan = pen(true);
        plan->wards = {{M + 6, G, M}};
        plan->closed = {{{M + 4, G, M - 0.75f}, {M + 4.5f, G + 3, M + 0.75f}}};
        const BenchResult shut = run(plan);
        EXPECT_EQ(Count(shut, BenchCheck::Sealed), 0u) << Lines(shut);
        plan->closed.clear();
        const BenchResult open = run(plan);
        EXPECT_TRUE(Has(open, BenchCheck::Sealed, "ward reached")) << Lines(open);
    }
    // Sealed from the land: the camp is walled in, so its walk reaches nothing, but the pen's back wall is gone; a point
    // on the land behind the pen walks in (the castle's summit side, 2026-12-02), and without it the check passes.
    {
        auto plan = pen(true);
        plan->records.erase(plan->records.begin());   // the back wall at M + 8
        for (const float dz : {-3.0f, 3.0f}) plan->records.push_back(Box({M - 9, G - 0.5f, M + dz - 0.25f}, {M - 3, top, M + dz + 0.25f}, stone));
        for (const float dx : {-9.0f, -3.0f}) plan->records.push_back(Box({M + dx - 0.25f, G - 0.5f, M - 3}, {M + dx + 0.25f, top, M + 3}, stone));
        plan->wards = {{M + 6, G, M}};
        plan->closed = {{{M + 4, G, M - 0.75f}, {M + 4.5f, G + 3, M + 0.75f}}};
        const BenchResult camp = run(plan);
        EXPECT_EQ(Count(camp, BenchCheck::Sealed), 0u) << Lines(camp);
        plan->outside = {{M + 11, 0.0f, M}};
        const BenchResult land = run(plan);
        EXPECT_TRUE(Has(land, BenchCheck::Sealed, "ward reached from the land")) << Lines(land);
    }
    // Route: a pen with no door opens only through its breach.
    {
        auto plan = pen(false);
        FortRoute r;
        r.name = "breach";
        r.from = {M - 6, G, M};
        r.to = {M + 6, G, M};
        plan->routes = {r};
        const BenchResult blocked = run(plan);
        EXPECT_TRUE(Has(blocked, BenchCheck::Route, "breach")) << Lines(blocked);
        plan->routes[0].open = {{{M + 4, G, M - 0.75f}, {M + 4.5f, G + 3, M + 0.75f}}};
        const BenchResult breached = run(plan);
        EXPECT_EQ(Count(breached, BenchCheck::Route), 0u) << Lines(breached);
    }
    // Interior: from inside the pen out through its door to a point 12 m away: 3 s is enough, 0.5 s is not.
    {
        auto plan = pen(true);
        plan->defences = {{"gate", {M - 6, G, M}, 3.0f}};
        const BenchResult near = run(plan);
        EXPECT_EQ(Count(near, BenchCheck::Interior), 0u) << Lines(near);
        plan->defences[0].seconds = 0.5f;
        const BenchResult far = run(plan);
        EXPECT_TRUE(Has(far, BenchCheck::Interior, "gate")) << Lines(far);
    }
}

// settlements.md "The village ring": the bench's arc has a road gate and a breach; the walk from inside reaches both and
// the ground outside, with no defect.
TEST(Bench, TheVillageRingIsWalkedThroughItsGateAndItsBreach) {
    for (const char* name : {"flat", "slope:20:east"}) {
        BenchTerrain t;
        std::string error;
        ASSERT_TRUE(ParseBenchTerrain(name, t, error)) << error;
        BenchStructure s;
        s.kind = LandStructureKind::VillageWall;
        BenchOptions options;
        options.threads = 2;
        const BenchResult r = RunStructureBench(s, t, options);
        ASSERT_EQ(r.error, "") << name;
        EXPECT_EQ(r.defects.size(), 0u) << Lines(r);
    }
}

// The footing check (land.md "Foundations"): a floor over air fails, the same floor on a fill passes; a floor dug more than
// the cut under the ground fails, one at the ground passes.
TEST(Bench, FootingsFireOnAFloorOverAirAndAFloorDugIn) {
    const uint8_t stone = Ids().stone, planks = Ids().planks;
    const auto footing = [](float floor) {
        FortFooting f;
        f.min = {M - 2, M - 2};
        f.max = {M + 2, M + 2};
        f.floor = floor;
        return f;
    };
    // Walls round a plank floor 1 m over the ground, from 0.5 m under it.
    std::vector<FortRecord> house;
    house.push_back(Box({M - 2, G - 0.5f, M - 2}, {M + 2, G + 3, M - 1.5f}, stone));
    house.push_back(Box({M - 2, G - 0.5f, M + 1.5f}, {M + 2, G + 3, M + 2}, stone));
    house.push_back(Box({M - 2, G - 0.5f, M - 1.5f}, {M - 1.5f, G + 3, M + 1.5f}, stone));
    house.push_back(Box({M + 1.5f, G - 0.5f, M - 1.5f}, {M + 2, G + 3, M + 1.5f}, stone));
    house.push_back(Box({M - 1.5f, G + 0.75f, M - 1.5f}, {M + 1.5f, G + 1, M + 1.5f}, planks));
    const BenchResult air = RunBench(house, {}, {footing(G + 1)});
    EXPECT_TRUE(Has(air, BenchCheck::Footing, "floor over air")) << Lines(air);
    ASSERT_EQ(air.footings.size(), 1u);
    EXPECT_NEAR(air.footings[0].gap, 0.75f, 0.01f);
    std::vector<FortRecord> filled = house;
    filled.push_back(Box({M - 1.5f, G - 0.5f, M - 1.5f}, {M + 1.5f, G + 0.75f, M + 1.5f}, Ids().dirt));
    const BenchResult fill = RunBench(filled, {}, {footing(G + 1)});
    EXPECT_EQ(Count(fill, BenchCheck::Footing), 0u) << Lines(fill);
    EXPECT_NEAR(fill.footings[0].raised, 1.0f, 0.01f);
    // A floor 1.5 m under the flat ground, its pit cut: dug in; the same floor at the ground is not.
    const BenchResult dug = RunBench({Box({M - 2, G - 1.5f, M - 2}, {M + 2, G + 1, M + 2}, 0)}, {}, {footing(G - 1.5f)});
    EXPECT_TRUE(Has(dug, BenchCheck::Footing, "dug in")) << Lines(dug);
    EXPECT_NEAR(dug.footings[0].dugIn, 1.5f, 0.01f);
    const BenchResult level = RunBench({Box({M - 2, G - 0.25f, M - 2}, {M + 2, G, M + 2}, planks)}, {}, {footing(G)});
    EXPECT_EQ(Count(level, BenchCheck::Footing), 0u) << Lines(level);
}

// Every kind with a floor stands on its footing on every preset (land.md "Foundations"): no floor over air, none dug in
// past the cut, no door buried or high over the ground, nothing floating; on the steepest slope the house stands on a
// platform raised over the lowest ground.
TEST(Bench, EveryFlooredKindStandsOnItsFootingOnEveryPreset) {
    using K = LandStructureKind;
    const K kinds[] = {K::Farmstead, K::BurnedRow, K::TowerStump, K::RuinedHall, K::ShepherdHut, K::House,
                       K::Longhouse, K::Smithy, K::Market, K::Barn, K::Chapel};
    float highest = 0.0f;
    for (const K kind : kinds)
        for (const BenchTerrain& t : BenchPresetTerrains()) {
            BenchStructure s;
            s.kind = kind;
            BenchOptions options;
            options.threads = 2;
            const BenchResult r = RunStructureBench(s, t, options);
            ASSERT_EQ(r.error, "") << r.name;
            ASSERT_FALSE(r.footings.empty()) << r.name;
            for (const BenchCheck c : {BenchCheck::Footing, BenchCheck::Buried, BenchCheck::Step, BenchCheck::Floating})
                EXPECT_EQ(Count(r, c), 0u) << Lines(r);
            if (kind == K::House) highest = std::max(highest, r.footings[0].raised);
        }
    EXPECT_GT(highest, 0.75f);
}

// structures.md "The tally shrine": a sight line fires when more than 2 m of solid stand between the door and a glyph,
// and not through a thin screen; a core fires on a voxel that is not bedrock.
TEST(Bench, SightLinesFireOnAHiddenGlyphAndCoresOnStone) {
    const uint8_t stone = Ids().stone, bedrock = Ids().bedrock;
    const auto run = [&](float thick, uint8_t coreId) {
        auto plan = std::make_shared<FortPlan>();
        plan->records.push_back(Box({M - 0.5f * thick, G, M - 2}, {M + 0.5f * thick, G + 3, M + 2}, stone));
        plan->records.push_back(Box({M + 4, G, M - 1}, {M + 5, G + 2, M + 1}, coreId));
        plan->keep = {M, M};
        plan->sights.push_back({{M - 4, G + 1.6f, M}, {M + 4, G + 1.5f, M}, "niche"});
        plan->cores.push_back({{M + 4, G, M - 1}, {M + 5, G + 2, M + 1}});
        BenchStructure s;
        s.custom = plan;
        BenchOptions options;
        options.threads = 2;
        BenchResult r = RunStructureBench(s, BenchTerrain{}, options);
        EXPECT_EQ(r.error, "");
        return r;
    };
    const BenchResult hidden = run(2.5f, stone);
    EXPECT_TRUE(Has(hidden, BenchCheck::Sight, "niche")) << Lines(hidden);
    EXPECT_TRUE(Has(hidden, BenchCheck::Core, "not bedrock")) << Lines(hidden);
    const BenchResult seen = run(0.25f, bedrock);
    EXPECT_EQ(Count(seen, BenchCheck::Sight), 0u) << Lines(seen);
    EXPECT_EQ(Count(seen, BenchCheck::Core), 0u) << Lines(seen);
}

// structures.md "The tally shrine": each of the 3 layouts on every preset (at turns 0-3 in turn) stands on its footing and has no
// defect: its niches and its vault are reached from outside, every glyph is seen from the door, every core is bedrock.
TEST(Bench, TheTallyShrineHasNoDefectOnEveryPreset) {
    std::vector<uint32_t> seeds;
    std::vector<size_t> layouts;   // told apart by their core count: the niches and 2
    for (uint32_t seed = 1; seed < 64 && seeds.size() < 3; ++seed) {
        BenchStructure s;
        s.kind = LandStructureKind::TallyShrine;
        s.seed = seed;
        BenchOptions options;
        options.threads = 2;
        options.checks = false;
        const BenchResult r = RunStructureBench(s, BenchTerrain{}, options);
        ASSERT_EQ(r.error, "");
        if (std::find(layouts.begin(), layouts.end(), r.plan.cores.size()) != layouts.end()) continue;
        layouts.push_back(r.plan.cores.size());
        seeds.push_back(seed);
    }
    ASSERT_EQ(seeds.size(), 3u);
    // Each preset at one turn, the turn going round from preset to preset: every turn on every layout, 63 runs.
    const std::vector<BenchTerrain> presets = BenchPresetTerrains();
    for (size_t l = 0; l < seeds.size(); ++l)
        for (size_t p = 0; p < presets.size(); ++p) {
            BenchStructure s;
            s.kind = LandStructureKind::TallyShrine;
            s.seed = seeds[l];
            s.turn = int((p + l) % 4);
            BenchOptions options;
            options.threads = 2;
            const BenchResult r = RunStructureBench(s, presets[p], options);
            ASSERT_EQ(r.error, "") << r.name;
            EXPECT_EQ(r.defects.size(), 0u) << Lines(r);
            EXPECT_FALSE(r.plan.sights.empty()) << r.name;
            EXPECT_EQ(r.plan.walkTargets.size() + 0u, r.plan.cores.size()) << r.name;   // the niches, the vault door and the vault
        }
}

// structures.md "The ruin's cellar": it has no defect on every preset, at the first turn that the planner takes (a stair
// that climbs with the hill is too long for it).
TEST(Bench, TheRuinCellarHasNoDefectOnEveryPreset) {
    const std::vector<BenchTerrain> presets = BenchPresetTerrains();
    for (size_t p = 0; p < presets.size(); ++p) {
        BenchStructure s;
        s.kind = LandStructureKind::RuinCellar;
        BenchOptions options;
        options.threads = 2;
        bool taken = false;
        for (int t = 0; t < 4 && !taken; ++t) {
            s.turn = int(p + size_t(t)) % 4;
            const BenchResult r = RunStructureBench(s, presets[p], options);
            ASSERT_EQ(r.error, "") << r.name;
            ASSERT_FALSE(r.plan.walkTargets.empty()) << r.name;
            if (r.plan.walkFrom.y - r.plan.walkTargets.front().y > kCellarStair) continue;
            taken = true;
            EXPECT_EQ(r.defects.size(), 0u) << Lines(r);
            EXPECT_EQ(r.plan.cores.size(), 4u) << r.name;
        }
        EXPECT_TRUE(taken) << "preset " << p;
    }
}

// ---- The maze under the goblin mine (goblin-mines.md "The maze") ------------------------------------------------------

namespace {
    /// The places a player reaches on foot from `from` (0.25 m steps, 1.75 m of head room, any drop), with `shut` made solid.
    class MazeWalk {
    public:
        MazeWalk(const BenchResult& r, const glm::vec3& from, const std::vector<TowerBox>& shut)
            : MazeWalk([field = r.field](const glm::ivec3& v) { return field->Get(v); }, r.land.voxelSize, from, shut) {}
        MazeWalk(std::function<uint8_t(const glm::ivec3&)> get, float voxelSize, const glm::vec3& from, const std::vector<TowerBox>& shut)
            : m_Get(std::move(get)), m_Vs(voxelSize), m_Shut(shut) {
            const glm::ivec3 start = V(from + glm::vec3(0.0f, 0.5f * m_Vs, 0.0f));
            if (!Stand(start)) return;
            std::vector<glm::ivec3> queue = {start};
            m_Seen.insert(Key(start));
            for (size_t n = 0; n < queue.size(); ++n)
                for (const glm::ivec3 side : {glm::ivec3(1, 0, 0), glm::ivec3(-1, 0, 0), glm::ivec3(0, 0, 1), glm::ivec3(0, 0, -1)})
                    for (int up = 2; up >= -24; --up) {
                        const glm::ivec3 v = queue[n] + side + glm::ivec3(0, up, 0);
                        if (!Stand(v)) continue;
                        if (m_Seen.insert(Key(v)).second) queue.push_back(v);
                        break;
                    }
        }
        bool Reaches(const glm::vec3& p) const {
            const glm::ivec3 v = V(p + glm::vec3(0.0f, 0.5f * m_Vs, 0.0f));
            for (int z = -2; z <= 2; ++z)
                for (int x = -2; x <= 2; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (m_Seen.contains(Key(v + glm::ivec3(x, y, z)))) return true;
            return false;
        }
        size_t Places() const { return m_Seen.size(); }

    private:
        glm::ivec3 V(const glm::vec3& p) const { return glm::ivec3(glm::floor(p / m_Vs)); }
        static int64_t Key(const glm::ivec3& v) { return (int64_t(v.x + 100000) << 40) | (int64_t(v.z + 100000) << 16) | int64_t(v.y + 1000); }
        bool Solid(const glm::ivec3& v) const {
            const glm::vec3 p = (glm::vec3(v) + 0.5f) * m_Vs;
            for (const TowerBox& b : m_Shut)
                if (glm::all(glm::greaterThan(p, b.min)) && glm::all(glm::lessThan(p, b.max))) return true;
            return m_Get(v) != 0;
        }
        /// A player 0.5 m wide stands with its feet at `v`.
        bool Stand(const glm::ivec3& v) const {
            if (!Solid(v - glm::ivec3(0, 1, 0))) return false;
            for (int y = 0; y < 14; ++y)
                for (int z = -1; z <= 1; ++z)
                    for (int x = -1; x <= 1; ++x)
                        if (Solid(v + glm::ivec3(x, y + (x != 0 || z != 0 ? 2 : 0), z))) return false;
            return true;
        }
        std::function<uint8_t(const glm::ivec3&)> m_Get;
        float m_Vs;
        std::vector<TowerBox> m_Shut;
        std::set<int64_t> m_Seen;
    };
}

TEST(Bench, TheMineMazeHasNoDefectOnEveryPreset) {
    const std::vector<BenchTerrain> presets = BenchPresetTerrains();
    for (size_t p = 0; p < presets.size(); ++p) {
        BenchStructure s;
        s.kind = LandStructureKind::MineMaze;
        s.seed = uint32_t(p + 1);
        s.turn = int(p % 4);
        BenchOptions options;
        options.threads = 2;
        const BenchResult r = RunStructureBench(s, presets[p], options);
        ASSERT_EQ(r.error, "") << r.name;
        EXPECT_EQ(r.defects.size(), 0u) << Lines(r);
        EXPECT_EQ(r.plan.walkTargets.size(), 41u) << r.name << ": every cell and every room";
        EXPECT_EQ(r.plan.cores.size(), 6u) << r.name;
    }
}

// The goal needs each of its locks: with one seal's door shut no walk from the shaft reaches the vault, and from the head of
// the way out only the seal in the vault's back stands before it.
TEST(Bench, TheMineMazeNeedsEachLock) {
    for (uint32_t seed = 1; seed <= 8; ++seed) {
        BenchStructure s;
        s.kind = LandStructureKind::MineMaze;
        s.seed = seed;
        s.turn = int(seed % 4);
        BenchOptions options;
        options.threads = 2;
        options.checks = false;
        const BenchResult r = RunStructureBench(s, BenchTerrain{}, options);
        ASSERT_EQ(r.error, "") << r.name;
        const LandStructureSite site = PlanLandStructureAt(*r.map, r.land, s.kind, r.middle, s.turn, vortex::Hash32(seed * 0x9e3779b9u + 0x62656e63u));
        const MineMaze maze = MineMazeOf(site);
        ASSERT_TRUE(maze.placed);
        const glm::vec3 vault(0.5f * (maze.vault.min.x + maze.vault.max.x), maze.vault.min.y, 0.5f * (maze.vault.min.z + maze.vault.max.z));
        EXPECT_TRUE(MazeWalk(r, maze.entrance, {}).Reaches(vault)) << r.name;
        EXPECT_TRUE(MazeWalk(r, maze.entrance, {maze.back}).Reaches(vault)) << r.name;
        EXPECT_TRUE(MazeWalk(r, maze.exit, {}).Reaches(vault)) << r.name;
        for (size_t k = 0; k < maze.locks.size(); ++k) {
            const MazeWalk walk(r, maze.entrance, {maze.locks[k].door});
            EXPECT_GT(walk.Places(), 1000u) << r.name;
            EXPECT_TRUE(walk.Reaches(maze.locks[k].approach)) << r.name << " lock " << k << ": its room is before its door";
            EXPECT_FALSE(walk.Reaches(vault)) << r.name << " lock " << k;
        }
        const MazeWalk back(r, maze.exit, {maze.back});
        EXPECT_GT(back.Places(), 1000u) << r.name;
        EXPECT_FALSE(back.Reaches(vault)) << r.name;
    }
}

// The layout is a function of its hash: each district is joined, has one loop at most, and no open side leads out of it.
TEST(MineMazePlan, EveryHashGivesWholeDistrictsAndAWayThroughEach) {
    std::set<std::vector<uint8_t>> different;
    for (uint32_t h = 0; h < 500; ++h) {
        const MineMazePlan p = PlanMineMaze(h * 2654435761u);
        EXPECT_EQ(p.open, PlanMineMaze(h * 2654435761u).open);
        EXPECT_NE(p.elements[0], p.elements[1]);
        different.insert(std::vector<uint8_t>(p.open.begin(), p.open.end()));
        int sides = 0;
        for (const uint8_t o : p.open) sides += (o & 1) + (o >> 1);
        // 12, 8 and 8 cells as trees with one loop each; the totem's side, the log's, the 2 at the first blade.
        EXPECT_EQ(sides, 12 + 8 + 8 + 4) << h;
        for (int i = 0; i < kMineMazeWide; ++i) {
            EXPECT_FALSE(p.Open({i, 3}, {i, 4})) << h;
            if (i != 7) EXPECT_FALSE(p.Open({i, 1}, {i, 2})) << h;
        }
        ASSERT_GE(p.way.size(), 3u);
        EXPECT_EQ(p.way.front(), glm::ivec2(1, 4));
        EXPECT_EQ(p.way.back(), glm::ivec2(4, 3));
        // Each of the 3 ways has 5 cells or more; a jump between two of them is a lock.
        size_t cells = 1;
        for (size_t k = 1; k <= p.way.size(); ++k) {
            const glm::ivec2 d = k < p.way.size() ? glm::abs(p.way[k] - p.way[k - 1]) : glm::ivec2(9);
            if (d.x + d.y == 1) {
                ++cells;
                continue;
            }
            EXPECT_GE(cells, 5u) << h;
            cells = 1;
        }
    }
    EXPECT_GT(different.size(), 450u);
}
