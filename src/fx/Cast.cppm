module;

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

export module vortex.fx:cast;

import :particles;

// How a cast looks on the caster and on a burning body (docs/design/magic.md "Presentation"): the charge rune drawn in
// the air while a spell charges, its burst at the release, the look scale while charging and the flames on a burning
// body. Presentation only, GPU-free: the game feeds them plain values and emits their particles.
export namespace vortex::fx {

    /// @brief Seconds of holding that give a full charge.
    inline constexpr float kChargeSeconds = 2.0f;
    /// @brief The share of the mouse sensitivity while the own player charges.
    inline constexpr float kChargeLookScale = 0.5f;
    /// @brief The rune's strokes: stroke 0 is the ring, strokes 1-4 the element's glyph.
    inline constexpr uint32_t kRuneStrokes = 5;
    /// @brief Most particles one rune makes in one frame.
    inline constexpr uint32_t kMaxRuneParticles = 56;
    /// @brief Most particles one release burst makes.
    inline constexpr uint32_t kMaxRuneBurstParticles = 40;
    /// @brief The rune's radius at full charge over its radius at no charge.
    inline constexpr float kRuneGrowth = 1.3f;

    /// @brief The charge 0..1 after `heldSeconds` of holding (full at kChargeSeconds).
    float ChargeLevel(float heldSeconds);
    /// @brief The mouse sensitivity factor: kChargeLookScale while `charging`, else 1.
    float ChargeLookScale(bool charging);
    /// @brief The mouse sensitivity factor while chilled (magic.md "Frost"): (16 - slowQ) / 16, the walk's own cut; 1 at 0.
    float ChillLookScale(uint8_t slowQ);
    /// @brief How much of `stroke` is drawn at `charge`, 0..1. The ring draws over charge 0..0.35, then each glyph
    /// stroke over the next 0.15 in turn: the whole rune stands at 0.95.
    float RuneStrokeProgress(float charge, uint32_t stroke);
    /// @brief The rune's radius at `charge` and `seconds` of charging: `baseRadius` growing to kRuneGrowth times it,
    /// with a pulse of 6 % at three beats a second at full charge.
    float RuneRadius(float baseRadius, float charge, float seconds);

    /// @brief One rune in the air.
    struct ChargeRuneDesc {
        glm::dvec3 centre{0.0};                ///< metres
        glm::vec3 facing{0.0f, 0.0f, -1.0f};   ///< the aim: the rune's plane is at right angles to it
        glm::vec3 up{0.0f, 1.0f, 0.0f};        ///< the rune's up in its plane (any vector not along `facing`)
        glm::vec3 colour{1.0f};                ///< the element's linear colour
        uint8_t glyph = 0;                     ///< the element (sim::Element order): which glyph is drawn inside the ring
        float charge = 0.0f;                   ///< 0..1
        float seconds = 0.0f;                  ///< since the charge started (the ring turns, the full rune pulses)
        float radius = 0.3f;                   ///< metres at no charge
        float lifetime = 0.025f;               ///< seconds: one frame and a half (the rune is made again every frame)
    };

    /**
     * @brief The particles of one frame of a rune into `out` (cleared first): the drawn part of the ring and of each
     * glyph stroke, a bright pen at the stroke being drawn, a core that grows with the charge. At most
     * kMaxRuneParticles; every particle lies in the rune's plane within its radius. No allocation once `out` has grown.
     */
    void MakeChargeRune(const ChargeRuneDesc& desc, std::vector<ParticleDesc>& out);
    /**
     * @brief The rune bursting into the cast into `out` (cleared first): sparks thrown out of the ring in its plane and
     * forward along `facing`, more with more charge (a quarter of kMaxRuneBurstParticles at no charge). Deterministic
     * for a seed.
     */
    void MakeRuneBurst(const ChargeRuneDesc& desc, uint32_t seed, std::vector<ParticleDesc>& out);

    /// @brief A burning body: a standing cylinder from the feet up.
    struct BurningBodyDesc {
        glm::dvec3 feet{0.0};
        float height = 1.8f;
        float halfWidth = 0.3f;                ///< the particles start 0.85-1.15 times this far from the axis
        float strength = 1.0f;                 ///< 0..1: scales the rates (a burn that ends fades)
    };

    /**
     * @brief The flames, embers and smoke of one burning body, by rate: kFlamesPerSecond flame tongues over the body,
     * kEmbersPerSecond embers that rise, kSmokePerSecond puffs over the head; at most kMaxPerFrame a frame. Keeps the
     * part of a particle a frame did not emit for the next frame.
     */
    class BodyFlames {
    public:
        static constexpr float kFlamesPerSecond = 70.0f;
        static constexpr float kEmbersPerSecond = 12.0f;
        static constexpr float kSmokePerSecond = 5.0f;
        static constexpr uint32_t kMaxPerFrame = 8;

        /// @brief The particles of `dt` seconds into `out` (cleared first).
        void Emit(const BurningBodyDesc& desc, float dt, std::vector<ParticleDesc>& out);
        void Reset() { m_Carry[0] = m_Carry[1] = m_Carry[2] = 0.0f; }

    private:
        float m_Carry[3] = {0.0f, 0.0f, 0.0f};
        uint32_t m_State = 0x2c1b3c6du;
    };
}
