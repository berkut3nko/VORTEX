// How a cast looks (magic.md "Presentation"): the charge level and the look scale, the charge rune's strokes, size and
// cap, its release burst and the flames on a burning body. No GPU.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

import vortex.fx;

using vortex::fx::BodyFlames;
using vortex::fx::BurningBodyDesc;
using vortex::fx::ChargeLevel;
using vortex::fx::ChargeLookScale;
using vortex::fx::ChillLookScale;
using vortex::fx::ChargeRuneDesc;
using vortex::fx::kMaxRuneBurstParticles;
using vortex::fx::kMaxRuneParticles;
using vortex::fx::kRuneGrowth;
using vortex::fx::kRuneStrokes;
using vortex::fx::MakeChargeRune;
using vortex::fx::MakeRuneBurst;
using vortex::fx::ParticleDesc;
using vortex::fx::RuneRadius;
using vortex::fx::RuneStrokeProgress;

TEST(ChargeLook, LevelIsFullAfterTwoSecondsAndTheLookIsHalvedWhileCharging) {
    EXPECT_EQ(ChargeLevel(-1.0f), 0.0f);
    EXPECT_EQ(ChargeLevel(0.0f), 0.0f);
    EXPECT_FLOAT_EQ(ChargeLevel(1.0f), 0.5f);
    EXPECT_EQ(ChargeLevel(2.0f), 1.0f);
    EXPECT_EQ(ChargeLevel(9.0f), 1.0f);
    EXPECT_FLOAT_EQ(ChargeLookScale(true), 0.5f);
    EXPECT_EQ(ChargeLookScale(false), 1.0f);
}

// magic.md "Frost": the turn slows by the Chill's own cut, in sixteenths.
TEST(ChargeLook, AChillSlowsTheTurnByItsCut) {
    EXPECT_EQ(ChillLookScale(0), 1.0f);
    EXPECT_FLOAT_EQ(ChillLookScale(6), 10.0f / 16.0f);
    EXPECT_EQ(ChillLookScale(16), 0.0f);
    EXPECT_EQ(ChillLookScale(200), 0.0f);
}

TEST(ChargeRune, StrokesDrawInTurnAndTheWholeRuneStandsBeforeFullCharge) {
    EXPECT_EQ(RuneStrokeProgress(0.0f, 0), 0.0f);
    EXPECT_FLOAT_EQ(RuneStrokeProgress(0.35f, 0), 1.0f);
    EXPECT_EQ(RuneStrokeProgress(0.3f, 1), 0.0f);   // no glyph before the ring is whole
    for (uint32_t s = 0; s < kRuneStrokes; ++s) {
        SCOPED_TRACE(s);
        EXPECT_FLOAT_EQ(RuneStrokeProgress(0.95f, s), 1.0f);
        float last = 0.0f;
        for (float c = 0.0f; c <= 1.0f; c += 0.01f) {
            const float p = RuneStrokeProgress(c, s);
            EXPECT_GE(p, last);
            last = p;
        }
        // A stroke starts only when the one before it is done.
        if (s > 0)
            for (float c = 0.0f; c <= 1.0f; c += 0.01f)
                if (RuneStrokeProgress(c, s) > 0.0f) EXPECT_FLOAT_EQ(RuneStrokeProgress(c, s - 1), 1.0f);
    }
    EXPECT_EQ(RuneStrokeProgress(1.0f, kRuneStrokes), 0.0f);
}

TEST(ChargeRune, GrowsWithTheChargeAndPulsesOnlyWhenFull) {
    EXPECT_FLOAT_EQ(RuneRadius(0.3f, 0.0f, 0.37f), 0.3f);
    EXPECT_FLOAT_EQ(RuneRadius(0.3f, 0.5f, 0.37f), 0.3f * (1.0f + (kRuneGrowth - 1.0f) * 0.5f));
    float lo = 1.0e9f, hi = 0.0f;
    for (float t = 0.0f; t < 1.0f; t += 0.01f) {
        lo = std::min(lo, RuneRadius(0.3f, 1.0f, t));
        hi = std::max(hi, RuneRadius(0.3f, 1.0f, t));
    }
    EXPECT_GT(hi - lo, 0.02f);
    EXPECT_LE(hi, 0.3f * kRuneGrowth * 1.061f);
}

