module;

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <vector>

export module vortex.fx:dragon;

// The dragon in the sky of docs/design/ambient.md "The dragon" ([amb-6]): a large flyer that circles Hollowkeep and the
// summit as ambient life. Presentation only and GPU-free: no body, no collider, no damage, nothing in the simulation
// reads it. Its route is built from the land map (the same on every client) and its place on the route is a closed-form
// function of the session's time, so every client shows it in the same place without a wire byte (as the herds of
// [amb-5]). DragonPose is the seam for the later fight on the summit tower: the game draws any pose, and a server-owned boss
// will give the poses in place of DragonRoute::At.
export namespace vortex::fx {

    /// @brief What the route is built round (world metres, x east, z south) and how the dragon flies it.
    struct DragonRouteDesc {
        glm::vec2 keep{0.0f};       ///< Hollowkeep's keep: the first loop goes round it
        glm::vec2 summit{0.0f};     ///< the summit landmark: the second loop goes round it (equal to `keep`: one circle)
        float ring = 80.0f;         ///< m: how far out each loop passes its point (beyond it and beside it; at least 0.6 ring everywhere)
        float clearance = 45.0f;    ///< m: over the highest ground within `look` m of the route
        float look = 40.0f;         ///< m: the ground under and beside the route that the height keeps clear of
        float bob = 6.0f;           ///< m: the slow rise and fall about the cruise height (less than `clearance`)
        float climb = 0.25f;        ///< the steepest climb or descent of the height over the ground (rise per metre flown; the swells add up to 0.1)
        float speed = 24.0f;        ///< m/s along the route
        uint32_t seed = 1;          ///< the region's: the starting phase and the direction of flight
    };

    /// @brief The ground's height at x, z. Give the land map's (voxel::LandHeight): the same on every client whether its
    /// chunks are loaded or not.
    using DragonGround = std::function<float(float x, float z)>;

    /// @brief Where the dragon is and how it holds itself at one moment. The game draws a pose; it does not ask where
    /// the pose came from (the ambient route now, the server's boss later).
    struct DragonPose {
        glm::vec3 position{0.0f};   ///< world metres: the middle of the body
        float yaw = 0.0f;           ///< as sim::YawRadians: 0 faces -z
        float pitch = 0.0f;         ///< radians, positive: the nose up
        float bank = 0.0f;          ///< radians about the forward axis, positive: the right wing up (a left turn)
        float wing = 0.0f;          ///< the wing beat, -1 (down) .. 1 (up); 0 while it glides
        float glide = 0.0f;         ///< 0 beating .. 1 gliding with the wings held out
        float speed = 0.0f;         ///< m/s
    };

    inline constexpr int kDragonSamples = 512;          ///< points of the route, equally spaced along it
    inline constexpr float kDragonBeatSeconds = 1.4f;   ///< one wing beat
    inline constexpr float kDragonGlideCycle = 14.0f;   ///< s: 5 s of beats, then a glide, unless it climbs

    /**
     * @brief The ambient route: a figure eight whose two loops go round the keep and the summit (one circle when they are
     * the same point), at a height that keeps `clearance` less `bob` over the ground within `look` m and climbs and descends
     * at most `climb` plus the swells. Built once from the desc and the ground; At is a pure function of the time, the same on every client.
     */
    class DragonRoute {
    public:
        /// @brief Builds the route. False (and no route) for a ring under 10 m, a speed under 1 m/s or no ground query.
        bool Build(const DragonRouteDesc& desc, const DragonGround& ground);
        bool Valid() const { return !m_Points.empty(); }
        /// @brief The pose at `time` (s: the session's tick time). An invalid route gives a pose at the origin.
        DragonPose At(double time) const;

        const DragonRouteDesc& Desc() const { return m_Desc; }
        float Length() const { return m_Length; }                  ///< m, one lap
        float LapSeconds() const { return m_Length / m_Desc.speed; }
        float MinY() const { return m_MinY; }
        float MaxY() const { return m_MaxY; }
        /// @brief The least height of the route over the ground sampled under it when it was built (m).
        float MinClearance() const { return m_MinClearance; }
        glm::vec2 BoundsMin() const { return m_BoundsMin; }       ///< x, z of the route's box
        glm::vec2 BoundsMax() const { return m_BoundsMax; }
        /// @brief The route's points (x, y, z), equally spaced: kDragonSamples of them.
        const std::vector<glm::vec3>& Points() const { return m_Points; }

    private:
        glm::vec3 PointAt(double metres) const;
        DragonRouteDesc m_Desc;
        std::vector<glm::vec3> m_Points;
        float m_Length = 0.0f;
        float m_MinY = 0.0f, m_MaxY = 0.0f, m_MinClearance = 0.0f;
        glm::vec2 m_BoundsMin{0.0f}, m_BoundsMax{0.0f};
        float m_Phase = 0.0f;       ///< 0..1: where the lap starts at time 0
        bool m_Reverse = false;     ///< flies the eight the other way
    };
}
