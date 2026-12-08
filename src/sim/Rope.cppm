module;

#include <glm/glm.hpp>
#include <glm/gtc/type_precision.hpp>

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

export module vortex.sim:rope;

import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import :simulation;
import :mechanism;
import :region;

/**
 * Ropes ([mech-2], docs/design/mechanisms.md "Ropes with physics"), the offline part: a load rope holds a dynamic
 * body on one distance constraint from a world-fixed anchor; a chain follows its mechanism and is drawn only. A cast's
 * ray or sphere cuts ropes, an anchor that turns to air or a load that goes cuts its rope, and E on a cleat releases
 * it. A cut chain jams its portcullis shut. The data is scene::Rope; the functions are here.
 */
export namespace vortex::sim {

    using scene::Rope;

    inline constexpr float kRopeRadius = 0.02f;          ///< metres (the drawn rope is about 4 cm thick)
    inline constexpr float kRopeAimForgiveness = 0.1f;   ///< metres a direct shot may miss a rope by and still cut it
    inline constexpr uint32_t kMaxRopeCutsPerCast = 4;
    inline constexpr uint32_t kRopeBusyTicks = 12;

    /// @brief Why a rope was cut. Values are the planned wire values of RopeCut ([mech-2] session part).
    enum class RopeCutCause : uint8_t { Ray = 1, Sphere = 2, Anchor = 3, LoadGone = 4, Released = 5 };

    struct RopeCutEvent {
        scene::Entity rope = scene::kNoEntity;
        uint32_t tick = 0;
        float fraction = 0.0f;                 ///< 0 the anchor end .. 1 the load end
        RopeCutCause cause = RopeCutCause::Ray;
    };

    /// @brief The world point a rope hangs from: the centre of the anchor voxel's bottom face.
    glm::dvec3 RopeAnchorPoint(const voxel::World& world, const glm::ivec3& anchorVoxel);
    /// @brief A load rope from `anchorVoxel` to the point `attachVoxel` (the load's current model voxels) of the dynamic
    /// body `load`, as long as they are apart now. kNoEntity when the load has no dynamic body.
    scene::Entity CreateLoadRope(Simulation& simulation, const glm::ivec3& anchorVoxel, scene::Entity load, const glm::vec3& attachVoxel,
                                 uint8_t flags = 0);
    /// @brief A chain from `anchorVoxel` to the point `attachVoxel` (the mechanism's original model voxels) of a mechanism.
    scene::Entity CreateChainRope(Simulation& simulation, const glm::ivec3& anchorVoxel, scene::Entity mechanism, const glm::vec3& attachVoxel);
    /// @brief The two ends of an uncut rope now (anchor, attach); false when the load or mechanism is gone.
    bool RopeEnds(const Simulation& simulation, scene::Entity rope, glm::dvec3& anchor, glm::dvec3& attach);
    /// @brief Metres of a cut rope still hanging from its anchor: cutFraction x length while the anchor voxel is solid, 0
    /// once it is air (the anchor fell or was carved: the stub goes with it), 0 for an uncut rope.
    float RopeStubLength(const Simulation& simulation, const Rope& rope);
    /// @brief Every rope entity in a fixed order (entity id).
    std::vector<scene::Entity> RopesInOrder(const scene::Scene& scene);

