// The ground colour map's part of shaders/shared/shading.glsl compiled as C++: the very text composite.frag runs
// (docs/design/land-detail.md "The shader").

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include "shared/vx_cpp.h"

#include <algorithm>
#include <cmath>

namespace tintcpp {
    using namespace glm;
    using uint = unsigned int;
    struct ShadingKernel {
#include "shared/shading.glsl"
    };
}

namespace {
    tintcpp::ShadingKernel kernel;
}

TEST(LandTintShading, CoversTakeTheirShareAtEveryHeight) {
    for (float above : {-40.0f, -2.0f, 0.0f, 3.0f, 1000.0f}) EXPECT_FLOAT_EQ(kernel.VxLandTintShare(0.7f, above), 0.7f);
}

TEST(LandTintShading, StoneAndDirtTakeItOnlyNearTheNaturalSurface) {
    EXPECT_NEAR(kernel.VxLandTintShare(1.65f, 0.0f), 0.65f, 1.0e-5f);
    EXPECT_NEAR(kernel.VxLandTintShare(1.65f, -0.75f), 0.65f, 1.0e-5f);
    EXPECT_FLOAT_EQ(kernel.VxLandTintShare(1.65f, -2.0f), 0.0f);   // the rock under a meadow starts here
    EXPECT_FLOAT_EQ(kernel.VxLandTintShare(1.65f, 2.0f), 0.0f);
    EXPECT_FLOAT_EQ(kernel.VxLandTintShare(1.65f, 1010.0f), 0.0f);   // over a structure's mark
    float last = 1.0f;
    for (float d = 0.0f; d < 5.0f; d += 0.1f) {
        const float share = kernel.VxLandTintShare(1.65f, -d);
        EXPECT_LE(share, last);
        EXPECT_LT(last - share, d == 0.0f ? 1.0f : 0.06f);   // no step
        last = share;
    }
}

TEST(LandTintShading, TheGrainIsLightInAFieldAndWideAtABorder) {
    const glm::vec3 colour(0.12f, 0.3f, 0.05f);
    for (float grain : {-0.5f, 0.0f, 0.5f}) {
        const glm::vec3 c = kernel.VxLandTint(colour, colour, 0.7f, grain, 0.5f);
        for (int k = 0; k < 3; ++k) EXPECT_NEAR(c[k], colour[k], 1.0e-5f);
    }
    // Grass over its own map colour: the whole grain is worth less than the jitter that the material had (14 % each way).
    const glm::vec3 grass(0.117f, 0.35f, 0.06f), field(0.08f, 0.22f, 0.04f);
    const float most = kernel.VxLandTint(grass, field, 0.7f, -0.5f, 0.5f).g, least = kernel.VxLandTint(grass, field, 0.7f, 0.5f, 0.5f).g;
    EXPECT_LT(most / least, 1.28f);
    // At a border the same grain spreads the voxels between the two colours.
    const glm::vec3 other(0.4f, 0.4f, 0.4f);
    EXPECT_GT(kernel.VxLandTint(colour, other, 0.7f, 0.4f, 0.5f).r, kernel.VxLandTint(colour, other, 0.7f, -0.4f, 0.5f).r + 0.05f);
}

TEST(LandTintShading, NoShareLeavesTheColourAndNothingLeavesItsRange) {
    const glm::vec3 a(0.9f, 0.02f, 0.5f), b(0.1f, 0.8f, 0.9f);
    for (float patch : {0.0f, 1.0f}) EXPECT_EQ(kernel.VxLandTint(a, b, 0.0f, 0.5f, patch), a);
    for (float share = 0.0f; share <= 1.0f; share += 0.25f)
        for (float grain : {-0.5f, 0.5f})
            for (float patch : {0.0f, 1.0f}) {
                const glm::vec3 c = kernel.VxLandTint(a, b, share, grain, patch);
                for (int k = 0; k < 3; ++k) {
                    EXPECT_GE(c[k], 0.8f * std::min(a[k], b[k]));
                    EXPECT_LE(c[k], 1.2f * std::max(a[k], b[k]));
                }
            }
}
