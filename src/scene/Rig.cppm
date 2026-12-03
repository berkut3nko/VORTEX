module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstdint>

export module vortex.scene:rig;

import vortex.math;

// The rigid-part rig of characters (engine/docs/design/characters.md "The rig"): 7 bones, clips as key tables, an
// animator that blends them by speed and state. GPU-free: the game draws one voxel model per bone.

export namespace vortex::scene {

    enum class Bone : uint8_t { Pelvis = 0, Torso = 1, Head = 2, ArmL = 3, ArmR = 4, LegL = 5, LegR = 6 };
    inline constexpr int kBoneCount = 7;

    /// @brief One bone at rest: its parent (-1 for the root), its pivot in the parent's frame and its box from the pivot.
    /// Units are figure voxels; the figure stands on y = 0 and faces -z at yaw 0.
    struct BoneDesc {
        int8_t parent = -1;
        glm::vec3 pivot{0.0f};
        glm::ivec3 boxMin{0}, boxMax{0};
    };

    struct RigDesc {
        std::array<BoneDesc, kBoneCount> bones{};
        float height = 0.0f;          ///< figure voxels from the feet to the top of the head
        float stride = 1.4f;          ///< metres walked per walk cycle at a figure voxel of 1/16 m
    };

    /// @brief A person: 29 voxels (1.81 m at 1/16 m).
    RigDesc HumanRig();
    /// @brief A goblin: 18 voxels (1.13 m at 1/16 m), a large head, short legs.
    RigDesc GoblinRig();

    enum class Clip : uint8_t {
        Idle = 0, Walk = 1, Run = 2, Fall = 3, Cast = 4, Hit = 5, Die = 6, Attack = 7,
        Flinch = 8,          ///< a strong hit: the body thrown back (a goblin)
        SlamRaise = 9,       ///< both arms over the head, held (a slam's wind-up)
        SlamStrike = 10,     ///< the arms down, the body bent into the ground (the slam lands)
        ChargeCrouch = 11,   ///< a low crouch, the head up, the arms back, held (a charge's wind-up)
        ChargeRun = 12,      ///< the body leant far forward, the arms back (the charge)
    };
    inline constexpr int kClipCount = 13;

    /// @brief A held full-body pose that an action asks for (AnimInput::special).
    enum class Special : uint8_t { None = 0, SlamRaise = 1, SlamStrike = 2, ChargeCrouch = 3, ChargeRun = 4 };

    /// @brief A pose: each bone's rotation in its parent's frame and the pelvis lift (figure voxels).
    struct Pose {
        std::array<glm::quat, kBoneCount> local{glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                                glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                                glm::quat(1.0f, 0.0f, 0.0f, 0.0f)};
        float lift = 0.0f;
    };

    /// @brief The clip's length in seconds (a looping clip's cycle).
    float ClipLength(Clip clip);
    bool ClipLoops(Clip clip);
    /// @brief The clip at `t` seconds (a looping clip wraps, a single one holds its last key).
    Pose EvaluateClip(Clip clip, float t);
    /// @brief Bone by bone slerp, the lift mixed linearly.
    Pose Blend(const Pose& a, const Pose& b, float w);

    /// @brief What a side knows of a figure this frame.
    struct AnimInput {
        float speed = 0.0f;           ///< horizontal metres per second
        bool onGround = true;
        bool dead = false;
        uint8_t castSeq = 0;          ///< +1 per cast seen (wrapping); a change plays Cast
        uint8_t hitSeq = 0;           ///< +1 per hit taken; a change plays Hit
        uint8_t attackSeq = 0;        ///< +1 per melee swing; a change plays Attack
        bool flinch = false;          ///< a hit plays Flinch instead of Hit (a stronger reaction)
        Special special = Special::None;   ///< a held pose over the others, blended in over 0.12 s
    };

    /// @brief The state that blends the clips over time (one per figure).
    struct Animator {
        float walkPhase = 0.0f;       ///< 0..1 of the walk cycle, advanced by distance
        float time = 0.0f;            ///< seconds, for the idle clip
        float air = 0.0f;             ///< 0 on the ground .. 1 in the air
        float castAge = 1.0e9f, hitAge = 1.0e9f, attackAge = 1.0e9f, deadAge = 0.0f;
        float speed = 0.0f;           ///< smoothed speed
        uint8_t castSeq = 0, hitSeq = 0, attackSeq = 0;
        Special special = Special::None;
        float specialAge = 0.0f;      ///< seconds since `special` changed
        Special lastSpecial = Special::None;   ///< the pose blending out after a change
        bool seen = false;            ///< false until the first Animate (takes the counters without playing)
        bool dead = false;
    };

    /// @brief Advances `animator` by `dt` seconds and returns the blended pose.
    Pose Animate(Animator& animator, const AnimInput& input, float dt, const RigDesc& rig);

    /// @brief Each bone's transform for feet at `feet` facing `yaw` (radians, as sim::YawRadians) with figure voxels of
    /// `voxelSize` metres: the position is the bone box's minimum corner (a model origin), the scale is `voxelSize`.
    std::array<math::Transform, kBoneCount> BoneTransforms(const RigDesc& rig, const Pose& pose, const glm::vec3& feet, float yaw,
                                                           float voxelSize);
}
