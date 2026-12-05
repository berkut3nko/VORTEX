// The casters' spoken calls (docs/design/audio.md "Cast calls"): a caster who casts fast speaks at most once per gap,
// a cast after the gap speaks by chance, a long quiet always ends with a line, and each caster has its own gap.
#include <gtest/gtest.h>

#include <cstdint>

import vortex.audio;

using namespace vortex::audio;

TEST(CastCalls, TheFirstCastSpeaksAndTheGapSilencesTheNext) {
    CastCalls calls;
    EXPECT_TRUE(calls.Cast(0, 10.0, 0.9f));   // a first cast speaks whatever the roll
    // Inside the shortest gap nothing speaks, even with the luckiest roll.
    for (double t = 10.1; t < 10.0 + CastCalls::kMinGapSeconds; t += 0.25) EXPECT_FALSE(calls.Cast(0, t, 0.0f)) << t;
    EXPECT_EQ(calls.Lines(), 1u);
}

TEST(CastCalls, ACastAfterTheGapSpeaksByTheRoll) {
    CastCalls calls;
    ASSERT_TRUE(calls.Cast(0, 0.0, 0.99f));                 // gap 4 + 0.99 * 2 = 5.98 s
    EXPECT_FALSE(calls.Cast(0, 5.9, 0.0f));                 // still inside it
    EXPECT_FALSE(calls.Cast(0, 6.5, CastCalls::kChance));  // after it, an unlucky roll
    EXPECT_TRUE(calls.Cast(0, 6.6, 0.0f));                  // a lucky one; gap 4 s
    EXPECT_FALSE(calls.Cast(0, 10.5, 0.0f));
    EXPECT_TRUE(calls.Cast(0, 10.7, 0.1f));
}

TEST(CastCalls, ALongQuietAlwaysEndsWithALine) {
    CastCalls calls;
    ASSERT_TRUE(calls.Cast(0, 0.0, 0.0f));
    EXPECT_FALSE(calls.Cast(0, 8.0, 0.9f));
    EXPECT_TRUE(calls.Cast(0, CastCalls::kAlwaysAfterSeconds, 0.9f));
}

TEST(CastCalls, EachCasterHasItsOwnGap) {
    CastCalls calls;
    EXPECT_TRUE(calls.Cast(0, 0.0, 0.5f));
    EXPECT_TRUE(calls.Cast(3, 0.5, 0.5f));   // another player's first cast
    EXPECT_FALSE(calls.Cast(0, 1.0, 0.0f));
    EXPECT_FALSE(calls.Cast(3, 1.0, 0.0f));
    calls.Reset();
    EXPECT_TRUE(calls.Cast(0, 1.5, 0.9f));   // forgotten: a first cast again
}

TEST(CastCalls, SpammingSpeaksAtMostOncePerShortestGap) {
    // 10 casts a second for a minute with every roll lucky: at most one line per kMinGapSeconds.
    CastCalls calls;
    for (int i = 0; i < 600; ++i) calls.Cast(0, i * 0.1, 0.0f);
    EXPECT_LE(calls.Lines(), static_cast<uint64_t>(60.0 / CastCalls::kMinGapSeconds) + 1);
    EXPECT_GE(calls.Lines(), 10u);
    EXPECT_EQ(calls.Casts(), 600u);
    // The same with rolls spread over [0, 1): about half the casts after a gap speak, so fewer lines.
    CastCalls spread;
    for (int i = 0; i < 600; ++i) spread.Cast(0, i * 0.1, static_cast<float>((i * 37) % 100) / 100.0f);
    EXPECT_LE(spread.Lines(), calls.Lines());
    EXPECT_GE(spread.Lines(), 5u);
}
