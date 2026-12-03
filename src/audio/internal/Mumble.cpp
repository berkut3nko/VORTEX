module;

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

module vortex.audio;

namespace vortex::audio {

    namespace {
        uint32_t Mix(uint32_t x) {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        /// A letter of a word: ASCII letters and digits, and the lead byte of a UTF-8 sequence.
        bool IsLetter(char c) {
            const auto u = static_cast<unsigned char>(c);
            return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || u >= 0xC0;
        }

        char Lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
    }

    MumbleVoice MumbleVoiceOf(std::string_view speakerId) {
        uint32_t h = 2166136261u;   // FNV-1a
        for (const char c : speakerId) {
            h ^= static_cast<unsigned char>(c);
            h *= 16777619u;
        }
        h = Mix(h);
        MumbleVoice v;
        v.pitchSemitones = -4.0f + static_cast<float>(h % 10u);
        v.charsPerSecond = 42.0f + static_cast<float>((h >> 8) % 8u);
        v.seed = h;
        return v;
    }

    void Mumble::Start(std::string_view text, const MumbleVoice& voice, uint32_t variants) {
        m_Text.assign(text);
        m_Voice = voice;
        m_Variants = variants > 0 ? variants : 1;
        m_Active = true;
        m_Shown = 0;
        m_Clock = 0.0f;
        m_SinceSyllable = 1.0f;
        m_LetterInWord = 0;
    }

    void Mumble::Stop() {
        m_Active = false;
        m_Text.clear();
        m_Shown = 0;
    }

    void Mumble::Finish() { m_Shown = m_Text.size(); }

    void Mumble::Update(float dt, std::vector<MumbleSyllable>& out) {
        if (!Speaking() || !(dt > 0.0f)) return;
        const float letter = 1.0f / (m_Voice.charsPerSecond > 1.0f ? m_Voice.charsPerSecond : 1.0f);
        m_SinceSyllable += dt;
        m_Clock -= dt;
        while (m_Clock <= 0.0f && m_Shown < m_Text.size()) {
            const char c = m_Text[m_Shown++];
            float wait = letter;
            if (IsLetter(c)) {
                if (m_LetterInWord % kLettersPerSyllable == 0 && m_SinceSyllable >= kMinGapSeconds) {
                    const uint32_t h = Mix(m_Voice.seed ^ (static_cast<uint32_t>(static_cast<unsigned char>(Lower(c))) * 0x9e3779b9u));
                    MumbleSyllable s;
                    s.variant = h % m_Variants;
                    // A step of -1, -0.5, 0, +0.5 or +1 semitone by the letter.
                    s.pitchSemitones = m_Voice.pitchSemitones + 0.5f * (static_cast<float>((h >> 12) % 5u) - 2.0f);
                    // The word before a '?' asks: its syllables go up.
                    size_t end = m_Shown;
                    while (end < m_Text.size() && IsLetter(m_Text[end])) ++end;
                    if (end < m_Text.size() && m_Text[end] == '?') s.pitchSemitones += kQuestionLift;
                    out.push_back(s);
                    ++m_Syllables;
                    m_SinceSyllable = 0.0f;
                }
                ++m_LetterInWord;
            } else {
                m_LetterInWord = 0;
                if (c == '.' || c == '!' || c == '?') wait += kSentencePauseSeconds;
                else if (c == ',' || c == ';' || c == ':') wait += kCommaPauseSeconds;
            }
            m_Clock += wait;
        }
    }
}
