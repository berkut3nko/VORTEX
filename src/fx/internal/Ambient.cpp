module;

#include <glm/glm.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

module vortex.fx;

namespace vortex::fx {

    namespace {
        constexpr float kTwoPi = 6.28318530718f;
        constexpr float kLatitude = 0.785398f;      // 45 degrees
        constexpr float kDeclination = 0.401426f;   // 23 degrees

        uint32_t Mix32(uint32_t h) {
            h ^= h >> 16;
            h *= 0x7feb352du;
            h ^= h >> 15;
            h *= 0x846ca68bu;
            h ^= h >> 16;
            return h;
        }

        float Smooth(float e0, float e1, float x) {
            const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        float Luminance(const glm::vec3& c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; }

        /// The sky keys by the sun's elevation (sine): night, twilight, golden hour, day.
        struct SkyKey {
            float elevation;
            glm::vec3 zenith, horizon, ground, sun;
        };
        constexpr SkyKey kKeys[] = {
            {-0.18f, {0.004f, 0.007f, 0.020f}, {0.016f, 0.022f, 0.044f}, {0.008f, 0.008f, 0.011f}, {1.0f, 0.62f, 0.32f}},
            {-0.04f, {0.050f, 0.070f, 0.180f}, {0.420f, 0.240f, 0.220f}, {0.050f, 0.045f, 0.045f}, {1.0f, 0.62f, 0.32f}},
            {0.08f, {0.140f, 0.240f, 0.480f}, {0.850f, 0.550f, 0.320f}, {0.140f, 0.120f, 0.100f}, {1.0f, 0.62f, 0.32f}},
            {0.35f, {0.180f, 0.360f, 0.720f}, {0.620f, 0.740f, 0.860f}, {0.200f, 0.190f, 0.180f}, {1.0f, 0.96f, 0.88f}},
        };

        SkyKey SkyAt(float e) {
            constexpr int n = static_cast<int>(sizeof(kKeys) / sizeof(kKeys[0]));
            if (e <= kKeys[0].elevation) return kKeys[0];
            for (int i = 1; i < n; ++i) {
                if (e <= kKeys[i].elevation) {
                    const SkyKey& a = kKeys[i - 1];
                    const SkyKey& b = kKeys[i];
                    const float w = (e - a.elevation) / (b.elevation - a.elevation);
                    return {e, glm::mix(a.zenith, b.zenith, w), glm::mix(a.horizon, b.horizon, w), glm::mix(a.ground, b.ground, w),
                            glm::mix(a.sun, b.sun, w)};
                }
            }
            return kKeys[n - 1];
        }
    }

    float DayStart(uint32_t seed) { return 0.30f + 0.15f * static_cast<float>(Mix32(seed ^ 0xa3b1c2d4u) >> 8) * (1.0f / 16777216.0f); }

    float TimeOfDay(uint32_t seed, uint64_t tick, double tickSeconds) {
        // Whole days first, so a long session keeps the double's precision.
        const double seconds = static_cast<double>(tick) * tickSeconds;
        const double days = std::fmod(seconds / kDayLengthSeconds, 1.0);
        double f = static_cast<double>(DayStart(seed)) + days;
        f -= std::floor(f);
        return std::clamp(static_cast<float>(f), 0.0f, std::nextafter(1.0f, 0.0f));
    }

    glm::vec3 SunDirectionAt(float f) {
        const float h = kTwoPi * (f - 0.5f);
        const float sl = std::sin(kLatitude), cl = std::cos(kLatitude);
        const float sd = std::sin(kDeclination), cd = std::cos(kDeclination);
        const float up = sl * sd + cl * cd * std::cos(h);
        const float east = -cd * std::sin(h);
        const float north = cl * sd - sl * cd * std::cos(h);
        return glm::normalize(glm::vec3(east, up, -north));
    }

    std::optional<float> ParseTimeOfDay(std::string_view text) {
        if (text == "dawn") return 4.5f / 24.0f;
        if (text == "noon") return 0.5f;
        if (text == "dusk") return 19.5f / 24.0f;
        if (text == "night") return 0.5f / 24.0f;
        float hours = 0.0f;
        const char* end = text.data() + text.size();
        const auto [ptr, ec] = std::from_chars(text.data(), end, hours);
        if (ec != std::errc() || ptr != end || !std::isfinite(hours) || hours < 0.0f || hours > 24.0f) return std::nullopt;
        const float f = hours / 24.0f;
        return f >= 1.0f ? 0.0f : f;
    }

    WeatherLook WeatherOf(WeatherKind kind) {
        switch (kind) {
            case WeatherKind::Clear: return {kind, 0.15f, 0.0f, 0.0f, 1.0f, false};
            case WeatherKind::Cloudy: return {kind, 0.6f, 0.15f, 0.0f, 1.2f, false};
            case WeatherKind::Rain: return {kind, 0.95f, 0.7f, 1.0f, 2.0f, false};
            case WeatherKind::Fog: return {kind, 0.7f, 0.2f, 0.0f, 5.0f, false};
            case WeatherKind::Snow: return {kind, 0.9f, 0.3f, 1.0f, 2.5f, true};
        }
        return {};
    }

