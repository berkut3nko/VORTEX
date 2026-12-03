// fx::FogPuffs (fog.md stage 1): the slots, the lifetimes and the screen rectangles of the blast-dust puffs.

#include <gtest/gtest.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

import vortex.fx;

using namespace vortex;

namespace {
    constexpr glm::vec2 kRenderSize(768.0f, 432.0f);

    glm::mat4 ViewProj(const glm::vec3& eye, const glm::vec3& target) {
        return glm::perspective(glm::radians(60.0f), kRenderSize.x / kRenderSize.y, 0.05f, 1000.0f) *
               glm::lookAt(eye, target, glm::vec3(0.0f, 1.0f, 0.0f));
    }
}

TEST(FogPuffs, OldestIsReplacedWhenFull) {
    fx::FogPuffs puffs;
    for (int i = 0; i < 9; ++i) puffs.Add(glm::dvec3(i, 0.0, 0.0), 1.2f, i * 0.1);
    EXPECT_EQ(puffs.Alive(), 8u);
    EXPECT_EQ(puffs.Replaced(), 1u);
    EXPECT_EQ(puffs.Added(), 9u);
    EXPECT_EQ(puffs.MaxAlive(), 8u);
    // The puff born at 0 is gone: at 2.55 s only the puffs born at 0.1 .. 0.8 are drawn, and the one at x = 0 is not.
    std::vector<fx::GpuFogPuff> out;
    puffs.Build(glm::dvec3(0.0), ViewProj(glm::vec3(4.0f, 2.0f, 30.0f), glm::vec3(4.0f, 0.0f, 0.0f)), glm::vec3(4.0f, 2.0f, 30.0f),
                kRenderSize, 0.85, out);
    ASSERT_EQ(out.size(), 8u);
    for (const fx::GpuFogPuff& p : out) EXPECT_NE(p.centerRadius.x, 0.0f);
    EXPECT_EQ(out.front().centerRadius.x, 1.0f);   // oldest first
    // Ill-formed blasts make no puff.
    puffs.Add(glm::dvec3(std::nan(""), 0.0, 0.0), 1.2f, 1.0);
    puffs.Add(glm::dvec3(0.0), 0.0f, 1.0);
    EXPECT_EQ(puffs.Added(), 9u);
}

TEST(FogPuffs, ExpireAfterTheirLifetime) {
    fx::FogPuffs puffs;
    puffs.Add(glm::dvec3(0.0), 1.2f, 0.0);
    puffs.Update(2.49);
    EXPECT_EQ(puffs.Alive(), 1u);
    puffs.Update(2.5);
    EXPECT_EQ(puffs.Alive(), 0u);
    // The strength fades in, holds, and is 0 at the end of the lifetime.
    EXPECT_FLOAT_EQ(fx::FogPuffs::StrengthAt(0.1f), 0.5f);
    EXPECT_FLOAT_EQ(fx::FogPuffs::StrengthAt(0.5f), 1.0f);
    EXPECT_FLOAT_EQ(fx::FogPuffs::StrengthAt(fx::FogPuffs::kLifetime), 0.0f);
    EXPECT_FLOAT_EQ(fx::FogPuffs::RadiusAt(1.2f, 0.0f), 1.8f);
    EXPECT_FLOAT_EQ(fx::FogPuffs::RadiusAt(1.2f, fx::FogPuffs::kLifetime), 1.8f * 1.6f);
}

