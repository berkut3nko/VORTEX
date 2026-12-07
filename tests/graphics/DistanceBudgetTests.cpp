// Distance budgets of the instance lists (lod.md "Distance budgets", perf.md L1): which instances cast shadows
// (the BVH prefix the lighting pass traces) and which are too small on screen to draw.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

import vortex.math;
import vortex.graphics;

using namespace vortex;

namespace {
    // 768 x 432 at a 60 degree vertical field of view (the game's default render size): radians per pixel.
    const float kPixelAngle = 2.0f * std::tan(glm::radians(30.0f)) / 432.0f;
    const glm::vec3 kCamera(3.0f, 10.0f, -4.0f);

    /// A cube of `voxels` voxels of 0.125 m a side, its centre `distance` metres along +x from kCamera.
    math::AABB Piece(float voxels, float distance) {
        const glm::vec3 centre = kCamera + glm::vec3(distance, 0.0f, 0.0f);
        const glm::vec3 half(0.5f * 0.125f * voxels);
        return math::AABB(centre - half, centre + half);
    }
}

TEST(DistanceBudgets, AThreeVoxelPieceAt60MetresIsOutsideTheCasterPrefix) {
    std::vector<math::AABB> bounds = {Piece(3.0f, 60.0f), Piece(3.0f, 10.0f), Piece(8.0f, 60.0f), Piece(3.0f, 20.0f)};
    std::vector<uint32_t> order;
    const uint32_t casters = graphics::OrderShadowCastersFirst(bounds, kCamera, kPixelAngle, true, order);
    // Within 15 m everything casts; a 1 m piece (8 voxels) still covers 3 px at 60 m; a cube of 3 voxels of 0.125 m
    // (bounding radius 0.32 m) stops at about 40 m.
    ASSERT_EQ(order.size(), 4u);
    EXPECT_EQ(casters, 3u);
    EXPECT_EQ(order, (std::vector<uint32_t>{1, 2, 3, 0}));   // casters first, both halves in input order
    EXPECT_FALSE(graphics::CastsShadow(bounds[0], kCamera, kPixelAngle));
    EXPECT_TRUE(graphics::CastsShadow(Piece(3.0f, 38.0f), kCamera, kPixelAngle));
    EXPECT_FALSE(graphics::CastsShadow(Piece(3.0f, 43.0f), kCamera, kPixelAngle));
    EXPECT_TRUE(graphics::CastsShadow(Piece(0.5f, 14.0f), kCamera, kPixelAngle));   // near: always
}

TEST(DistanceBudgets, OffKeepsEveryInstanceInItsOrder) {
    std::vector<math::AABB> bounds = {Piece(3.0f, 60.0f), Piece(1.0f, 90.0f), Piece(3.0f, 10.0f)};
    std::vector<uint32_t> order;
    EXPECT_EQ(graphics::OrderShadowCastersFirst(bounds, kCamera, kPixelAngle, false, order), 3u);
    EXPECT_EQ(order, (std::vector<uint32_t>{0, 1, 2}));
    // No pixel size (an empty render target): no budget either.
    EXPECT_EQ(graphics::OrderShadowCastersFirst(bounds, kCamera, 0.0f, true, order), 3u);
}

TEST(DistanceBudgets, OnlyPiecesUnderHalfAPixelAreNotDrawn) {
    // One voxel of 0.125 m (radius 0.108 m) is half a pixel at about 81 m.
    EXPECT_FALSE(graphics::IsSubPixel(Piece(1.0f, 60.0f), kCamera, kPixelAngle));
    EXPECT_TRUE(graphics::IsSubPixel(Piece(1.0f, 90.0f), kCamera, kPixelAngle));
    EXPECT_FALSE(graphics::IsSubPixel(Piece(3.0f, 95.0f), kCamera, kPixelAngle));
    // A box around the camera is never culled.
    EXPECT_FALSE(graphics::IsSubPixel(math::AABB(kCamera - 0.01f, kCamera + 0.01f), kCamera, kPixelAngle));
    // Whatever is too small to draw is too small to cast.
    EXPECT_FALSE(graphics::CastsShadow(Piece(1.0f, 90.0f), kCamera, kPixelAngle));
}
