module;

#include <cstddef>
#include <span>

export module vortex.fx:eye;

// Eye adaptation (docs/design/exposure.md "Eye adaptation", [eye-2]): the CPU half. The renderer's `luma` pass averages
// the TAA output into a small grid of log2 luminance; this turns the grid into a target exposure with partial
// compensation and follows it slowly into the dark and quickly into the light. Presentation only and GPU-free.
export namespace vortex::fx {

    /// @brief The luma grid the renderer reads back (exposure.md "Measure"): 24 x 14 texels of log2 luminance.
    inline constexpr int kLumaWidth = 24;
    inline constexpr int kLumaHeight = 14;

    struct EyeAdaptationParams {
        /// The exposure a scene of log2 mean luminance 0 (L = 1) gets; `target = key / L^alpha`. key and alpha are fitted
        /// to the measured views (exposure.md "Target"): noon over the land (log2 L -0.58) gets x1.0 and the night
        /// valley (-5.74) x2.4, the exposures the game had without adaptation; the unlit night cave (-8.07) gets x3.6.
        float key = 0.9f;
        float alpha = 0.25f;          ///< partial compensation: a scene 10x darker gets 10^0.25 = 1.8x more exposure
        float minExposure = 0.5f;
        float maxExposure = 4.0f;
        float tauIntoDark = 2.5f;     ///< s: the exposure rises slowly (going into the dark)
        float tauIntoLight = 0.4f;    ///< s: the exposure falls quickly (going into the light)
        float flashStops = 2.0f;      ///< a frame's measure is clamped to this many stops of the previous frame's
    };

    /// @brief The weighted mean of a `width` x `height` grid of log2 luminance (row-major): the texels whose centre lies
    /// in the middle third of the screen (both ways) count twice. Values that are not finite are skipped; 0 for none.
    float LumaLogMean(std::span<const float> texels, int width, int height);

    /// @brief The exposure a scene of log2 mean luminance `logMean` wants: key / 2^(alpha * logMean), clamped.
    float TargetExposure(float logMean, const EyeAdaptationParams& params);

    /**
     * @brief The followed exposure. Step once per frame with the frame's measure; the first measure after a Reset is
     * taken at once (no fade at the start or after a teleport).
     */
    class EyeAdaptation {
    public:
        explicit EyeAdaptation(const EyeAdaptationParams& params = {}) : m_Params(params) {}

        const EyeAdaptationParams& Params() const { return m_Params; }
        void SetParams(const EyeAdaptationParams& params) { m_Params = params; }

        /// @brief Forgets the measure; the next Step takes its target at once.
        void Reset();
        /// @brief One frame of `dt` seconds with the measured log2 mean luminance; returns the new exposure.
        float Step(float logMean, float dt);

        float Exposure() const { return m_Exposure; }
        /// @brief The target of the last Step (after the flash clamp).
        float Target() const { return m_Target; }
        /// @brief The last measure after the flash clamp (log2 luminance).
        float Measured() const { return m_Measured; }
        bool HasMeasure() const { return m_HasMeasure; }

    private:
        EyeAdaptationParams m_Params;
        float m_Exposure = 1.0f;
        float m_Target = 1.0f;
        float m_Measured = 0.0f;
        bool m_HasMeasure = false;
    };
}
