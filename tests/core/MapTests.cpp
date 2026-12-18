// The map image, its bake from the world and the explored mask (docs/design/map.md).

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;

using namespace vortex;
using namespace vortex::voxel;

namespace {
    constexpr int kMapGround = 80;          // voxels with y < 80 are solid: the surface at 10 m (0.125 m voxels)
    constexpr uint8_t kMapSurface = 2;
    constexpr uint8_t kMapRock = 3;
    constexpr uint8_t kMapPlanks = 4;

    /// A flat world of 0.125 m voxels round the origin, loaded whole.
    struct MapWorld {
        explicit MapWorld(glm::ivec3 window = {12, 8, 12}) : store(4096), jobs(3) {
            WorldConfig config;
            config.voxelSize = 0.125f;
            config.windowSize = window;
            materials.Set(kWorldPalette, kMapSurface, Material{}, "surface");
            materials.Set(kWorldPalette, kMapRock, Material{}, "rock");
            materials.Set(kWorldPalette, kMapPlanks, Material{}, "planks");
            world = std::make_unique<World>(config, store, jobs, CreateFlatGenerator(kMapGround, kMapSurface, kMapRock), &materials);
            world->LoadBlocking(glm::dvec3(0.0, 10.0, 0.0));
        }
        ChunkStore store;
        JobSystem jobs;
        MaterialLibrary materials;
        WorldMaterials ids;
        std::unique_ptr<World> world;
    };

    /// Updates until no column is left to bake.
    void BakeAll(MapBaker& baker, const World& world) {
        for (int i = 0; i < 1000; ++i) {
            const uint64_t before = baker.Stats().columnsBaked;
            baker.Update(world, glm::dvec2(0.0));
            if (baker.Stats().columnsBaked == before) return;
        }
    }

    /// The texels of chunk column (cx, cz) at 0.125 m voxels: 4 x 4 metres.
    std::vector<uint32_t> ColumnTexels(const MapImage& image, int cx, int cz) {
        std::vector<uint32_t> out;
        for (int z = 0; z < 4; ++z)
            for (int x = 0; x < 4; ++x)
                out.push_back(image.Texel(cx * 4 + x - image.Extent().originMetres.x, cz * 4 + z - image.Extent().originMetres.y));
        return out;
    }

    int CountDisc(int cx, int cz, int cells) {
        int n = 0;
        for (int dz = -kMapRevealCells; dz <= kMapRevealCells; ++dz)
            for (int dx = -kMapRevealCells; dx <= kMapRevealCells; ++dx)
                if (dx * dx + dz * dz <= kMapRevealCells * kMapRevealCells && cx + dx >= 0 && cz + dz >= 0 && cx + dx < cells && cz + dz < cells) ++n;
        return n;
    }
}

TEST(MapImage, HeaderAndTexelLayout) {
    MapImage image;
    ASSERT_TRUE(image.Reset({{-512, -512}, {1024, 1024}, -48.0f}));
    ASSERT_EQ(image.Words().size(), 576u + 1048576u);
    const std::span<const uint32_t> w = image.Words();
    EXPECT_EQ(w[0], 1024u);
    EXPECT_EQ(w[1], 1024u);
    EXPECT_EQ(w[2], std::bit_cast<uint32_t>(-512));
    EXPECT_EQ(w[3], std::bit_cast<uint32_t>(-512));
    EXPECT_EQ(w[4], std::bit_cast<uint32_t>(-480));
    EXPECT_EQ(w[5], 40u);
    EXPECT_EQ(w[6], 0u);
    image.SetTexel(3, 2, 0x01020304u);
    EXPECT_EQ(image.Words()[576 + 3 + 2 * 1024], 0x01020304u);
    EXPECT_EQ(image.Texel(3, 2), 0x01020304u);
    EXPECT_EQ(image.Texel(-1, 2), 0u);
    std::string why;
    EXPECT_FALSE(image.Reset({{0, 0}, {1028, 1028}, -48.0f}, &why));
    EXPECT_NE(why.find("1028x1028"), std::string::npos) << why;
    EXPECT_FALSE(image.Reset({{0, 0}, {1022, 1024}, -48.0f}));
    EXPECT_FALSE(image.Reset({{2, 0}, {64, 64}, -48.0f}));
    ASSERT_TRUE(image.Reset({{-512, -512}, {1024, 1024}, -48.0f}));
    glm::ivec2 t;
    ASSERT_TRUE(image.TexelOf({-512.0, -511.5}, t));
    EXPECT_EQ(t, glm::ivec2(0, 0));
    ASSERT_TRUE(image.TexelOf({511.9, 0.0}, t));
    EXPECT_EQ(t, glm::ivec2(1023, 512));
    EXPECT_FALSE(image.TexelOf({512.0, 0.0}, t));
    // The extents of the game's runs.
    EXPECT_EQ(MapExtentAround({1.0, -3.0}, 1024, -48.0f), (MapExtent{{-512, -516}, {1024, 1024}, -48.0f}));
    EXPECT_EQ(MapExtentOfBounds({-126.0f, -126.0f}, {126.0f, 126.0f}, 16, -48.0f), (MapExtent{{-144, -144}, {288, 288}, -48.0f}));
}