TEST(ChargeRune, EveryGlyphStaysUnderTheCapInItsPlaneAndGainsDotsWithTheCharge) {
    std::vector<ParticleDesc> out;
    const glm::vec3 facing = glm::normalize(glm::vec3(0.2f, -0.3f, -1.0f));
    for (uint8_t glyph = 0; glyph < 4; ++glyph) {
        SCOPED_TRACE(static_cast<int>(glyph));
        size_t last = 0;
        for (float c = 0.0f; c <= 1.0f; c += 0.05f) {
            ChargeRuneDesc d;
            d.centre = glm::dvec3(4.0, 2.0, -7.0);
            d.facing = facing * 3.0f;   // any length
            d.glyph = glyph;
            d.charge = c;
            d.seconds = c * 2.0f;
            MakeChargeRune(d, out);
            ASSERT_FALSE(out.empty());
            EXPECT_LE(out.size(), kMaxRuneParticles);
            // The pen leaves when a stroke is done, so allow one fewer than the last frame.
            EXPECT_GE(out.size() + 1, last);
            last = out.size();
            const float r = RuneRadius(d.radius, c, d.seconds);
            for (const ParticleDesc& p : out) {
                const glm::vec3 rel(p.position - d.centre);
                EXPECT_NEAR(glm::dot(rel, facing), 0.0f, 1.0e-4f);
                EXPECT_LE(glm::length(rel), r * 1.001f);
                EXPECT_GT(p.lifetime, 0.0f);
            }
        }
        EXPECT_GE(last, 38u);   // ring and glyph drawn whole
    }
}

TEST(ChargeRune, TheBurstGrowsWithTheChargeAndRepeatsForASeed) {
    std::vector<ParticleDesc> weak, full, again;
    ChargeRuneDesc d;
    d.charge = 0.0f;
    MakeRuneBurst(d, 3u, weak);
    d.charge = 1.0f;
    MakeRuneBurst(d, 3u, full);
    MakeRuneBurst(d, 3u, again);
    EXPECT_EQ(weak.size(), kMaxRuneBurstParticles / 4);
    EXPECT_EQ(full.size(), kMaxRuneBurstParticles);
    ASSERT_EQ(full.size(), again.size());
    for (size_t i = 0; i < full.size(); ++i) {
        EXPECT_EQ(full[i].velocity, again[i].velocity);
        EXPECT_GT(glm::dot(full[i].velocity, d.facing), 0.0f);   // it goes the way of the cast
    }
}

TEST(BodyFlames, RatesHoldOverASecondNoFrameBurstsAndNothingWithoutStrength) {
    BodyFlames flames;
    BurningBodyDesc d;
    d.feet = glm::dvec3(1.0, 5.0, 2.0);
    std::vector<ParticleDesc> out;
    size_t total = 0;
    for (int f = 0; f < 60; ++f) {
        flames.Emit(d, 1.0f / 60.0f, out);
        EXPECT_LE(out.size(), BodyFlames::kMaxPerFrame);
        total += out.size();
        for (const ParticleDesc& p : out) {
            const glm::dvec3 rel = p.position - d.feet;
            EXPECT_LE(std::sqrt(rel.x * rel.x + rel.z * rel.z), static_cast<double>(d.halfWidth) * 1.15 + 1.0e-4);
            EXPECT_GE(rel.y, 0.0);
            EXPECT_LE(rel.y, static_cast<double>(d.height) + 1.0e-4);
        }
    }
    const float rate = BodyFlames::kFlamesPerSecond + BodyFlames::kEmbersPerSecond + BodyFlames::kSmokePerSecond;
    EXPECT_NEAR(static_cast<float>(total), rate, 4.0f);
    flames.Emit(d, 2.0f, out);   // a long frame
    EXPECT_LE(out.size(), BodyFlames::kMaxPerFrame);
    BodyFlames none;
    d.strength = 0.0f;
    for (int f = 0; f < 60; ++f) {
        none.Emit(d, 1.0f / 60.0f, out);
        EXPECT_TRUE(out.empty());
    }
}
