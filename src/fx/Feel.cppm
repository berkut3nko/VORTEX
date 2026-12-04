module;

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <vector>

export module vortex.fx:feel;

import :particles;

// How a fight feels on the screen (docs/design/fx-budget.md "Combat feel"): the damage vignette, the hit marker and the
// dispersion burst of a spell's impact. Presentation only, GPU-free: the game feeds them and draws their samples.
export namespace vortex::fx {

    /// @brief What the present pass draws this frame: a red edge `strength` 0..1, stronger towards `direction`
    /// (screen space, x right, y down, unit or zero) by `directionShare` 0..1.
    struct VignetteSample {
        float strength = 0.0f;
        glm::vec2 direction{0.0f};
        float directionShare = 0.0f;
    };

    /**
     * @brief The red screen edge of the own damage: a pulse per hit, larger for a larger hit, and a faint edge that stays
     * while health is low.
     * @details A pulse rises in kRiseSeconds to its peak, then decays with kDecaySeconds; a hit during a pulse adds to
     * it, never above 1. The peak is kMinPeak for the smallest hit and 1 for a hit of kFullHitShare of the maximum
     * health. Under kLowHealthShare of the maximum health the edge keeps a floor of at most kLowHealthFloor that beats
     * slowly; a dead player has no floor (the pulse of the killing hit still fades out). A hit with a known source turns the pulse towards it.
     */
    class DamageVignette {
    public:
        static constexpr float kRiseSeconds = 0.05f;
        static constexpr float kDecaySeconds = 0.32f;
        static constexpr float kMinPeak = 0.35f;
        static constexpr float kFullHitShare = 0.4f;
        static constexpr float kLowHealthShare = 0.35f;
        static constexpr float kLowHealthFloor = 0.3f;
        static constexpr float kDirectionShare = 0.75f;

        /// @brief The own player lost `amount` health of `maxHealth` at `seconds`. `from`: the horizontal direction from
        /// the player to the damage's source in world x / z (any length; zero or none: no direction).
        void Hurt(float amount, float maxHealth, double seconds, std::optional<glm::vec2> from = std::nullopt);
        /// @brief The own health now (the low-health floor); `dead` clears the edge.
        void SetHealth(float health, float maxHealth, bool dead);
        /// @brief The edge at `seconds` for a camera of `yaw` (radians; 0 looks down -z, as graphics::Camera).
        VignetteSample Sample(double seconds, float yaw) const;
        /// @brief The pulse part alone at `seconds` (0..1).
        float Pulse(double seconds) const;

        uint32_t Pulses() const { return m_Pulses; }
        /// @brief The largest pulse peak so far.
        float PeakSoFar() const { return m_PeakSoFar; }

    private:
        double m_At = -1.0e9;
        float m_Peak = 0.0f;
        glm::vec2 m_From{0.0f};
        bool m_HasFrom = false;
        float m_Floor = 0.0f;
        uint32_t m_Pulses = 0;
        float m_PeakSoFar = 0.0f;
    };

    /// @brief The hit marker this frame: `scale` 1 for a hit, larger for a kill (and a short pop at the start).
    struct HitMarkerSample {
        bool visible = false;
        bool kill = false;
        float alpha = 0.0f;
        float scale = 1.0f;
    };

    /**
     * @brief The X at the crosshair when the own damage lands: kHitSeconds for a hit, kKillSeconds and larger for a
     * kill. A hit while a kill shows does not cut the kill short.
     */
    class HitMarker {
    public:
        static constexpr float kHitSeconds = 0.22f;
        static constexpr float kKillSeconds = 0.5f;
        static constexpr float kKillScale = 1.6f;

        void Hit(double seconds);
        void Kill(double seconds);
        HitMarkerSample Sample(double seconds) const;

        uint32_t Hits() const { return m_Hits; }
        uint32_t Kills() const { return m_Kills; }

    private:
        double m_At = -1.0e9;
        bool m_Kill = false;
        uint32_t m_Hits = 0, m_Kills = 0;
    };

    /// @brief How a spell's impact spreads (one per sim::Element, in its order).
    enum class DispersionStyle : uint8_t {
        Metal = 0,      ///< fast sparks in a cone round the normal, falling, gone at the first contact
        Thermal = 1,    ///< embers over the surface, rising slowly
        Pressure = 2,   ///< a ring of dust along the surface, slowed by the air
        Frost = 3,      ///< ice shards in a wide cone, falling and bouncing
    };

    /// @brief Most particles one dispersion burst makes (fx-budget.md "Combat feel").
    inline constexpr uint32_t kMaxDispersionParticles = 28;
    /// @brief The largest DispersionDesc::scale (a full charge on a body) and the particles a burst makes at it.
    inline constexpr float kMaxDispersionScale = 1.5f;
    inline constexpr uint32_t kMaxScaledDispersionParticles = 42;

    struct DispersionDesc {
        glm::dvec3 position{0.0};            ///< the hit point, metres
        glm::vec3 normal{0.0f, 1.0f, 0.0f};  ///< the hit surface's normal (any length; zero: up)
        glm::vec3 colour{1.0f};              ///< the element's linear colour
        DispersionStyle style = DispersionStyle::Pressure;
        float strength = 1.0f;               ///< 0.25..1: the share of kMaxDispersionParticles
        float scale = 1.0f;                  ///< 1..kMaxDispersionScale: more, faster and larger particles (a charged cast, a hit on a body)
    };

    /**
     * @brief The particles of one burst into `out` (cleared first): at most kMaxDispersionParticles times the scale
     * (kMaxScaledDispersionParticles at most), every velocity on
     * the normal's side (the Pressure ring along the surface). Deterministic for a seed; no allocation once `out` has grown.
     */
    void MakeDispersion(const DispersionDesc& desc, uint32_t seed, std::vector<ParticleDesc>& out);
    /// @brief MakeDispersion, then emits them. Returns the number the pool took.
    uint32_t EmitDispersion(ParticleSystem& particles, const DispersionDesc& desc, uint32_t seed);
}