    /// @brief Cuts the rope at `fraction`: the constraint goes, the load falls; a cut chain jams its portcullis shut
    /// (a segment to minPos at its drop speed with MechanismFlag_Jammed, starting `lead` ticks after `tick`).
    void CutRope(Simulation& simulation, scene::Entity rope, float fraction, RopeCutCause cause, uint32_t tick,
                 std::vector<RopeCutEvent>* events = nullptr, uint32_t lead = 1);
    /// @brief A direct shot: every uncut rope the segment eye .. eye + dir * maxDistance passes within kRopeRadius +
    /// kRopeAimForgiveness of is cut, nearest along the ray first, at most kMaxRopeCutsPerCast. Ropes do not stop the
    /// ray. The test is integer: both segments in 1/16 voxel (RopeQ), the distance compared in int128 (RopeSegmentsWithin);
    /// the order is the projection of the rope's middle on the ray, then the entity id.
    uint32_t CutRopesAlongRay(Simulation& simulation, const glm::dvec3& eye, const glm::vec3& dir, float maxDistance, uint32_t tick,
                              std::vector<RopeCutEvent>* events = nullptr, uint32_t lead = 1);
    /// @brief A cast's sphere: every uncut rope within the sphere's radius + kRopeRadius is cut at its nearest point (integer,
    /// in the sphere's own 1/16 voxel units: RopeSegmentMeetsSphere).
    uint32_t CutRopesBySphere(Simulation& simulation, const voxel::SphereQ& sphere, uint32_t tick, std::vector<RopeCutEvent>* events = nullptr,
                              uint32_t lead = 1);
    /// @brief Every tick (authority): an anchor voxel turned to air cuts at 0, a load that is gone cuts at 1, a load whose
    /// body was re-made (Scene::Damage) keeps its rope when the attach point still lies in a solid voxel of its model.
    void StepRopes(Simulation& simulation, uint32_t tick, std::vector<RopeCutEvent>* events = nullptr, uint32_t lead = 1);
    /// @brief The world box E meets for a rope's cleat: the anchor voxel grown by 2 voxels on every side.
    math::AABB RopeCleatBox(const voxel::World& world, const Rope& rope);
    /// @brief E on a cleat: the rope is released (cut at 0, Released). Busy within kRopeBusyTicks of the last decision;
    /// NoTarget for a cut rope or one without a cleat.
    UseResult ReleaseRope(Simulation& simulation, scene::Entity rope, uint32_t tick, std::vector<RopeCutEvent>* events = nullptr,
                          uint32_t lead = 1);

    /// @brief A point in 1/16 voxel (llround of metres x 16 / voxelSize): what the cut tests decide on.
    glm::i64vec3 RopeQ(const glm::dvec3& metres, double voxelSize);
    /// @brief True when the segments [a, b] and [p, q] (1/16 voxel) come within `radiusQ` of each other. Integer: the four
    /// end-to-segment tests and the interior test of the two lines, products in int128.
    bool RopeSegmentsWithin(const glm::i64vec3& a, const glm::i64vec3& b, const glm::i64vec3& p, const glm::i64vec3& q, int64_t radiusQ);
    /// @brief True when the segment [a, b] comes within `radiusQ` of `centre` (all in 1/16 voxel); `fraction` gets the
    /// nearest point's place on the segment (0 at a .. 1 at b; a picture value).
    bool RopeSegmentMeetsSphere(const glm::i64vec3& a, const glm::i64vec3& b, const glm::i64vec3& centre, int64_t radiusQ, float* fraction = nullptr);

    // ---------------------------------------------------------------------------------------------
    //  [mech-5] Climbing ropes and the rope tool (docs/design/mechanisms.md "Climbing: [mech-5] as built",
    //  "The rope tool: [mech-5] as built").
    // ---------------------------------------------------------------------------------------------

    inline constexpr float kClimbHalfWidth = 0.45f;   ///< metres around the rope a climber's feet may be
    inline constexpr float kClimbReachBelow = 1.8f;   ///< metres under the rope's end the feet may still grab it
    inline constexpr float kClimbHeadRoom = 1.75f;    ///< the highest feet stay this far under the anchor point

    /// @brief A fixed climbing rope with no load (RopeFlag_Climb): `length` metres straight down from the anchor point.
    scene::Entity CreateFixedRope(Simulation& simulation, const glm::ivec3& anchorVoxel, float length, uint8_t flags = scene::RopeFlag_Climb);
    /// @brief The climb volume of a climbable rope: integers from its anchor voxel and its length's float bits, so every
    /// peer makes the same box. Ends at the cut tick of a cut rope.
    ClimbVolume ClimbVolumeOf(const voxel::World& world, const Rope& rope);
    /// @brief Simulation::Climbs() made again from every RopeFlag_Climb rope, sorted by box (the same on every peer
    /// whatever the entity ids). Call after ropes are made, cut or removed.
    void RefreshClimbVolumes(Simulation& simulation);

