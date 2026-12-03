// A villager's mumble (docs/design/audio.md "Mumble"): letters show at the voice's rate, syllables sound with words and
// stop when the line is whole, a speaker always has the same voice.
#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <vector>

import vortex.audio;

using namespace vortex::audio;

namespace {
    /// Runs `m` at 60 frames a second for `seconds`; returns every syllable.
    std::vector<MumbleSyllable> SpeakFor(Mumble& m, float seconds) {
        std::vector<MumbleSyllable> out;
        for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f) m.Update(1.0f / 60.0f, out);
        return out;
    }

    MumbleVoice Plain() {
        MumbleVoice v;
        v.charsPerSecond = 40.0f;
        v.seed = 1;
        return v;
    }
}

TEST(Mumble, LettersShowAtTheVoicesRateAndTheLineEnds) {
    Mumble m;
    const std::string text = "Hello there traveller";   // 21 letters, no pause
    m.Start(text, Plain(), 8);
    EXPECT_TRUE(m.Speaking());
    SpeakFor(m, 0.25f);
    EXPECT_NEAR(static_cast<double>(m.Shown()), 10.0, 1.5);
    SpeakFor(m, 1.0f);
    EXPECT_EQ(m.Shown(), text.size());
    EXPECT_FALSE(m.Speaking());
}

TEST(Mumble, SyllablesFollowWordsAndStopWhenTheLineIsWhole) {
    Mumble m;
    m.Start("Hello there traveller", Plain(), 8);
    const std::vector<MumbleSyllable> said = SpeakFor(m, 2.0f);
    // Hello: 2 (H, l), there: 2 (t, r), traveller: 3 (t, v, l); 7 at most, the gap may drop one.
    EXPECT_GE(said.size(), 5u);
    EXPECT_LE(said.size(), 7u);
    for (const MumbleSyllable& s : said) EXPECT_LT(s.variant, 8u);
    const uint32_t total = m.Syllables();
    EXPECT_TRUE(SpeakFor(m, 1.0f).empty());
    EXPECT_EQ(m.Syllables(), total);
}

TEST(Mumble, PunctuationIsSilentAndPauses) {
    Mumble fast, paused;
    fast.Start("ab cd ef gh", Plain(), 4);
    paused.Start("ab. cd. ef. gh", Plain(), 4);
    SpeakFor(fast, 0.3f);
    SpeakFor(paused, 0.3f);
    // Three sentence pauses of 0.28 s: the paused text is still at its second word.
    EXPECT_EQ(fast.Shown(), 11u);
    EXPECT_LT(paused.Shown(), 8u);
    Mumble dots;
    dots.Start("... !!! ,,,", Plain(), 4);
    EXPECT_TRUE(SpeakFor(dots, 5.0f).empty());
    EXPECT_FALSE(dots.Speaking());
}

TEST(Mumble, StopAndFinishEndTheSyllables) {
    Mumble m;
    m.Start("A long line of words to say", Plain(), 4);
    SpeakFor(m, 0.1f);
    m.Finish();
    EXPECT_FALSE(m.Speaking());
    EXPECT_EQ(m.Shown(), m.Length());
    EXPECT_TRUE(SpeakFor(m, 1.0f).empty());
    m.Start("Another line", Plain(), 4);
    SpeakFor(m, 0.05f);
    m.Stop();
    EXPECT_FALSE(m.Speaking());
    EXPECT_TRUE(SpeakFor(m, 1.0f).empty());
}

TEST(Mumble, AQuestionGoesUp) {
    Mumble ask, tell;
    ask.Start("Ok?", Plain(), 4);
    tell.Start("Ok.", Plain(), 4);
    const std::vector<MumbleSyllable> a = SpeakFor(ask, 1.0f), t = SpeakFor(tell, 1.0f);
    ASSERT_EQ(a.size(), 1u);
    ASSERT_EQ(t.size(), 1u);
    EXPECT_FLOAT_EQ(a[0].pitchSemitones - t[0].pitchSemitones, Mumble::kQuestionLift);
    EXPECT_EQ(a[0].variant, t[0].variant);
}

TEST(Mumble, ASpeakerAlwaysHasTheSameVoiceAndSpeakersDiffer) {
    const MumbleVoice smith = MumbleVoiceOf("smith"), again = MumbleVoiceOf("smith");
    EXPECT_EQ(smith.pitchSemitones, again.pitchSemitones);
    EXPECT_EQ(smith.seed, again.seed);
    bool differ = false;
    for (const char* id : {"innkeeper", "guard", "trader_1", "trader_2", "villager_1", "villager_2"}) {
        const MumbleVoice v = MumbleVoiceOf(id);
        EXPECT_GE(v.pitchSemitones, -4.0f);
        EXPECT_LE(v.pitchSemitones, 5.0f);
        EXPECT_GE(v.charsPerSecond, 40.0f);
        differ = differ || v.pitchSemitones != smith.pitchSemitones;
    }
    EXPECT_TRUE(differ);
}
