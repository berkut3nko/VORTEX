// engine/docs/design/characters.md "Shapes" ([chr-5]): the rounded shapes of figure parts. GPU-free.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstdint>

import vortex.voxel;

using namespace vortex;

namespace {
    int RowWidth(const voxel::VoxelVolume& v, int y, int z) {
        int n = 0;
        for (int x = 0; x < v.Size().x; ++x) n += v.Get(x, y, z) != 0 ? 1 : 0;
        return n;
    }
}

TEST(Sculpt, ABlobIsRoundSymmetricAndInsideItsBox) {
    voxel::VoxelVolume v({12, 12, 12});
    const uint32_t n = voxel::FillBlob(v, glm::vec3(1.0f), glm::vec3(11.0f), 2.0f, 5);
    EXPECT_EQ(n, v.CountSolid());
    // A sphere of radius 5: about 4/3 pi 125 = 524 voxels.
    EXPECT_GT(n, 480u);
    EXPECT_LT(n, 570u);
    // The corners of the box are cut; the middle is full; nothing outside the box.
    EXPECT_EQ(v.Get(1, 1, 1), 0);
    EXPECT_EQ(v.Get(6, 6, 6), 5);
    for (int i = 0; i < 12; ++i) {
        EXPECT_EQ(v.Get(0, i, 6), 0);
        EXPECT_EQ(v.Get(11, 6, i), 0);
    }
    for (int z = 0; z < 12; ++z)
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < 12; ++x) EXPECT_EQ(v.Get(x, y, z), v.Get(11 - x, y, z));
    // A larger exponent keeps more of the box: a soft cube.
    voxel::VoxelVolume cube({12, 12, 12});
    EXPECT_GT(voxel::FillBlob(cube, glm::vec3(1.0f), glm::vec3(11.0f), 6.0f, 5), n + 200u);
}

TEST(Sculpt, ATaperIsWiderWhereItsScaleIsLarger) {
    voxel::VoxelVolume v({10, 8, 6});
    voxel::FillTaper(v, glm::vec3(0.0f), glm::vec3(10.0f, 8.0f, 6.0f), 0.6f, 1.0f, 6.0f, 3);
    EXPECT_LT(RowWidth(v, 0, 3), RowWidth(v, 7, 3));
    EXPECT_EQ(RowWidth(v, 7, 3), 10);
    EXPECT_GE(RowWidth(v, 0, 3), 5);
}

TEST(Sculpt, AConeNarrowsToOneVoxelAndItsTipBends) {
    voxel::VoxelVolume v({16, 12, 16});
    voxel::FillCone(v, glm::vec3(8.0f, 0.0f, 8.0f), 5.0f, 12.0f, glm::vec3(0.0f, 0.0f, 4.0f), 7);
    EXPECT_GT(RowWidth(v, 0, 8), 8);
    // The top row: 1 or 2 voxels, moved back (+z) by the bend.
    int count = 0, sumZ = 0;
    for (int z = 0; z < 16; ++z)
        for (int x = 0; x < 16; ++x)
            if (v.Get(x, 11, z) != 0) {
                ++count;
                sumZ += z;
            }
    ASSERT_GE(count, 1);
    EXPECT_LE(count, 4);
    EXPECT_GT(static_cast<float>(sumZ) / static_cast<float>(count), 10.0f);
}

TEST(Sculpt, ShapesAreClippedToTheVolume) {
    voxel::VoxelVolume v({4, 4, 4});
    voxel::FillBlob(v, glm::vec3(-10.0f), glm::vec3(10.0f), 2.0f, 1);
    voxel::FillTaper(v, glm::vec3(-3.0f), glm::vec3(9.0f), 1.0f, 2.0f, 2.0f, 1);
    voxel::FillCone(v, glm::vec3(2.0f, -4.0f, 2.0f), 9.0f, 20.0f, glm::vec3(30.0f), 1);
    EXPECT_EQ(v.CountSolid(), 64u);
    voxel::VoxelVolume empty({3, 3, 3});
    EXPECT_EQ(voxel::FillBlob(empty, glm::vec3(1.0f), glm::vec3(1.0f), 2.0f, 1), 0u);
    EXPECT_EQ(voxel::FillCone(empty, glm::vec3(1.0f), 0.0f, 3.0f, glm::vec3(0.0f), 1), 0u);
}

TEST(Sculpt, PaintChangesOnlySolidVoxelsAndPaintFrontOnlyTheFirstOfEachColumn) {
    voxel::VoxelVolume v({4, 4, 4});
    v.FillBox({1, 0, 1}, {3, 4, 4}, 2);
    EXPECT_EQ(voxel::Paint(v, {0, 0, 0}, {4, 2, 4}, 9), 12u);
    EXPECT_EQ(v.Get(0, 0, 0), 0);
    EXPECT_EQ(v.Get(1, 1, 1), 9);
    EXPECT_EQ(v.Get(1, 2, 1), 2);
    EXPECT_EQ(voxel::Paint(v, {0, 0, 0}, {4, 4, 4}, 4, 9), 12u);   // only the 9s
    EXPECT_EQ(v.Get(1, 3, 1), 2);
    EXPECT_EQ(voxel::PaintFront(v, {0, 0, 0}, {4, 4, 4}, 6), 8u);  // 2 columns x 4 rows, at z = 1
    EXPECT_EQ(v.Get(2, 3, 1), 6);
    EXPECT_EQ(v.Get(2, 3, 2), 2);
}

TEST(Sculpt, MirroringTwiceGivesTheSameVolume) {
    voxel::VoxelVolume v({5, 3, 2});
    v.Set(0, 1, 1, 3);
    v.Set(4, 2, 0, 8);
    const voxel::VoxelVolume m = voxel::MirroredX(v);
    EXPECT_EQ(m.Get(4, 1, 1), 3);
    EXPECT_EQ(m.Get(0, 2, 0), 8);
    EXPECT_EQ(voxel::MirroredX(m).Data(), v.Data());
}

TEST(Sculpt, HalvingKeepsBlocksThinLinesAndRareDetailsAndDropsLoneVoxels) {
    voxel::VoxelVolume v(glm::ivec3(8, 8, 8));
    v.FillBox(glm::ivec3(0), glm::ivec3(4, 4, 4), 3);   // a block: coarse 2 x 2 x 2
    v.Set(6, 0, 0, 5);                                  // a lone voxel: gone
    for (int y = 4; y < 8; ++y) v.Set(6, y, 6, 7);      // a line one voxel thin: 2 of 8 a cell, kept
    v.Set(1, 1, 1, 9);                                  // one rare voxel in the block: a detail, it wins its cell
    const voxel::VoxelVolume h = voxel::Halved(v, glm::ivec3(0), glm::ivec3(4, 4, 4));
    EXPECT_EQ(h.Get(0, 0, 0), 9);
    EXPECT_EQ(h.Get(1, 1, 1), 3);
    EXPECT_EQ(h.Get(3, 0, 0), 0);
    EXPECT_EQ(h.Get(3, 2, 3), 7);
    EXPECT_EQ(h.Get(3, 3, 3), 7);
    // Shifted by one fine voxel: the first coarse cell holds 1 of the block's voxels: empty.
    const voxel::VoxelVolume s = voxel::Halved(v, glm::ivec3(-1, -1, -1), glm::ivec3(5, 5, 5));
    EXPECT_EQ(s.Get(0, 0, 0), 0);
    EXPECT_EQ(s.Get(1, 1, 1), 9);   // fine 1..2 holds the rare voxel
    EXPECT_EQ(s.Get(1, 0, 1), 3);   // fine y -1..0: 4 of the block's voxels
}