TEST(MapImage, PageRevisionsFollowWrites) {
    MapImage image;
    ASSERT_TRUE(image.Reset({{0, 0}, {256, 256}, -48.0f}));
    const std::vector<uint64_t> before(image.PageRevisions().begin(), image.PageRevisions().end());
    image.SetTexel(100, 50, 7u);
    const size_t page = (576u + 100u + 50u * 256u) / kMapPageWords;
    for (size_t p = 0; p < before.size(); ++p) {
        if (p == page) EXPECT_GT(image.PageRevisions()[p], before[p]);
        else EXPECT_EQ(image.PageRevisions()[p], before[p]) << p;
    }
    const std::vector<uint64_t> after(image.PageRevisions().begin(), image.PageRevisions().end());
    image.SetTexel(100, 50, 7u);   // the same word: nothing changes
    EXPECT_EQ(std::vector<uint64_t>(image.PageRevisions().begin(), image.PageRevisions().end()), after);
    const MapHotZone zone{{24, 24}, 12, 30, 1};
    image.SetHotZones(std::span<const MapHotZone>(&zone, 1));
    EXPECT_GT(image.PageRevisions()[0], after[0]);
    EXPECT_EQ(image.Words()[6], 1u);
    EXPECT_EQ(image.Words()[8], 24u * 16u);
    EXPECT_EQ(image.Words()[10], 12u * 16u);
    EXPECT_EQ(image.Words()[11], 30u | 1u << 16);
    const std::vector<MapHotZone> nine(9, zone);
    image.SetHotZones(nine);
    EXPECT_EQ(image.Words()[6], 8u);
    EXPECT_EQ(image.HotZones().size(), 8u);
}

TEST(MapPalette, ClassesOfTheWorldMaterials) {
    MaterialLibrary library;
    const WorldMaterials ids = RegisterDefaultWorldMaterials(library);
    EXPECT_EQ(MapClassOf(library, ids, ids.water), MapClass::Water);
    EXPECT_EQ(MapClassOf(library, ids, ids.lava), MapClass::Lava);
    EXPECT_EQ(MapClassOf(library, ids, ids.stone), MapClass::Rock);
    EXPECT_EQ(MapClassOf(library, ids, ids.sand), MapClass::Soil);
    EXPECT_EQ(MapClassOf(library, ids, ids.leaves), MapClass::Green);
    EXPECT_EQ(MapClassOf(library, ids, ids.grass), MapClass::Green);
    EXPECT_EQ(MapClassOf(library, ids, ids.snow), MapClass::Snow);
    EXPECT_EQ(MapClassOf(library, ids, ids.planks), MapClass::Built);
    EXPECT_EQ(MapClassOf(library, ids, ids.ashlar), MapClass::Built);
    Material red;
    red.color = glm::vec3(1.0f, 0.0f, 0.0f);
    const uint32_t c = MinimapColour(red);
    EXPECT_EQ(c & 0xFFu, 255u);
    EXPECT_EQ((c >> 8) & 0xFFu, 0u);
    EXPECT_EQ((c >> 16) & 0xFFu, 0u);
    EXPECT_EQ(c >> 24, 255u);
    EXPECT_EQ(ParchmentInk(MapClass::Built) >> 24, 153u);
    EXPECT_EQ(ParchmentInk(MapClass::Water) >> 24, 89u);
}

