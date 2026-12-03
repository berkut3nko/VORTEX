module;

#include <glm/glm.hpp>

export module vortex.fx:film;

// Film mode (the game's clean screen for recordings): a smoothed picture of the camera. Presentation only, GPU-free:
// the game smooths the camera it draws, never the look its inputs carry.
export namespace vortex::fx {

    /// @brief The film camera's smoothing time in seconds: the one strength of film mode. A larger value is smoother
    /// and lags more (a critically damped spring of angular frequency 2 / kFilmSmoothSeconds).
    inline constexpr double kFilmSmoothSeconds = 0.2;
    /// @brief A jump of the target position longer than this (metres in one update: a respawn, a teleport, the end of
    /// a free flight) is not smoothed: the film camera starts again at the target.
    inline constexpr double kFilmSnapMetres = 6.0;

    /// @brief One axis of a critically damped spring toward a target.
    /// @details The exact solution over `dt` (stable for any step). It never passes the target: a step that would
    /// cross it ends on the target with no velocity, so a stop of the mouse never swings the view back.
    struct DampedAxis {
        double value = 0.0;
        double velocity = 0.0;

        void Reset(double at) {
            value = at;
            velocity = 0.0;
        }
        void Step(double target, double smoothSeconds, double dt);
    };

    /// @brief What the film camera draws: a position and a look (radians, as graphics::Camera).
    struct FilmPose {
        glm::dvec3 position{0.0};
        float yaw = 0.0f;
        float pitch = 0.0f;
    };

    /**
     * @brief The drawn camera of film mode: the raw camera smoothed on position, yaw and pitch.
     * @details Starts at the first target it is given. The yaw follows the shortest way round (a raw yaw that wraps
     * by 2 pi does not spin the view). The output yaw is not wrapped; graphics::Camera reads it through sin / cos.
     */
    class FilmCamera {
    public:
        /// @brief Moves the smoothed pose toward `target` over `dt` seconds and returns it.
        FilmPose Update(const FilmPose& target, double dt, double smoothSeconds = kFilmSmoothSeconds);
        /// @brief Starts again at the next target (film mode turned on, the view changed hands).
        void Reset() { m_Started = false; }
        bool Started() const { return m_Started; }
        FilmPose Pose() const;

    private:
        bool m_Started = false;
        DampedAxis m_X, m_Y, m_Z, m_Yaw, m_Pitch;
    };

    /// @brief `position` kept inside the box [boxMin, boxMax] shrunk by `margin` on every side (a free camera stays
    /// where the world is loaded). An axis whose shrunk box is empty takes the box's centre.
    glm::dvec3 FilmLeash(const glm::dvec3& position, const glm::dvec3& boxMin, const glm::dvec3& boxMax, double margin);
}