    WeatherLook BlendWeather(const WeatherLook& a, const WeatherLook& b, float w) {
        w = std::clamp(w, 0.0f, 1.0f);
        WeatherLook r;
        r.kind = w > 0.5f ? b.kind : a.kind;
        r.snow = w > 0.5f ? b.snow : a.snow;
        r.cover = a.cover + (b.cover - a.cover) * w;
        r.darkness = a.darkness + (b.darkness - a.darkness) * w;
        r.precipitation = a.precipitation + (b.precipitation - a.precipitation) * w;
        r.fogFactor = a.fogFactor + (b.fogFactor - a.fogFactor) * w;
        return r;
    }

    WeatherKind WeatherSlotKind(uint32_t seed, int64_t slot) {
        if (slot <= 0) return WeatherKind::Clear;
        const uint32_t h = Mix32(seed * 0x9e3779b9u ^ Mix32(static_cast<uint32_t>(slot) ^ static_cast<uint32_t>(slot >> 32) * 0x85ebca6bu));
        const uint32_t roll = h % 100u;
        if (roll < 40u) return WeatherKind::Clear;
        if (roll < 65u) return WeatherKind::Cloudy;
        if (roll < 85u) return WeatherKind::Rain;
        return WeatherKind::Fog;
    }

    WeatherLook WeatherAt(uint32_t seed, uint64_t tick, double tickSeconds) {
        const double seconds = static_cast<double>(tick) * tickSeconds;
        const int64_t slot = static_cast<int64_t>(std::floor(seconds / kWeatherSlotSeconds));
        const double into = seconds - static_cast<double>(slot) * kWeatherSlotSeconds;
        const WeatherLook now = WeatherOf(WeatherSlotKind(seed, slot));
        if (slot <= 0 || into >= kWeatherBlendSeconds) return now;
        const WeatherLook before = WeatherOf(WeatherSlotKind(seed, slot - 1));
        return BlendWeather(before, now, Smooth(0.0f, 1.0f, static_cast<float>(into / kWeatherBlendSeconds)));
    }

    std::optional<WeatherKind> ParseWeather(std::string_view name) {
        for (const WeatherKind k : {WeatherKind::Clear, WeatherKind::Cloudy, WeatherKind::Rain, WeatherKind::Fog, WeatherKind::Snow})
            if (name == WeatherName(k)) return k;
        return std::nullopt;
    }

    std::string_view WeatherName(WeatherKind kind) {
        switch (kind) {
            case WeatherKind::Clear: return "clear";
            case WeatherKind::Cloudy: return "cloudy";
            case WeatherKind::Rain: return "rain";
            case WeatherKind::Fog: return "fog";
            case WeatherKind::Snow: return "snow";
        }
        return "clear";
    }

    AmbientLook AmbientAt(float f, const WeatherLook& weather) {
        AmbientLook look;
        const glm::vec3 sun = SunDirectionAt(f);
        const float e = sun.y;
        look.sunElevation = e;
        const SkyKey key = SkyAt(e);
        const float cover = std::clamp(weather.cover, 0.0f, 1.0f);
        const float dark = std::clamp(weather.darkness, 0.0f, 1.0f);

        // One shadowed light: the sun until it is well under the horizon, then the moon (opposite). Both are 0 at the switch.
        const float dim = 1.0f - 0.75f * cover * std::sqrt(cover);
        if (e > -0.06f) {
            look.lightDirection = sun;
            look.lightRadiance = key.sun * (3.0f * Smooth(-0.02f, 0.10f, e) * dim);
        } else {
            look.moon = true;
            look.lightDirection = -sun;
            look.lightRadiance = glm::vec3(0.62f, 0.72f, 1.0f) * (0.12f * Smooth(0.06f, 0.20f, -e) * dim);
        }

        // Clouds turn the sky grey (darker with their darkness); a little of the change already at a half cover.
        const float overcast = Smooth(0.3f, 1.0f, cover);
        const float grey = Luminance(glm::mix(key.horizon, key.zenith, 0.5f)) * (1.0f - 0.8f * dark);
        look.zenith = glm::mix(key.zenith, glm::vec3(grey * 0.95f), overcast * 0.85f);
        look.horizon = glm::mix(key.horizon, glm::vec3(grey * 1.1f), overcast * 0.85f);
        look.ground = key.ground * (1.0f - 0.3f * overcast - 0.3f * dark);
        look.fogColor = look.horizon;
        look.fogFactor = std::max(weather.fogFactor, 0.0f);

        look.stars = Smooth(-0.02f, -0.18f, e) * (1.0f - 0.6f * cover);
        look.starTurn = kTwoPi * f;
        look.cloudCover = cover;
        look.cloudDarkness = dark;
        look.exposureScale = 1.0f + 1.4f * Smooth(0.05f, -0.20f, e);
        return look;
    }
}
