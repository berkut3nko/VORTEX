module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

export module vortex.fx:fog;

// Fog of docs/design/fog.md stage 1: the region styles and the blast-dust puffs. Presentation only and GPU-free:
// the renderer gets the puff records, nothing in the simulation reads them.
export namespace vortex::fx {

    /// @brief One puff on the GPU (std430, 48 bytes). Mirrors `VxFogPuff` in shaders/include/common.glsl.
    struct GpuFogPuff {
        glm::vec4 centerRadius{0.0f};   ///< xyz render space (m), w radius (m)
        glm::vec4 colorDensity{0.0f};   ///< rgb linear colour, w density at the centre (1/m)
        glm::vec4 pixelRect{0.0f};      ///< x0, y0, x1, y1 in render pixels (gl_FragCoord); x1 <= x0: none
    };
    static_assert(sizeof(GpuFogPuff) == 48);

    /// @brief A region's fog style (fog.md "Density sources").
    enum class FogStyleId : uint8_t { Default = 0, Fen = 1, Clear = 2 };

    /// @brief The ground mist of a style: d0 below its base, e^(-k h) above it, and the cap of the added density.
    struct FogStyle {
        float mistDensity = 0.0f;        ///< d0 (1/m)
        float mistFalloff = 0.3f;        ///< k (1/m)
        float mistBaseAboveSea = 1.0f;   ///< the mist base above the region's sea level (m)
        float addMax = 0.0f;             ///< largest added density (1/m)
    };

    /// @brief The style table (fog.md "Density sources", the style table).
    FogStyle FogStyleOf(FogStyleId id);
    /// @brief "default", "fen" or "clear"; std::nullopt for any other name.
    std::optional<FogStyleId> ParseFogStyle(std::string_view name);
    std::string_view FogStyleName(FogStyleId id);

    /**
     * @brief Blast-dust puffs (fog.md "Rendering", stage 1): 8 slots in closed form, presentation only.
     * @details A puff grows from 1.5 x the blast radius to 1.6 times that over its 2.5 s, fades in over 0.2 s and out
     * from 0.5 s to 2.5 s; its density makes a fresh puff's centre chord an optical depth of 1. When all slots are
     * live the oldest (smallest birth time, ties the lowest slot) is replaced.
     */
    class FogPuffs {
    public:
        static constexpr uint32_t kSlots = 8;
        static constexpr float kLifetime = 2.5f;

        /// @brief A puff for a blast of `blastRadius` (m) at `center` (world), born at `time` (s). A non-finite
        /// centre or a radius that is not above 0 is ignored.
        void Add(const glm::dvec3& center, float blastRadius, double time);
        /// @brief Frees the puffs with `time - born >= kLifetime`.
        void Update(double time);
        /// @brief Frees every puff (a new world).
        void Clear();
        uint32_t Alive() const;
        uint32_t MaxAlive() const { return m_MaxAlive; }   ///< most live puffs after any Add or Update
        uint64_t Added() const { return m_Added; }
        uint64_t Replaced() const { return m_Replaced; }   ///< Adds that took the oldest live slot

        /**
         * @brief The GPU records of the live puffs that may be on screen, oldest first, with their pixel rectangles.
         * @param viewProj render space -> clip without jitter (reverse-Z or not: only x, y and w are read).
         * @param cameraRender the camera in render space; `renderSize` in pixels; `time` in seconds.
         */
        void Build(const glm::dvec3& renderOrigin, const glm::mat4& viewProj, const glm::vec3& cameraRender, glm::vec2 renderSize,
                   double time, std::vector<GpuFogPuff>& out) const;

        /// @brief The radius (m) of a puff of a blast of `blastRadius` at age `t` (s).
        static float RadiusAt(float blastRadius, float t);
        /// @brief Its strength 0..1 at age `t`: fade in over 0.2 s, out from 0.5 s to 2.5 s.
        static float StrengthAt(float t);

    private:
        struct Slot {
            glm::dvec3 center{0.0};
            float blastRadius = 0.0f;
            double born = 0.0;
            bool live = false;
        };
        std::array<Slot, kSlots> m_Slots{};
        uint32_t m_MaxAlive = 0;
        uint64_t m_Added = 0;
        uint64_t m_Replaced = 0;
    };
}
