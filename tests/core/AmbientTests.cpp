// fx:ambient (ambient.md, [amb-1]..[amb-3]): the day cycle, the sky's look, the moon swap and the weather schedule.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <optional>

import vortex.fx;

using namespace vortex;

namespace {
    constexpr double kTick = 1.0 / 60.0;
    constexpr uint64_t kTicksPerDay = static_cast<uint64_t>(fx::kDayLengthSeconds * 60.0);
    float Luma(const glm::vec3& c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; }
}

TEST(DayCycle, StartIsAMorningAndTheDayRepeats) {
    for (uint32_t seed : {0u, 1u, 42u, 0xdeadbeefu}) {
        const float start = fx::DayStart(seed);
        EXPECT_GE(start, 0.30f);
        EXPECT_LT(start, 0.45f);
        EXPECT_FLOAT_EQ(fx::TimeOfDay(seed, 0, kTick), start);
        EXPECT_NEAR(fx::TimeOfDay(seed, kTicksPerDay, kTick), start, 1.0e-5f);
        EXPECT_NEAR(fx::TimeOfDay(seed, 1000 * kTicksPerDay + kTicksPerDay / 4, kTick), std::fmod(start + 0.25f, 1.0f), 1.0e-4f);
    }
    // Two sides with the same seed and tick agree to the bit.
    EXPECT_EQ(fx::TimeOfDay(7, 123456, kTick), fx::TimeOfDay(7, 123456, kTick));
}

TEST(DayCycle, SunRisesInTheEastIsHighAtNoonAndTheDayIsLongerThanTheNight) {
    const glm::vec3 noon = fx::SunDirectionAt(0.5f);
    EXPECT_NEAR(glm::length(noon), 1.0f, 1.0e-5f);
    EXPECT_NEAR(std::asin(noon.y), glm::radians(68.0f), 0.01f);
    EXPECT_GT(noon.z, 0.0f);   // in the south (z south) at the northern latitude
    EXPECT_LT(fx::SunDirectionAt(0.0f).y, 0.0f);
    EXPECT_GT(fx::SunDirectionAt(0.3f).x, 0.5f);    // morning: east
    EXPECT_LT(fx::SunDirectionAt(0.7f).x, -0.5f);   // evening: west
    int up = 0;
    for (int i = 0; i < 1000; ++i) up += fx::SunDirectionAt(static_cast<float>(i) / 1000.0f).y > 0.0f ? 1 : 0;
    EXPECT_NEAR(up / 1000.0, 0.64, 0.02);
}

TEST(DayCycle, TheMoonTakesOverAndTheLightIsContinuousAtTheSwitch) {
    const fx::WeatherLook clear = fx::WeatherOf(fx::WeatherKind::Clear);
    const fx::AmbientLook noon = fx::AmbientAt(0.5f, clear);
    const fx::AmbientLook midnight = fx::AmbientAt(0.0f, clear);
    EXPECT_FALSE(noon.moon);
    EXPECT_TRUE(midnight.moon);
    EXPECT_GT(midnight.lightDirection.y, 0.3f);   // the moon 22 degrees up at midnight
    EXPECT_GT(Luma(noon.lightRadiance), 2.0f);
    // The moon gives a few per cent of the sun's light: nights are dark, not black.
    const float ratio = Luma(midnight.lightRadiance) / Luma(noon.lightRadiance);
    EXPECT_GT(ratio, 0.01f);
    EXPECT_LT(ratio, 0.08f);
    EXPECT_GT(midnight.exposureScale, 2.0f);
    EXPECT_FLOAT_EQ(noon.exposureScale, 1.0f);
    // No jump of light anywhere in the day: a step of 1/2000 of a day changes the radiance by little.
    float last = Luma(fx::AmbientAt(0.0f, clear).lightRadiance);
    for (int i = 1; i <= 2000; ++i) {
        const float now = Luma(fx::AmbientAt(static_cast<float>(i) / 2000.0f, clear).lightRadiance);
        EXPECT_LT(std::abs(now - last), 0.06f) << "at " << i;
        last = now;
    }
}

TEST(DayCycle, StarsOnlyAtNightAndCloudsHideThem) {
    const fx::WeatherLook clear = fx::WeatherOf(fx::WeatherKind::Clear);
    EXPECT_EQ(fx::AmbientAt(0.5f, clear).stars, 0.0f);
    EXPECT_GT(fx::AmbientAt(0.0f, clear).stars, 0.8f);
    EXPECT_LT(fx::AmbientAt(0.0f, fx::WeatherOf(fx::WeatherKind::Rain)).stars, 0.5f);
    // The star field turns once a day.
    EXPECT_NEAR(fx::AmbientAt(0.25f, clear).starTurn, 0.5f * 3.14159265f, 1.0e-4f);
}

