module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstdint>

export module vortex.scene:rig;

import vortex.math;
import vortex.voxel;

// The rigid-part rig of characters (engine/docs/design/characters.md "The rig"): 12 bones, clips as key tables, an
// animator that blends them by speed and state and adds the cape's spring and the lean. GPU-free: the game draws one
// voxel model per bone that has one.

export namespace vortex::scene {

    /// @brief The bones. `ArmL` / `ArmR` are the upper arms, `LegL` / `LegR` the thighs. The forearms (with the hands),
    /// the shins (with the boots) and the cape ([chr-5]) come after them, so the first 7 keep their numbers. A parent
    /// always has a lower number than its children.
    enum class Bone : uint8_t {
        Pelvis = 0, Torso = 1, Head = 2, ArmL = 3, ArmR = 4, LegL = 5, LegR = 6,
        ForearmL = 7, ForearmR = 8, ShinL = 9, ShinR = 10, Cape = 11,
    };
    inline constexpr int kBoneCount = 12;

    /// @brief One bone at rest: its parent (-1 for the root), its pivot in the parent's frame and its box from the pivot.
    /// Units are figure voxels; the figure stands on y = 0 and faces -z at yaw 0.
    struct BoneDesc {
        int8_t parent = -1;
        glm::vec3 pivot{0.0f};
        glm::ivec3 boxMin{0}, boxMax{0};
        /// Euler degrees (as the clips) under every pose: a goblin's hunch and bent knees, a person's soft elbows. [chr-5]
        glm::vec3 rest{0.0f};
    };

    struct RigDesc {
        std::array<BoneDesc, kBoneCount> bones{};
        float height = 0.0f;          ///< figure voxels from the feet to the top of the head
        float stride = 1.4f;          ///< metres walked per walk cycle at a figure voxel of 1/16 m
    };

    /// @brief A person: 29 voxels (1.81 m at 1/16 m).
    RigDesc HumanRig();
    /// @brief A goblin: 19 voxels (1.19 m at 1/16 m) before its hunch; a large head, long arms, short bent legs.
    RigDesc GoblinRig();
    /// @brief BoneDesc::rest of `bone` as a rotation.
    glm::quat RestRotation(const RigDesc& rig, int bone);

    enum class Clip : uint8_t {
        Idle = 0, Walk = 1, Run = 2, Fall = 3, Cast = 4, Hit = 5, Die = 6, Attack = 7,
        Flinch = 8,          ///< a strong hit: the body thrown back (a goblin)
        SlamRaise = 9,       ///< both arms over the head, held (a slam's wind-up)
        SlamStrike = 10,     ///< the arms down, the body bent into the ground (the slam lands)
        ChargeCrouch = 11,   ///< a low crouch, the head up, the arms back, held (a charge's wind-up)
        ChargeRun = 12,      ///< the body leant far forward, the arms back (the charge)
        Swim = 13,           ///< the body level in the water, a crawl stroke
        Tread = 14,          ///< upright in the water, arms and legs scull
    };
    inline constexpr int kClipCount = 15;

    /// @brief A held full-body pose that an action asks for (AnimInput::special).
    enum class Special : uint8_t { None = 0, SlamRaise = 1, SlamStrike = 2, ChargeCrouch = 3, ChargeRun = 4 };

    /// @brief A pose: each bone's rotation in its parent's frame (on top of its rest rotation) and the pelvis lift
    /// (figure voxels).
    struct Pose {
        Pose() { local.fill(glm::quat(1.0f, 0.0f, 0.0f, 0.0f)); }
        std::array<glm::quat, kBoneCount> local;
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
        bool swimming = false;        ///< Tread, and Swim with the speed, over the other poses (blended in over 0.25 s)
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
        float swim = 0.0f;            ///< 0 out of the water .. 1 swimming
        float stroke = 0.0f;          ///< 0..1 of the swim cycle, faster with the speed
        float castAge = 1.0e9f, hitAge = 1.0e9f, attackAge = 1.0e9f, deadAge = 0.0f;
        float speed = 0.0f;           ///< smoothed speed
        float accel = 0.0f;           ///< smoothed change of the smoothed speed (m/s^2); the body leans into it [chr-5]
        float cape = 0.0f;            ///< the cape's swing, degrees about x (negative: back and up) [chr-5]
        float capeRate = 0.0f;        ///< its rate, degrees per second
        uint8_t castSeq = 0, hitSeq = 0, attackSeq = 0;
        Special special = Special::None;
        float specialAge = 0.0f;      ///< seconds since `special` changed
        Special lastSpecial = Special::None;   ///< the pose blending out after a change
        bool seen = false;            ///< false until the first Animate (takes the counters without playing)
        bool dead = false;
    };

    /// @brief The cape's swing (degrees about x, negative is back) that the animator's spring follows for this smoothed
    /// speed, air blend and walk phase. [chr-5]
    float CapeTarget(float speed, float air, float walkPhase);

    /// @brief A part made of a parent bone's part and its child's, the child at its rest rotation: a far figure's limb
    /// ([chr-5] "Far figures"). `boxMin` is the new box's minimum corner in the parent's voxels (the box replaces the
    /// parent's in a far rig).
    struct MergedPart {
        voxel::VoxelVolume volume;
        glm::ivec3 boxMin{0};
    };
    /// @brief Merges `childVolume` (the part of bone `child`, in its box) into `parentVolume` (bone `parent`, the child's
    /// parent): every voxel of the new box takes the parent's voxel where it has one, else the child's at its rest
    /// rotation (sampled back, so a rotated child has no holes).
    MergedPart MergeChildPart(const RigDesc& rig, int parent, const voxel::VoxelVolume& parentVolume, int child,
                              const voxel::VoxelVolume& childVolume);
    /// @brief Whether a figure `distance` metres from the viewer is drawn with its far parts, with 1 m of hysteresis
    /// round `farDistance`: far beyond farDistance + 1, near within farDistance - 1, else as `wasFar`. A negative
    /// `farDistance` is always near, 0 always far.
    bool FarDetail(bool wasFar, float distance, float farDistance);

    /// @brief Advances `animator` by `dt` seconds and returns the blended pose.
    Pose Animate(Animator& animator, const AnimInput& input, float dt, const RigDesc& rig);

    /// @brief Each bone's transform for feet at `feet` facing `yaw` (radians, as sim::YawRadians) with figure voxels of
    /// `voxelSize` metres: the position is the bone box's minimum corner (a model origin), the scale is `voxelSize`.
    std::array<math::Transform, kBoneCount> BoneTransforms(const RigDesc& rig, const Pose& pose, const glm::vec3& feet, float yaw,
                                                           float voxelSize);
}
