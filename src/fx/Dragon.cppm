module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

export module vortex.fx:dragon;

// The dragon in the sky of docs/design/ambient.md "The dragon" ([amb-6]): a large flyer that circles Hollowkeep and the
// summit as ambient life. Presentation only and GPU-free: no body, no collider, no damage, nothing in the simulation
// reads it. Its route is built from the land map (the same on every client) and its place on the route is a closed-form
// function of the session's time, so every client shows it in the same place without a wire byte (as the herds of
// [amb-5]). DragonPose and DragonRig are the seam for the fight on the summit tower: the game draws any pose, and
// sim::BossStanceAt gives the poses of the server's boss in place of DragonRoute::At. The parts' frames and the still
// stances live here too, so that the boss's hit volumes follow the drawn body.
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
        float wing = 0.0f;          ///< the wing's height in the stroke, -1 (the bottom) .. 1 (the top), times 1 - glide
        float stroke = 0.0f;        ///< 0..1: the phase of the wing beat, 0 the top; the down stroke ends at kDragonDownstroke
        float glide = 0.0f;         ///< 0 beating .. 1 gliding with the wings held out
        float turnAhead = 0.0f;     ///< rad/s, positive a left turn: the turn kDragonLeadSeconds ahead (the neck leads into it)
        float turnBehind = 0.0f;    ///< rad/s, positive a left turn: the turn kDragonTrailSeconds ago (the tail follows it)
        float speed = 0.0f;         ///< m/s
    };

    /// @brief The joints of the drawn dragon in one pose: the angles each part turns in its parent's axes (radians) and the
    /// body's lift. The right wing's angles; the left wing mirrors them. Signs: a flap about the forward axis, positive the
    /// tip up; a sweep about the up axis, positive the tip back; a twist about the span, positive the leading edge up; a
    /// yaw about the up axis, positive a turn to the left (the neck's and the head's end to the left, the tail's end to the
    /// right); a pitch about the right axis, positive the front of the part up (the tail's: its end down).
    struct DragonRig {
        float lift = 0.0f;          ///< m up: the body rises in each down stroke and sinks between
        float bodyPitch = 0.0f;     ///< added to the pose's pitch: the chest highest in the middle of the push
        float armFlap = 0.0f, armSweep = 0.0f, armTwist = 0.0f;      ///< the inner wing part (the arm) at the shoulder
        float handFlap = 0.0f, handSweep = 0.0f, handTwist = 0.0f;   ///< the outer part (the hand) at the wrist
        float fold = 0.0f;          ///< 0 spread .. 1 folded: how far the hand is folded back (the up stroke)
        float neckYaw = 0.0f, neckPitch = 0.0f;
        float headYaw = 0.0f, headPitch = 0.0f;
        float jaw = 0.0f;           ///< 0 hanging a little open .. 1 open wide (the roar)
        float tailYaw[2] = {0.0f, 0.0f};     ///< the tail's root and its end
        float tailPitch[2] = {0.0f, 0.0f};
    };

    inline constexpr int kDragonSamples = 512;          ///< points of the route, equally spaced along it
    inline constexpr float kDragonBeatSeconds = 1.8f;   ///< one wing beat: slow and heavy
    inline constexpr float kDragonDownstroke = 0.58f;   ///< the part of a beat that is the down stroke (the power stroke)
    inline constexpr float kDragonLeadSeconds = 1.2f;   ///< s: how far ahead the neck and the head look into a turn
    inline constexpr float kDragonTrailSeconds = 0.6f;  ///< s: how late the tail follows a turn (its end bends further)
    inline constexpr float kDragonRoarSeconds = 17.0f;  ///< s: the jaw opens wide once in each such period
    inline constexpr float kDragonRoarOpen = 2.4f;      ///< s: how long it stays open

    /// @brief The wing's height in a stroke at `stroke` (0..1): 1 at the top (0), -1 at the bottom (kDragonDownstroke),
    /// a slow down stroke and a quicker up stroke, smooth at both turns.
    float DragonStrokeHeight(float stroke);
    /// @brief The joints of the drawn dragon in `pose` at `time` (s: the session's time; the sway and the roar). A pure
    /// function: the same pose and time give the same rig on every client.
    DragonRig DragonRigAt(const DragonPose& pose, double time);

    /// @brief A pose with its joints: all that is needed to draw the dragon, or to find its parts.
    struct DragonStance {
        DragonPose pose;
        DragonRig rig;
    };
    /// @brief Between two stances: `t` 0 gives `a`, 1 gives `b`; the angles turn the short way.
    DragonStance MixStance(const DragonStance& a, const DragonStance& b, float t);

    /// @brief The parts of the drawn dragon, in the order of DragonFramesAt.
    enum class DragonPart : int { Body = 0, Neck, Head, Jaw, TailBase, TailTip, WingInR, WingOutR, WingInL, WingOutL };
    inline constexpr int kDragonParts = 10;
    /// @brief A part's hinge in the world and the turn of its axes (forward -z, up y).
    struct DragonFrame {
        glm::vec3 position{0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 At(const glm::vec3& local) const { return position + rotation * local; }
    };
    using DragonFrames = std::array<DragonFrame, kDragonParts>;
    /// @brief The hinge chain of `stance`: the body from the pose, each other part from its parent.
    DragonFrames DragonFramesAt(const DragonPose& pose, const DragonRig& rig);
    /// @brief The middle of the open mouth in the world: where the fire leaves it.
    glm::vec3 DragonMouth(const DragonFrames& frames);

    inline constexpr float kDragonRestHeight = 2.5f;    ///< m: from the ground to the body's middle when it stands
    /// @brief At rest with its body's middle kDragonRestHeight over `at`: the wings folded, the tail down past an edge
    /// (`hanging`) or along the floor.
    DragonStance DragonResting(const glm::vec3& at, float yaw, bool hanging);
    /// @brief On the edge `rim`, facing `yaw`: its claws on the edge, its body down the outside, its head over the edge.
    DragonStance DragonClinging(const glm::vec3& rim, float yaw);

    /**
     * @brief The ambient route: a figure eight whose two loops go round the keep and the summit (one circle when they are
     * the same point), at a height that keeps `clearance` less `bob` over the ground within `look` m and climbs and descends
     * at most `climb` plus the swells. Built once from the desc and the ground; At is a pure function of the time, the same on every client.
     * It glides on the long straight parts that do not climb (where the loops cross) and beats its wings everywhere else.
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
        /// @brief The part of a lap it glides (glide over 0.5): the long straight parts that do not climb.
        float GlideFraction() const;
        /// @brief The route's points (x, y, z), equally spaced: kDragonSamples of them.
        const std::vector<glm::vec3>& Points() const { return m_Points; }

    private:
        glm::vec3 PointAt(double metres) const;
        float SampleAt(const std::vector<float>& values, double metres) const;
        void BuildGlide(float ds);
        DragonRouteDesc m_Desc;
        std::vector<glm::vec3> m_Points;
        std::vector<float> m_Turn;    ///< rad/m at each point, positive to the left in the points' order
        std::vector<float> m_Glide;   ///< 0..1 at each point: 1 on a long straight part that does not climb
        float m_Length = 0.0f;
        float m_MinY = 0.0f, m_MaxY = 0.0f, m_MinClearance = 0.0f;
        glm::vec2 m_BoundsMin{0.0f}, m_BoundsMax{0.0f};
        float m_Phase = 0.0f;       ///< 0..1: where the lap starts at time 0
        bool m_Reverse = false;     ///< flies the eight the other way
    };
}