TEST(FogPuffs, RectangleContainsTheSphere) {
    const glm::vec3 eye(3.0f, 6.0f, 25.0f);
    const glm::dvec3 origin(100.0, -48.0, 200.0);   // render space is world space less the window origin
    const glm::dvec3 centreWorld = origin + glm::dvec3(-2.0, 1.5, 4.0);
    const glm::mat4 viewProj = ViewProj(eye, glm::vec3(0.0f, 0.0f, 0.0f));
    fx::FogPuffs puffs;
    puffs.Add(centreWorld, 1.2f, 10.0);
    std::vector<fx::GpuFogPuff> out;
    puffs.Build(origin, viewProj, eye, kRenderSize, 11.0, out);
    ASSERT_EQ(out.size(), 1u);
    const fx::GpuFogPuff& puff = out[0];
    const glm::vec3 c(puff.centerRadius);
    EXPECT_NEAR(c.x, -2.0f, 1.0e-5f);
    EXPECT_NEAR(c.y, 1.5f, 1.0e-5f);
    const float r = puff.centerRadius.w;
    EXPECT_GT(puff.pixelRect.z, puff.pixelRect.x);
    EXPECT_LT(puff.pixelRect.z - puff.pixelRect.x, kRenderSize.x);   // not the whole screen
    for (int i = 0; i < 200; ++i) {
        // A spiral of points over the sphere's surface.
        const float z = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / 200.0f;
        const float phi = static_cast<float>(i) * 2.39996323f;
        const float s = std::sqrt(1.0f - z * z);
        const glm::vec3 p = c + r * glm::vec3(s * std::cos(phi), s * std::sin(phi), z);
        const glm::vec4 clip = viewProj * glm::vec4(p, 1.0f);
        ASSERT_GT(clip.w, 0.0f);
        const glm::vec2 pixel = (glm::vec2(clip.x, clip.y) / clip.w * 0.5f + 0.5f) * kRenderSize;
        EXPECT_GE(pixel.x, puff.pixelRect.x) << i;
        EXPECT_GE(pixel.y, puff.pixelRect.y) << i;
        EXPECT_LE(pixel.x, puff.pixelRect.z) << i;
        EXPECT_LE(pixel.y, puff.pixelRect.w) << i;
    }
    // The camera inside the puff: the whole screen.
    puffs.Build(origin, viewProj, glm::vec3(c), kRenderSize, 11.0, out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].pixelRect, glm::vec4(0.0f, 0.0f, kRenderSize.x, kRenderSize.y));
}

TEST(FogPuffs, BehindTheCameraIsCulled) {
    const glm::vec3 eye(0.0f, 2.0f, 0.0f);
    const glm::mat4 viewProj = ViewProj(eye, glm::vec3(0.0f, 2.0f, -10.0f));   // looking toward -z
    fx::FogPuffs puffs;
    puffs.Add(glm::dvec3(0.0, 2.0, 20.0), 2.0f / 1.5f, 0.0);   // radius 2 m when fresh, 20 m behind
    std::vector<fx::GpuFogPuff> out;
    puffs.Build(glm::dvec3(0.0), viewProj, eye, kRenderSize, 0.5, out);
    EXPECT_TRUE(out.empty());
    // Off to the side of the frustum: culled too; in front: drawn.
    puffs.Add(glm::dvec3(60.0, 2.0, -10.0), 1.0f, 0.0);
    puffs.Build(glm::dvec3(0.0), viewProj, eye, kRenderSize, 0.5, out);
    EXPECT_TRUE(out.empty());
    puffs.Add(glm::dvec3(0.0, 2.0, -10.0), 1.0f, 0.0);
    puffs.Build(glm::dvec3(0.0), viewProj, eye, kRenderSize, 0.5, out);
    EXPECT_EQ(out.size(), 1u);
}

TEST(FogPuffs, StylesAndNames) {
    for (fx::FogStyleId id : {fx::FogStyleId::Default, fx::FogStyleId::Fen, fx::FogStyleId::Clear}) {
        const std::optional<fx::FogStyleId> parsed = fx::ParseFogStyle(fx::FogStyleName(id));
        ASSERT_TRUE(parsed.has_value());
        EXPECT_EQ(*parsed, id);
        const fx::FogStyle style = fx::FogStyleOf(id);
        EXPECT_LE(style.mistDensity, style.addMax);   // the mist alone never exceeds the cap
    }
    EXPECT_FALSE(fx::ParseFogStyle("thick").has_value());
    EXPECT_FLOAT_EQ(fx::FogStyleOf(fx::FogStyleId::Default).mistDensity, 0.006f);
    EXPECT_FLOAT_EQ(fx::FogStyleOf(fx::FogStyleId::Fen).addMax, 0.054f);
    EXPECT_FLOAT_EQ(fx::FogStyleOf(fx::FogStyleId::Clear).mistDensity, 0.0f);
}
