module;

#include <cstdint>
#include <vector>

export module vortex.audio:calls;

// The casters' spoken calls (docs/design/audio.md "Cast calls"): which casts say their spell's voice line, so that a
// player who casts fast does not shout every cast. Logic only; the game plays the line (the other cast sounds always).
export namespace vortex::audio {

    /**
     * @brief Decides per caster which casts speak.
     * @details The first cast of a caster speaks. After a line the caster is quiet for a gap of kMinGapSeconds to
     * kMaxGapSeconds; a cast in the gap is silent. A cast after the gap speaks with chance kChance, and always when
     * the caster's last line is kAlwaysAfterSeconds old or older. One roll decides a cast: `roll < kChance` speaks,
     * and the same roll, scaled to [0, 1), picks the gap that follows. Deterministic for the same rolls; no allocation
     * once every caster was seen.
     */
    class CastCalls {
    public:
        static constexpr float kMinGapSeconds = 4.0f;
        static constexpr float kMaxGapSeconds = 6.0f;
        static constexpr float kChance = 0.5f;
        static constexpr float kAlwaysAfterSeconds = 12.0f;

        /// @brief A cast of `caster` (any key: the game uses 0 for the own player, slot + 1 for the others) at `now`
        /// seconds of one steady clock; `roll` uniform in [0, 1). True: play the spell's voice line.
        bool Cast(uint32_t caster, double now, float roll);
        /// @brief Forgets every caster (a new session or world): the next cast of each speaks.
        void Reset() { m_Casters.clear(); }

        /// @brief Casts seen and lines spoken since construction.
        uint64_t Casts() const { return m_Casts; }
        uint64_t Lines() const { return m_Lines; }

    private:
        struct Caster {
            uint32_t key = 0;
            double lastLine = 0.0;   ///< when its last line started
            double quietUntil = 0.0; ///< the end of the gap after it
        };
        std::vector<Caster> m_Casters;
        uint64_t m_Casts = 0;
        uint64_t m_Lines = 0;
    };
}