    inline constexpr float kTetherReach = 10.0f;        ///< metres: the rope tool reaches a body this far from the eye
    inline constexpr float kTetherTieReach = 4.0f;      ///< metres: a held tether is tied to terrain this near the eye
    inline constexpr float kTetherMinLength = 1.5f;     ///< reeling stops here
    inline constexpr float kTetherReelSpeed = 3.0f;     ///< m/s the tether shortens while the rope button is held
    inline constexpr float kTetherPullSpeed = 6.0f;     ///< m/s: the most a taut tether pulls its body toward the holder
    inline constexpr float kTetherPullGain = 8.0f;      ///< 1/s: the pull per metre the body is past the length
    inline constexpr float kTetherBreakLength = 16.0f;  ///< a tether whose ends are further apart lets go

    /// @brief What a rope button edge did (UseRopeTool).
    enum class RopeToolResult : uint8_t { None = 0, Attached = 1, Tied = 2, LetGo = 3, NoTarget = 4 };
    /// @brief The rope entities a rope button edge made or ended (kNoEntity when none).
    struct RopeToolChange {
        scene::Entity ended = scene::kNoEntity;   ///< the holder's tether, destroyed (let go, or tied)
        scene::Entity made = scene::kNoEntity;    ///< a new tether, or the load rope a tie made
    };
    /// @brief The tether `holder` holds, or kNoEntity.
    scene::Entity TetherOf(const Simulation& simulation, uint8_t holder);
    /// @brief The body a rope tool aims at from `eye` along `dir`: the first dynamic body (Dynamic or Rubble layers) in front
    /// of the terrain within kTetherReach that is no mechanism, is not held and has no rope; `attach` gets the hit point in
    /// its model voxels. kNoEntity when none.
    scene::Entity FindTetherTarget(const Simulation& simulation, const glm::dvec3& eye, const glm::vec3& dir, glm::vec3& attach);
    /// @brief A rope button edge of `holder` (slot + 1; offline 1). Without a tether: attach one to the body it aims at
    /// (FindTetherTarget). With one: tie it to the terrain voxel it aims at within kTetherTieReach (the tether becomes a
    /// load rope from that voxel, as long as the ends are apart now, at most kTetherBreakLength), else let go.
    RopeToolResult UseRopeTool(Simulation& simulation, uint8_t holder, const glm::dvec3& hand, const glm::dvec3& eye, const glm::vec3& dir,
                               RopeToolChange& change);
    /// @brief Every tick before physics (authority): each tether's hand point is `handOf(holder, hand, reeling)` (false: the
    /// holder is gone); a reeling tether shortens by kTetherReelSpeed; a taut one sets its body's velocity toward the hand
    /// (the radial part, capped). A tether whose holder or body is gone, or whose ends are over kTetherBreakLength apart,
    /// is destroyed and listed in `gone`.
    void StepTethers(Simulation& simulation, float dt, const std::function<bool(uint8_t, glm::dvec3&, bool&)>& handOf,
                     std::vector<scene::Entity>* gone = nullptr);
    /// @brief A client's picture of a tether: the hand point it is drawn from (no physics).
    void SetTetherHand(Simulation& simulation, scene::Entity rope, const glm::dvec3& hand);

    /// @brief Makes a template's ropes in order (RegionTemplate::ropes): each load as a dynamic voxel object hanging under its
    /// anchor, each chain on `mechanisms[chain]` (CreateTemplateMechanisms' result). kNoEntity for a rope that could not be
    /// made; `loads` gets each rope's load body (kNoEntity for a chain).
    std::vector<scene::Entity> CreateTemplateRopes(Simulation& simulation, const RegionTemplate& t, std::span<const scene::Entity> mechanisms,
                                                   std::vector<scene::Entity>* loads = nullptr);
}
