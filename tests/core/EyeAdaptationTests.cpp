// fx:eye (exposure.md "Eye adaptation", [eye-2]): the target with partial compensation, the slow and fast follow, the
// clamps and the flash limit.

#include <gtest/gtest.h>

#include <cmath>
#include <span>
#include <vector>

import vortex.fx;

using namespace vortex;

namespace {
    constexpr float kDt = 1.0f / 60.0f;

    /// Steps `eye` with `logMean` for `seconds` of 60 Hz frames.
    void Hold(fx::EyeAdaptation& eye, float logMean, float seconds) {
        const int frames = static_cast<int>(std::lround(seconds / kDt));
        for (int i = 0; i < frames; ++i) eye.Step(logMean, kDt);
    }

    /// The share of the way (in log2 exposure) from `from` to `to` that `now` has gone.
    float Share(float from, float to, float now) { return (std::log2(now) - std::log2(from)) / (std::log2(to) - std::log2(from)); }
}

TEST(EyeAdaptation, PartialCompensation) {
    const fx::EyeAdaptationParams p;
    // Inside the clamps: a scene 10x darker gets 10^alpha (10^0.25 = 1.78x) more exposure, not 10x.
    const float bright = fx::TargetExposure(std::log2(0.3f), p);
    const float dark = fx::TargetExposure(std::log2(0.03f), p);
    ASSERT_GT(bright, p.minExposure);
    ASSERT_LT(dark, p.maxExposure);
    EXPECT_NEAR(dark / bright, std::pow(10.0f, p.alpha), 1.0e-3f);
    // L = 1 gets the key.
    EXPECT_NEAR(fx::TargetExposure(0.0f, fx::EyeAdaptationParams{.key = 0.9f}), 0.9f, 1.0e-6f);
}

TEST(EyeAdaptation, ClampsHold) {
    const fx::EyeAdaptationParams p;
    for (float logMean : {-40.0f, -12.0f, -3.0f, 0.0f, 3.0f, 12.0f, 40.0f, NAN, INFINITY, -INFINITY}) {
        const float t = fx::TargetExposure(logMean, p);
        EXPECT_GE(t, p.minExposure) << logMean;
        EXPECT_LE(t, p.maxExposure) << logMean;
    }
    fx::EyeAdaptation eye;
    for (float logMean : {-30.0f, 30.0f, -30.0f, 0.0f, 30.0f}) {
        Hold(eye, logMean, 3.0f);
        EXPECT_GE(eye.Exposure(), p.minExposure);
        EXPECT_LE(eye.Exposure(), p.maxExposure);
    }
    // A value that is not finite changes nothing.
    const float before = eye.Exposure();
    eye.Step(NAN, kDt);
    EXPECT_EQ(eye.Exposure(), before);
}

TEST(EyeAdaptation, SlowIntoTheDarkFastIntoTheLight) {
    // The flash clamp off: this test is about the time constants.
    fx::EyeAdaptationParams p;
    p.flashStops = 100.0f;
    fx::EyeAdaptation eye(p);
    const float noon = std::log2(0.4f), cave = std::log2(0.004f);
    eye.Step(noon, kDt);   // the first measure is taken at once
    const float day = eye.Exposure();
    EXPECT_FLOAT_EQ(day, fx::TargetExposure(noon, p));
    const float night = fx::TargetExposure(cave, p);
    ASSERT_GT(night, day * 2.0f);

    // Into the cave: 63 % of the way (1 - 1/e) in 2.5 s.
    Hold(eye, cave, 2.5f);
    EXPECT_NEAR(Share(day, night, eye.Exposure()), 1.0f - std::exp(-1.0f), 0.01f);
    Hold(eye, cave, 20.0f);
    EXPECT_NEAR(eye.Exposure(), night, night * 1.0e-3f);

    // Back into the light: 63 % in 0.4 s.
    Hold(eye, noon, 0.4f);
    EXPECT_NEAR(Share(night, day, eye.Exposure()), 1.0f - std::exp(-1.0f), 0.01f);
    // After 1 s into the light it is nearly done; after 1 s into the dark it is not a third of the way.
    Hold(eye, noon, 0.6f);
    EXPECT_GT(Share(night, day, eye.Exposure()), 0.9f);
    Hold(eye, noon, 10.0f);
    Hold(eye, cave, 1.0f);
    EXPECT_LT(Share(day, night, eye.Exposure()), 0.34f);

    // A Reset takes the next measure at once.
    eye.Reset();
    eye.Step(noon, kDt);
    EXPECT_FLOAT_EQ(eye.Exposure(), day);
}

TEST(EyeAdaptation, FlashIsLimited) {
    const fx::EyeAdaptationParams p;
    fx::EyeAdaptation eye(p);
    const float dusk = std::log2(0.02f);
    eye.Step(dusk, kDt);
    Hold(eye, dusk, 5.0f);
    const float before = eye.Exposure();
    // One frame 6 stops brighter (a blast's flash) is measured as 2 stops brighter.
    eye.Step(dusk + 6.0f, kDt);
    EXPECT_FLOAT_EQ(eye.Measured(), dusk + 2.0f);
    const float limitedTarget = fx::TargetExposure(dusk + 2.0f, p);
    const float k = 1.0f - std::exp(-kDt / p.tauIntoLight);
    EXPECT_NEAR(std::log2(eye.Exposure()), std::log2(before) + (std::log2(limitedTarget) - std::log2(before)) * k, 1.0e-4f);
    // The move is at most the clamp's share: alpha x 2 stops x k.
    EXPECT_LE(std::log2(before) - std::log2(eye.Exposure()), p.alpha * 2.0f * k + 1.0e-4f);
    // The next frames back at dusk are measured from the clamped frame.
    eye.Step(dusk, kDt);
    EXPECT_FLOAT_EQ(eye.Measured(), dusk);
}

TEST(EyeAdaptation, TheMiddleThirdCountsTwice) {
    std::vector<float> grid(static_cast<size_t>(fx::kLumaWidth * fx::kLumaHeight), 0.0f);
    EXPECT_FLOAT_EQ(fx::LumaLogMean(grid, fx::kLumaWidth, fx::kLumaHeight), 0.0f);
    // The middle third of 24 x 14: columns 8..15, rows 5..8 (centres in [1/3, 2/3]) = 32 texels.
    int middle = 0;
    for (int y = 0; y < fx::kLumaHeight; ++y)
        for (int x = 0; x < fx::kLumaWidth; ++x) {
            const bool in = x >= 8 && x <= 15 && y >= 5 && y <= 8;
            grid[static_cast<size_t>(y * fx::kLumaWidth + x)] = in ? 1.0f : 0.0f;
            middle += in ? 1 : 0;
        }
    const float n = static_cast<float>(fx::kLumaWidth * fx::kLumaHeight);
    EXPECT_NEAR(fx::LumaLogMean(grid, fx::kLumaWidth, fx::kLumaHeight), 2.0f * middle / (n + middle), 1.0e-6f);
    // Not finite values are skipped; a short grid is 0.
    grid[0] = NAN;
    EXPECT_TRUE(std::isfinite(fx::LumaLogMean(grid, fx::kLumaWidth, fx::kLumaHeight)));
    EXPECT_EQ(fx::LumaLogMean(std::span<const float>(grid.data(), 10), fx::kLumaWidth, fx::kLumaHeight), 0.0f);
}
