module;

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>

module vortex.fx;

namespace vortex::fx {

    float LumaLogMean(std::span<const float> texels, int width, int height) {
        if (width <= 0 || height <= 0 || texels.size() < static_cast<size_t>(width) * static_cast<size_t>(height)) return 0.0f;
        double sum = 0.0, weights = 0.0;
        for (int y = 0; y < height; ++y) {
            // The texel's centre in 0..1: the middle third is [1/3, 2/3] (3 * centre in [1, 2]).
            const double cy = 3.0 * (y + 0.5) / height;
            for (int x = 0; x < width; ++x) {
                const float v = texels[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)];
                if (!std::isfinite(v)) continue;
                const double cx = 3.0 * (x + 0.5) / width;
                const double w = (cx >= 1.0 && cx <= 2.0 && cy >= 1.0 && cy <= 2.0) ? 2.0 : 1.0;
                sum += w * v;
                weights += w;
            }
        }
        return weights > 0.0 ? static_cast<float>(sum / weights) : 0.0f;
    }

    float TargetExposure(float logMean, const EyeAdaptationParams& params) {
        const float lo = std::max(params.minExposure, 1.0e-3f);
        const float hi = std::max(params.maxExposure, lo);
        if (!std::isfinite(logMean)) return std::clamp(1.0f, lo, hi);
        const float logTarget = std::log2(std::max(params.key, 1.0e-6f)) - params.alpha * logMean;
        return std::clamp(std::exp2(std::clamp(logTarget, -20.0f, 20.0f)), lo, hi);
    }

    void EyeAdaptation::Reset() { m_HasMeasure = false; }

    float EyeAdaptation::Step(float logMean, float dt) {
        if (!std::isfinite(logMean)) return m_Exposure;
        if (m_HasMeasure) {
            // A blast flash: one frame far brighter (or darker) than the last moves the measure by at most flashStops.
            const float stops = std::max(m_Params.flashStops, 0.0f);
            logMean = std::clamp(logMean, m_Measured - stops, m_Measured + stops);
        }
        m_Measured = logMean;
        m_Target = TargetExposure(logMean, m_Params);
        if (!m_HasMeasure) {
            m_HasMeasure = true;
            m_Exposure = m_Target;
            return m_Exposure;
        }
        // In log2 space: equal steps of brightness look equal. A higher target means the scene got darker.
        const float current = std::log2(std::max(m_Exposure, 1.0e-6f));
        const float target = std::log2(m_Target);
        const float tau = target > current ? m_Params.tauIntoDark : m_Params.tauIntoLight;
        const float k = tau > 0.0f ? 1.0f - std::exp(-std::max(dt, 0.0f) / tau) : 1.0f;
        m_Exposure = std::exp2(current + (target - current) * k);
        const float lo = std::max(m_Params.minExposure, 1.0e-3f);
        m_Exposure = std::clamp(m_Exposure, lo, std::max(m_Params.maxExposure, lo));
        return m_Exposure;
    }
}
