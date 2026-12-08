module;

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <string_view>

export module vortex.fx:ambient;

// The ambient world of docs/design/ambient.md: the day cycle, the sky's colours, the moon and the weather schedule.
// Presentation only and GPU-free: pure functions of a seed and a tick, so every client of a session computes the same
// hour and the same weather without a byte on the wire. Nothing in the simulation reads them.
export namespace vortex::fx {

    /// @brief One day and night, in seconds of simulation time (ambient.md "Decision" 2).
    inline constexpr double kDayLengthSeconds = 1200.0;
    /// @brief The weather schedule's slot and the blend at the start of a slot (ambient.md "Weather").
    inline constexpr double kWeatherSlotSeconds = 360.0;
    inline constexpr double kWeatherBlendSeconds = 60.0;
    /// @brief World height (m) above which rain falls as snow.
    inline constexpr float kSnowLine = 90.0f;

    /// @brief The time of day at tick 0 for a region seed: 0.30 to 0.45 of the day (a morning).
    float DayStart(uint32_t seed);
    /// @brief The time of day in [0, 1) (0 midnight, 0.5 noon) at `tick` of `tickSeconds` each.
    float TimeOfDay(uint32_t seed, uint64_t tick, double tickSeconds);
    /// @brief The unit vector towards the sun at time of day `f` (x east, y up, z south). The moon is its opposite.
    glm::vec3 SunDirectionAt(float f);
    /// @brief "dawn" (04:30), "noon", "dusk" (19:30: the sun on the horizon), "night" (00:30) or hours 0-24 ("7.5"): the time of day; std::nullopt for anything else.
    std::optional<float> ParseTimeOfDay(std::string_view text);

    enum class WeatherKind : uint8_t { Clear = 0, Cloudy = 1, Rain = 2, Fog = 3, Snow = 4 };

    /// @brief What the weather looks like: the numbers the sky, the fog and the precipitation read.
    struct WeatherLook {
        WeatherKind kind = WeatherKind::Clear;   ///< the slot's kind (after a blend: the new one)
        float cover = 0.15f;          ///< cloud cover 0..1
        float darkness = 0.0f;        ///< how grey the clouds are 0..1
        float precipitation = 0.0f;   ///< 0..1 of the most rain or snow
        float fogFactor = 1.0f;       ///< multiplies the floor fog's density
        bool snow = false;            ///< precipitation falls as snow (forced; the game also turns rain to snow above kSnowLine)
    };

    /// @brief The table of ambient.md "Weather".
    WeatherLook WeatherOf(WeatherKind kind);
    /// @brief Per number, `a` to `b` by `w` (0..1); the kind and snow are b's once w > 0.5.
    WeatherLook BlendWeather(const WeatherLook& a, const WeatherLook& b, float w);
    /// @brief The kind of weather slot `slot` for `seed`: clear 40 %, cloudy 25 %, rain 20 %, fog 15 %; slot 0 is clear.
    WeatherKind WeatherSlotKind(uint32_t seed, int64_t slot);
    /// @brief The schedule's look at `tick`: the slot's kind, blended from the previous slot's over the slot's first 60 s.
    WeatherLook WeatherAt(uint32_t seed, uint64_t tick, double tickSeconds);
    std::optional<WeatherKind> ParseWeather(std::string_view name);
    std::string_view WeatherName(WeatherKind kind);

    /// @brief Everything the renderer's sun, sky and fog take for one time of day and one weather.
    struct AmbientLook {
        glm::vec3 lightDirection{0.0f, 1.0f, 0.0f};   ///< towards the shadowed light: the sun by day, the moon at night
        glm::vec3 lightRadiance{0.0f};                 ///< linear; 0 in deep twilight
        bool moon = false;
        float sunElevation = 0.0f;                     ///< sine of the sun's elevation
        glm::vec3 zenith{0.0f}, horizon{0.0f}, ground{0.0f};
        glm::vec3 fogColor{0.0f};
        float fogFactor = 1.0f;
        float stars = 0.0f;                            ///< 0..1
        float starTurn = 0.0f;                         ///< radians: the star field turns once a day
        float cloudCover = 0.0f;
        float cloudDarkness = 0.0f;
        float exposureScale = 1.0f;                    ///< 1 by day, up to 2.4 at night
    };

    /// @brief The look at time of day `f` under `weather` (ambient.md "The day cycle").
    AmbientLook AmbientAt(float f, const WeatherLook& weather);
}