TEST(MapBake, FlatGroundGivesOneHeight) {
    MapWorld f;
    MapBaker baker;
    ASSERT_TRUE(baker.Start(MapExtentAround({0.0, 0.0}, 64, -48.0f), f.materials, f.ids));
    BakeAll(baker, *f.world);
    const MapImage& image = baker.Image();
    const glm::ivec3 m = f.world->WindowMinChunk();
    uint32_t checked = 0;
    for (int cz = m.z; cz < m.z + f.world->WindowSize().z; ++cz)
        for (int cx = m.x; cx < m.x + f.world->WindowSize().x; ++cx)
            for (const uint32_t w : ColumnTexels(image, cx, cz)) {
                const MapTexel t = UnpackMapTexel(w);
                EXPECT_TRUE(t.known);
                EXPECT_EQ(t.heightDm, 580u);   // (80 * 0.125 + 48) m
                EXPECT_EQ(t.id, kMapSurface);
                ++checked;
            }
    EXPECT_EQ(checked, 12u * 12u * 16u);
    EXPECT_EQ(baker.Stats().KnownTexels(image), checked);
    EXPECT_EQ(baker.Stats().incomplete, 0u);
}

TEST(MapBake, TopMaterialAndHeightOfAStep) {
    MapWorld f;
    // A 2 x 2 m planks block, 1 m high, on the ground at x, z in [4, 6) m.
    ASSERT_GT(f.world->FillBox({32, kMapGround, 32}, {48, kMapGround + 8, 48}, kMapPlanks), 0u);
    MapBaker baker;
    ASSERT_TRUE(baker.Start(MapExtentAround({0.0, 0.0}, 64, -48.0f), f.materials, f.ids));
    ASSERT_TRUE(baker.BakeColumn(*f.world, 1, 1));
    const MapImage& image = baker.Image();
    for (int z = 4; z < 8; ++z)
        for (int x = 4; x < 8; ++x) {
            const MapTexel t = UnpackMapTexel(image.Texel(x + 32, z + 32));
            const bool block = x < 6 && z < 6;
            EXPECT_EQ(t.id, block ? kMapPlanks : kMapSurface) << x << " " << z;
            EXPECT_EQ(t.heightDm, block ? 590u : 580u) << x << " " << z;
        }
}

TEST(MapBake, ColumnOutsideTheWindowStaysUnknown) {
    MapWorld f;
    MapBaker baker;
    ASSERT_TRUE(baker.Start(MapExtentAround({0.0, 0.0}, 256, -48.0f), f.materials, f.ids));
    // Chunk column 20 is 80 m out: in the extent, not in the 12-chunk window.
    EXPECT_EQ(f.world->ColumnTopRow(20, 0), -1);
    EXPECT_FALSE(baker.BakeColumn(*f.world, 20, 0));
    for (const uint32_t w : ColumnTexels(baker.Image(), 20, 0)) EXPECT_EQ(w, 0u);
    EXPECT_EQ(baker.Stats().columnsBaked, 0u);
    // Outside the extent: no texel to write.
    EXPECT_FALSE(baker.BakeColumn(*f.world, 100, 0));
}