TEST(DayCycle, TimeOfDayNames) {
    EXPECT_FLOAT_EQ(*fx::ParseTimeOfDay("noon"), 0.5f);
    EXPECT_FLOAT_EQ(*fx::ParseTimeOfDay("6"), 0.25f);
    EXPECT_FLOAT_EQ(*fx::ParseTimeOfDay("24"), 0.0f);
    EXPECT_TRUE(fx::ParseTimeOfDay("dusk").has_value());
    EXPECT_LT(fx::SunDirectionAt(*fx::ParseTimeOfDay("dusk")).y, 0.06f);   // dusk and dawn: the sun at the horizon
    EXPECT_GT(fx::SunDirectionAt(*fx::ParseTimeOfDay("dusk")).y, 0.0f);
    EXPECT_NEAR(fx::SunDirectionAt(*fx::ParseTimeOfDay("dawn")).y, fx::SunDirectionAt(*fx::ParseTimeOfDay("dusk")).y, 1.0e-4f);
    EXPECT_FALSE(fx::ParseTimeOfDay("25").has_value());
    EXPECT_FALSE(fx::ParseTimeOfDay("tea").has_value());
}

TEST(Weather, ScheduleIsSeededStartsClearAndHasEveryKind) {
    EXPECT_EQ(fx::WeatherSlotKind(5, 0), fx::WeatherKind::Clear);
    int counts[4] = {};
    for (int64_t slot = 1; slot <= 4000; ++slot) {
        const fx::WeatherKind k = fx::WeatherSlotKind(99, slot);
        ASSERT_LT(static_cast<int>(k), 4);
        ++counts[static_cast<int>(k)];
    }
    EXPECT_NEAR(counts[0] / 4000.0, 0.40, 0.03);
    EXPECT_NEAR(counts[1] / 4000.0, 0.25, 0.03);
    EXPECT_NEAR(counts[2] / 4000.0, 0.20, 0.03);
    EXPECT_NEAR(counts[3] / 4000.0, 0.15, 0.03);
    // Another seed gives another schedule.
    int same = 0;
    for (int64_t slot = 1; slot <= 200; ++slot) same += fx::WeatherSlotKind(1, slot) == fx::WeatherSlotKind(2, slot) ? 1 : 0;
    EXPECT_LT(same, 120);
}

TEST(Weather, SlotsBlendOverTheFirstMinuteAndHoldAfterIt) {
    const uint32_t seed = 3;
    // Find a slot whose kind differs from the one before.
    int64_t slot = 1;
    while (fx::WeatherSlotKind(seed, slot) == fx::WeatherSlotKind(seed, slot - 1)) ++slot;
    const fx::WeatherLook before = fx::WeatherOf(fx::WeatherSlotKind(seed, slot - 1));
    const fx::WeatherLook after = fx::WeatherOf(fx::WeatherSlotKind(seed, slot));
    const auto at = [&](double seconds) { return fx::WeatherAt(seed, static_cast<uint64_t>(std::llround(seconds * 60.0)), kTick); };
    const double start = static_cast<double>(slot) * fx::kWeatherSlotSeconds;
    EXPECT_FLOAT_EQ(at(start - 1.0).cover, before.cover);
    EXPECT_NEAR(at(start).cover, before.cover, 1.0e-4f);
    const float mid = at(start + 30.0).cover;
    EXPECT_GE(mid, std::min(before.cover, after.cover) - 1.0e-5f);
    EXPECT_LE(mid, std::max(before.cover, after.cover) + 1.0e-5f);
    EXPECT_FLOAT_EQ(at(start + 61.0).cover, after.cover);
    EXPECT_EQ(at(start + 61.0).kind, after.kind);
    // The cover never jumps from tick to tick.
    float last = at(start - 0.5).cover;
    for (int i = 0; i < 70 * 60; ++i) {
        const float now = fx::WeatherAt(seed, static_cast<uint64_t>(start * 60.0) + i, kTick).cover;
        EXPECT_LT(std::abs(now - last), 0.01f);
        last = now;
    }
}

TEST(Weather, RainGreysTheSkyAndThickensTheFog) {
    const fx::AmbientLook clear = fx::AmbientAt(0.5f, fx::WeatherOf(fx::WeatherKind::Clear));
    const fx::AmbientLook rain = fx::AmbientAt(0.5f, fx::WeatherOf(fx::WeatherKind::Rain));
    EXPECT_LT(Luma(rain.lightRadiance), 0.5f * Luma(clear.lightRadiance));
    const auto saturation = [](const glm::vec3& c) { return std::max(c.x, std::max(c.y, c.z)) - std::min(c.x, std::min(c.y, c.z)); };
    EXPECT_LT(saturation(rain.zenith), 0.5f * saturation(clear.zenith));
    EXPECT_GT(rain.fogFactor, clear.fogFactor);
    EXPECT_GT(fx::AmbientAt(0.5f, fx::WeatherOf(fx::WeatherKind::Fog)).fogFactor, rain.fogFactor);
    EXPECT_EQ(fx::ParseWeather("snow"), fx::WeatherKind::Snow);
    EXPECT_TRUE(fx::WeatherOf(fx::WeatherKind::Snow).snow);
    EXPECT_FALSE(fx::ParseWeather("hail").has_value());
}
