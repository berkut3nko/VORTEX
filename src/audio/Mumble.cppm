module;

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

export module vortex.audio:mumble;

// A villager's gibberish voice (docs/design/audio.md "Mumble"): the text of a dialogue line shows letter by letter, and
// short syllable sounds play with the letters, at a pitch of the speaker's own. Logic only; the game plays the syllables.
export namespace vortex::audio {

    /// @brief One speaker's voice: its pitch and how fast its text shows.
    struct MumbleVoice {
        float pitchSemitones = 0.0f;   ///< the speaker's base pitch
        float charsPerSecond = 45.0f;  ///< the letters shown a second
        uint32_t seed = 0;             ///< picks the syllables and their small pitch steps
    };

    /// @brief A voice from a speaker's id: the same id always gives the same voice, pitches from -4 to +5 semitones.
    MumbleVoice MumbleVoiceOf(std::string_view speakerId);

    /// @brief One syllable to play now.
    struct MumbleSyllable {
        uint32_t variant = 0;          ///< 0 .. variants - 1 of the syllable sound
        float pitchSemitones = 0.0f;   ///< the voice's pitch plus the syllable's step
    };

    /**
     * @brief Shows a text letter by letter and says when a syllable sounds.
     * @details Letters show at the voice's rate. A syllable sounds at the first letter of a word and then at every
     * kLettersPerSyllable-th letter of it, never closer than kMinGapSeconds to the one before. Spaces and punctuation are
     * silent; after '.', '!' or '?' the text waits kSentencePauseSeconds, after ',', ';' or ':' kCommaPauseSeconds. The
     * syllables of the word before a '?' go kQuestionLift semitones up. When the whole text shows, or after Stop or Finish,
     * no syllable sounds.
     */
    class Mumble {
    public:
        static constexpr uint32_t kLettersPerSyllable = 3;
        static constexpr float kMinGapSeconds = 0.06f;
        static constexpr float kSentencePauseSeconds = 0.28f;
        static constexpr float kCommaPauseSeconds = 0.12f;
        static constexpr float kQuestionLift = 3.0f;

        /// @brief Starts a new text (the one before ends). `variants`: how many syllable sounds there are (at least 1).
        void Start(std::string_view text, const MumbleVoice& voice, uint32_t variants);
        /// @brief Ends the text with nothing more shown or said.
        void Stop();
        /// @brief Shows the whole text at once, with no more syllables.
        void Finish();
        /// @brief Advances `dt` seconds; appends the syllables that sound in that time to `out`.
        void Update(float dt, std::vector<MumbleSyllable>& out);

        /// @brief The letters shown so far (bytes of the text).
        size_t Shown() const { return m_Shown; }
        size_t Length() const { return m_Text.size(); }
        /// @brief A text is showing and not yet whole.
        bool Speaking() const { return m_Active && m_Shown < m_Text.size(); }
        /// @brief Syllables said since construction.
        uint32_t Syllables() const { return m_Syllables; }

    private:
        std::string m_Text;
        MumbleVoice m_Voice;
        uint32_t m_Variants = 1;
        bool m_Active = false;
        size_t m_Shown = 0;
        float m_Clock = 0.0f;        ///< seconds until the next letter shows
        float m_SinceSyllable = 1.0f;
        uint32_t m_LetterInWord = 0;
        uint32_t m_Syllables = 0;
    };
}