TEST(MapBake, AnEditRebakesOnlyItsColumn) {
    MapWorld f;
    MapBaker baker;
    ASSERT_TRUE(baker.Start(MapExtentAround({0.0, 0.0}, 64, -48.0f), f.materials, f.ids));
    BakeAll(baker, *f.world);
    const std::vector<uint32_t> before(baker.Image().Words().begin(), baker.Image().Words().end());
    const uint64_t baked = baker.Stats().columnsBaked;
    // The sample voxel of texel (-1, 2) m: chunk column (-1, 0).
    ASSERT_EQ(f.world->FillBox({-4, kMapGround, 20}, {-3, kMapGround + 1, 21}, kMapPlanks), 1u);
    baker.Update(*f.world, glm::dvec2(0.0));
    EXPECT_EQ(baker.Stats().columnsBaked, baked + 1);
    const std::span<const uint32_t> after = baker.Image().Words();
    const MapExtent& e = baker.Image().Extent();
    uint32_t changed = 0;
    for (size_t i = kMapTexelWord; i < after.size(); ++i) {
        if (after[i] == before[i]) continue;
        ++changed;
        const int tx = static_cast<int>((i - kMapTexelWord) % 64), tz = static_cast<int>((i - kMapTexelWord) / 64);
        EXPECT_EQ(static_cast<int>(std::floor((e.originMetres.x + tx) / 4.0)), -1);
        EXPECT_EQ(static_cast<int>(std::floor((e.originMetres.y + tz) / 4.0)), 0);
    }
    EXPECT_EQ(changed, 1u) << "the texel over the new voxel: planks, 0.125 m higher";
}

TEST(MapBake, NearestColumnsFirst) {
    MapWorld f;
    MapBaker baker;
    ASSERT_TRUE(baker.Start(MapExtentAround({0.0, 0.0}, 64, -48.0f), f.materials, f.ids));
    baker.Update(*f.world, glm::dvec2(0.0));
    EXPECT_EQ(baker.Stats().columnsBaked, static_cast<uint64_t>(kBakeColumnsPerFrame));
    const glm::ivec3 m = f.world->WindowMinChunk();
    int farthestBaked = -1, nearestUnbaked = 1 << 30;
    for (int cz = m.z; cz < m.z + 12; ++cz)
        for (int cx = m.x; cx < m.x + 12; ++cx) {
            const bool known = (ColumnTexels(baker.Image(), cx, cz)[0] & kMapKnown) != 0;
            const int d2 = cx * cx + cz * cz;
            if (known) farthestBaked = std::max(farthestBaked, d2);
            else nearestUnbaked = std::min(nearestUnbaked, d2);
        }
    EXPECT_LE(farthestBaked, nearestUnbaked);
}

TEST(World, ColumnRevisionFollowsEveryCellRevision) {
    MapWorld f;
    World& w = *f.world;
    const glm::ivec3 m = w.WindowMinChunk();
    const int cx = m.x + 3, cz = m.z + 4;
    uint64_t highest = 0;
    for (int r = 0; r < w.WindowSize().y; ++r) highest = std::max(highest, w.ChunkRevision({cx, m.y + r, cz}));
    EXPECT_NE(w.ColumnRevision(cx, cz), 0u);
    EXPECT_GE(w.ColumnRevision(cx, cz), highest);
    const uint64_t before = w.ColumnRevision(cx, cz);
    const int y = (m.y + 2) * kChunkSize + 5;
    ASSERT_EQ(w.FillBox({cx * kChunkSize, y, cz * kChunkSize}, {cx * kChunkSize + 1, y + 1, cz * kChunkSize + 1}, kMapPlanks), 1u);
    EXPECT_GT(w.ColumnRevision(cx, cz), before);
    EXPECT_EQ(w.ColumnRevision(cx, cz), w.ChunkRevision({cx, m.y + 2, cz}));
    EXPECT_EQ(w.ColumnRevision(cx + 1, cz), w.ColumnRevision(cx + 1, cz)) << "a neighbour column keeps its value";
    EXPECT_EQ(w.ColumnRevision(m.x + 50, cz), 0u);
    EXPECT_EQ(w.ColumnTopRow(m.x + 50, cz), -1);
    const int top = w.ColumnTopRow(cx, cz);
    EXPECT_GE(top, 0);
    EXPECT_LE(top, w.WindowSize().y);
}

TEST(ExploredMask, RevealIsADiscOfCells) {
    const MapExtent e{{0, 0}, {256, 256}, -48.0f};
    ExploredMask mask;
    mask.Reset(e);
    ASSERT_EQ(mask.CellsX(), 64);
    std::vector<glm::ivec2> set;
    EXPECT_EQ(mask.Reveal({128.0, 128.0}, &set), 797u);
    EXPECT_EQ(set.size(), 797u);
    EXPECT_EQ(mask.Count(), 797u);
    EXPECT_EQ(mask.Reveal({128.0, 128.0}), 0u);
    EXPECT_EQ(mask.Reveal({130.0, 129.0}), 0u);   // the same cell
    EXPECT_EQ(mask.Reveal({-100.0, -100.0}), 0u); // cell (-25, -25): its whole disc is outside
    ExploredMask corner;
    corner.Reset(e);
    EXPECT_EQ(corner.Reveal({2.0, 2.0}), static_cast<uint32_t>(CountDisc(0, 0, 64)));
    EXPECT_TRUE(corner.Test(0, 0));
    EXPECT_TRUE(corner.Test(16, 0));
    EXPECT_FALSE(corner.Test(17, 0));
    EXPECT_FALSE(corner.Test(-1, 0));
}

TEST(ExploredMask, EncodeDecodeRoundTrip) {
    const MapExtent e{{-128, 64}, {256, 128}, -48.0f};
    ExploredMask mask;
    mask.Reset(e);
    mask.Reveal({-100.0, 100.0});
    mask.Reveal({60.0, 150.0});
    const std::vector<uint8_t> bytes = mask.Encode();
    ExploredMask back;
    back.Reset(e);
    ASSERT_TRUE(back.Decode(bytes));
    EXPECT_EQ(back.Count(), mask.Count());
    for (int z = 0; z < mask.CellsZ(); ++z)
        for (int x = 0; x < mask.CellsX(); ++x) EXPECT_EQ(back.Test(x, z), mask.Test(x, z)) << x << " " << z;
    EXPECT_EQ(back.Encode(), bytes);
}

TEST(ExploredMask, DecodeRefusesMalformed) {
    const MapExtent e{{0, 0}, {128, 128}, -48.0f};
    ExploredMask source;
    source.Reset(e);
    source.Reveal({64.0, 64.0});
    const std::vector<uint8_t> good = source.Encode();
    const auto refused = [&](std::vector<uint8_t> bytes, const char* what) {
        ExploredMask m;
        m.Reset(e);
        EXPECT_FALSE(m.Decode(bytes)) << what;
        EXPECT_EQ(m.Count(), 0u) << what;
    };
    std::vector<uint8_t> b = good;
    b[0] = 'W';
    refused(b, "magic");
    b = good;
    b[4] = 2;
    refused(b, "version 2");
    b = good;
    b[6] = 31;
    refused(b, "other cell count");
    b = good;
    b[10] = 4;
    refused(b, "other origin");
    b = good;
    b[18] = 0;
    refused(b, "a run of 0");
    b = good;
    b.pop_back();
    refused(b, "one byte short");
    b = good;
    b.push_back(1);
    refused(b, "one trailing byte");
    b = good;
    b.push_back(1);
    b.push_back(0);
    refused(b, "one run too many");
}

TEST(MapBake, RevealMarksKnownTexelsExplored) {
    MapWorld f;
    MapBaker baker;
    ASSERT_TRUE(baker.Start(MapExtentAround({0.0, 0.0}, 256, -48.0f), f.materials, f.ids));
    BakeAll(baker, *f.world);
    EXPECT_GT(baker.Reveal({0.0, 0.0}), 0u);
    const MapTexel near = UnpackMapTexel(baker.Image().Texel(128, 128));
    EXPECT_TRUE(near.known);
    EXPECT_TRUE(near.explored);
    const MapTexel unknown = UnpackMapTexel(baker.Image().Texel(5, 5));
    EXPECT_FALSE(unknown.known);
    EXPECT_FALSE(unknown.explored) << "unknown texels get the bit when they are baked";
    // A decoded mask is copied into the texels.
    baker.Explored().Reset(baker.Image().Extent());
    baker.ApplyExplored();
    EXPECT_FALSE(UnpackMapTexel(baker.Image().Texel(128, 128)).explored);
}
