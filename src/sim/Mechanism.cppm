module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>
#include <utility>

export module vortex.sim:mechanism;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import :simulation;
import :player;
import :blast;
import :region;

/**
 * Doors, gates and levers ([mech-1], docs/design/mechanisms.md "Mechanisms"): kinematic voxel
 * objects whose travel position is an integer function of the tick (a ring of motion segments),
 * the same offline, on the server and on every client. The data types are scene components
 * (scene::Mechanism); the functions that pose, step, use and damage them are here.
 */
export namespace vortex::sim {

    using scene::MechanismKind;
    using scene::MechanismSegment;
    using scene::MechanismTrack;
    using scene::MechanismBox;
    using scene::MechanismDesc;
    using scene::Mechanism;
    using scene::kMechanismSegments;

    inline constexpr float kUseReach = 2.5f;                  ///< metres from the eye
    inline constexpr uint32_t kUseStaleTicks = 30;            ///< a use older than this many ticks is refused Stale
    inline constexpr uint32_t kMechanismBusyTicks = 12;       ///< ticks between two decisions on one mechanism
    inline constexpr uint32_t kMechanismReopenTicks = 20;     ///< ticks after a close arrives before an open is accepted
    inline constexpr float kMechanismHitRadius = 0.3f;        ///< metres
    inline constexpr uint32_t kMechanismLeadMin = 4, kMechanismLeadMax = 20, kOfflineMechanismLead = 2;
    inline constexpr uint32_t kMechanismCrushTicks = 6;       ///< the last ticks of a close that crush bodies
    inline constexpr float kUseBoxInflate = 0.1f, kPromptHysteresis = 0.2f;   ///< metres
    /// [trap-1] A Drop's move of at most this many sixteenths of a voxel (its sag, the tell) keeps it solid.
    inline constexpr int32_t kDropSagQ = 32;
    /// [phys-6] The most a rideable slide travels in a second at the peak of its ease, in 1/16 voxel: 2 m/s at 0.125 m.
    inline constexpr int32_t kRideMaxSpeedQ = 256;
    /// [phys-6] Feet this far (1/16 voxel) under or over the top of a rideable mechanism stand on it.
    inline constexpr int32_t kRideUnderQ = 4, kRideOverQ = 8;
    inline constexpr uint32_t kRideVelocityTicks = 4;         ///< ticks the speed a leaving rider keeps is averaged over
    static_assert(kMechanismSegments >= (kMechanismLeadMax + kMechanismBusyTicks - 1) / kMechanismBusyTicks +
                                            (kUseStaleTicks + kMechanismBusyTicks - 1) / kMechanismBusyTicks + 1,
                  "the ring must hold every segment that may still start and every one a stale use may meet");

    /// @brief Why a use did nothing (snapshot owner block). Values are wire format.
    enum class UseResult : uint8_t { None = 0, Stale = 1, NoTarget = 2, Locked = 3, Busy = 4, Broken = 5, NotUsable = 6 };
    inline constexpr uint8_t kMaxUseResult = 6;
    /// @brief "accepted", "stale", "out of reach", "locked", "busy", "broken", "not usable".
    const char* ToString(UseResult result);

    extern const std::array<uint32_t, 65> kEaseOut;      ///< T[i] = 16 * (4096 - (64 - i)^2)
    extern const std::array<uint32_t, 65> kEaseSmooth;   ///< T[i] = (96 i^2 - i^3) / 2, integer division
    /// @brief 0..65536 at step `k` of `D` (k < D), integers only.
    uint32_t Ease(const std::array<uint32_t, 65>& table, uint32_t k, uint32_t D);
    /// @brief kEaseSmooth for a rising portcullis and both ways of a rideable one and of a scale's pans, kEaseOut for every other motion (design "Ease").
    const std::array<uint32_t, 65>& EaseTableFor(const MechanismDesc& desc, const MechanismSegment& segment);
    /// @brief A door opens when |p| grows; a portcullis and a lever when p grows.
    bool IsOpening(const MechanismDesc& desc, int16_t from, int16_t to);
    /// @brief Ticks from `from` to `to`: ceil(|to - from| x full-travel ticks / range), 0 when equal.
    uint16_t SegmentDuration(int16_t from, int16_t to, const MechanismDesc& desc);
    /// @brief The travel position at `tick`: an exact integer function of the track.
    int16_t PositionAt(const Mechanism& m, uint32_t tick);
    /// @brief The newest started segment has D > 0 and tick < start + D.
    bool IsMoving(const MechanismTrack& track, uint32_t tick);
    /// @brief [mech-3] The segment in force at `tick`: the newest started one, or the return it implies (a desc with
    /// autoReturnTicks, the segment ending at maxPos, `tick` at or after its arrival + autoReturnTicks: maxPos to minPos
    /// at the close speed, the same flags; none when Jammed, Freed or Broken). False before the first segment.
    bool EffectiveSegment(const Mechanism& m, uint32_t tick, MechanismSegment& out);
    /// @brief EffectiveSegment has D > 0 and tick < start + D (the auto-return included).
    bool IsMoving(const Mechanism& m, uint32_t tick);
    /// @brief Where the mechanism is going: the newest segment's target when it starts after `tick`, else the
    /// effective segment's (a door back from its auto-return targets minPos).
    int16_t TargetAt(const Mechanism& m, uint32_t tick);
    /// @brief Newest().startTick + Newest().durationTicks.
    uint32_t ArrivalTick(const MechanismTrack& track);
    /// @brief Appends `segment` (the oldest goes when the ring is full); sticky flags carry over.
    void PushSegment(MechanismTrack& track, const MechanismSegment& segment);
    /// @brief True when `desc` is a valid [mech-1] mechanism for a model of `modelSize` voxels; `why` gets the first reason.
    bool ValidateMechanismDesc(const MechanismDesc& desc, const glm::ivec3& modelSize, std::string* why = nullptr);

    struct MechanismPose {
        glm::dvec3 position{0.0};   ///< world metres of the CURRENT model origin (the body's shape origin)
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    };
    /// @brief The world pose of `m` at travel position `p`.
    MechanismPose PoseAt(const Mechanism& m, int16_t p, float voxelSize);
    /// @brief The layer by the timetable: Dynamic at rest, while a portcullis rises and always for a rideable one, Rubble while moving otherwise.
    physics::Layer MechanismLayer(const Mechanism& m, uint32_t tick);
    /// @brief World bounds of the model over the whole travel, grown by one voxel.
    math::AABB SweptBounds(const Mechanism& m, const glm::ivec3& modelSize, float voxelSize);

    /// @brief Makes `entity` (a voxel object with a body) a mechanism at rest at `initialPos` from `tick`.
    bool MakeMechanism(Simulation& simulation, scene::Entity entity, const MechanismDesc& desc, const glm::ivec3& spawnVoxel,
                       uint8_t quarterTurns, int16_t initialPos, uint32_t tick);
    /// @brief Before every StepPlayer: mechanisms whose swept bounds meet `reach` take their exact pose, velocity and layer at `tick`.
    /// [phys-6] A rideable one takes its pose at `tick` + 1 at rest: StepPlayer carries its riders there (RideAt).
    void PoseMechanisms(Simulation& simulation, uint32_t tick, const math::AABB& reach);
    /// @brief After PoseMechanisms: a mechanism that arrived at `tick` or `tick - 1` and overlaps the capsule pushes the feet out.
    /// [phys-6] A rideable one does it at every tick of its way: to its nearest free side, up to a step higher, else onto its top.
    bool PushOutOfMechanisms(Simulation& simulation, uint32_t tick, PlayerState& state, physics::CharacterId character,
                             const PlayerTuning& tuning);

    /**
     * @brief [phys-6] The ride of a player in `state` for the step of `tick`, from the timetable (no contact decides): on the
     * ground, the quantised feet over the block box and within kRideUnderQ / kRideOverQ of its top at `tick`.
     * @details `offset` is the integer travel from `tick` to `tick` + 1; 0 where solid terrain stands in the swept slab ahead
     * of the capsule. Every caller of StepPlayer gives it in PlayerZones::ride, after PoseMechanisms at the same tick.
     */
    PlayerRide RideAt(const Simulation& simulation, uint32_t tick, const PlayerState& state, const PlayerTuning& tuning);
    /// @brief [phys-6] Presentation only: how far the rideable mechanism under `foot` (a place from when it stood at `from`) goes until
    /// `to`. A client draws other players and bodies in the past and the mechanisms at its own tick: this puts a rider on its pad.
    glm::vec3 RideShift(const Simulation& simulation, const glm::vec3& foot, double from, double to);

    struct MechanismStepResult {
        std::vector<MechanismChange> changes;   ///< Freed by the anchors (authority only)
        uint32_t moving = 0;
        uint32_t crushed = 0;
        std::vector<glm::dvec3> crushedAt;      ///< where a crushed body was (offline puffs)
    };
    /// @brief Before StepPhysics: moving mechanisms MoveKinematic to pose(tick + 1); with `authority` the crush rule and anchors.
    MechanismStepResult StepMechanisms(Simulation& simulation, uint32_t tick, bool authority);

    /// @brief What E meets (docs/design/mechanisms.md "One use key: E"). Not wire format.
    enum class UseTargetKind : uint8_t { None = 0, Mechanism = 1, Info = 2, Holdable = 3, Rope = 4, HeldByOther = 5 };

    /// @brief A door's bar (castle-siege.md "Gates and doors"): a Lever-kind mechanism with no link beside the door's inner
    /// face. While it is thrown (at its maxPos), ApplyUse refuses the door to an eye on the other side with Locked. Server
    /// and offline state only: a bar sends nothing new (its pose travels as any lever's).
    struct DoorBar {
        scene::Entity bar = scene::kNoEntity;
    };
    /// @brief The bar's side of the pair: a lever with no link that moves itself only (ApplyUse answers None, not Broken).
    struct BarLever {
        scene::Entity door = scene::kNoEntity;
    };
    /// @brief [castle-5] A lever with no link whose throw is its own act: a cauldron that tips, the bell's rope. ApplyUse
    /// answers None, not Broken; the server acts on it (TemplateMechanism::cauldron, bell). Server and offline state only.
    struct FreeLever {};

    struct UseTarget {
        scene::Entity entity = scene::kNoEntity;
        bool info = false;          ///< kind == Info: a non-usable mechanism (a portcullis), the prompt's info line
        float distance = 0.0f;      ///< metres from the eye
        UseTargetKind kind = UseTargetKind::None;
    };

    /// @brief What differs per side in FindUseTarget (design "The order rule", "What can be held").
    struct UseTargetHooks {
        /// The owner test of a holdable body (after IsHoldableShape). Empty: IsHoldable(sim, e, false).
        std::function<bool(scene::Entity)> holdable;
        /// The tie key. Empty: the NetId value when the entity has one, else the entity id.
        std::function<uint32_t(scene::Entity)> key;
    };
    /// @brief The nearest target of any kind the look ray picks at `tick`: a usable mechanism's use box, a
    /// holdable body; terrain, block boxes and bodies held by others occlude. Info and HeldByOther when only
    /// a non-usable mechanism or a held body is in front. `hooks`: the per-side owner test and tie key.
    bool FindUseTarget(const Simulation& simulation, const glm::dvec3& eye, const glm::vec3& dir, uint32_t tick, UseTarget& out,
                       const UseTargetHooks* hooks = nullptr);
    /// @brief The prompt's hysteresis: the ray still meets `entity`'s use box inflated by `inflate` metres.
    bool RayMeetsUseBox(const Simulation& simulation, scene::Entity entity, const glm::dvec3& eye, const glm::vec3& dir,
                        uint32_t tick, float inflate);
    /// @brief A use decided at `tick`: the segments it made (lever first, then its target) go to `changes`.
    /// [mech-5] `userTeam`: the user's team; a mechanism (or a lever's target) with an ownerTeam answers Locked to any other.
    UseResult ApplyUse(Simulation& simulation, const UseTarget& target, const glm::dvec3& eye, uint32_t tick, uint32_t leadTicks,
                       std::vector<MechanismChange>& changes, uint8_t userTeam = 0);
    /// @brief [mech-5] True when a player of `team` may not use `m` (its ownerTeam is set and differs).
    bool TeamLocked(const Mechanism& m, uint8_t team);

    // ---------------------------------------------------------------------------------------------
    //  [mech-5] Crush damage (mechanisms.md "Crush damage: [mech-5] as built"): a server sweep.
    // ---------------------------------------------------------------------------------------------

    inline constexpr int16_t kCrushDamage = 40;          ///< a landing portcullis or drawbridge
    inline constexpr int16_t kLoadCrushDamage = 30;      ///< a falling load (a cut rope's)
    inline constexpr uint32_t kCrushWindowTicks = 6;     ///< the last ticks of a closing segment, its arrival included
    inline constexpr float kLoadCrushSpeed = 3.0f;       ///< m/s down a load must fall at to crush
    inline constexpr uint32_t kLoadCrushTicks = 180;     ///< a load crushes for this long after its rope was cut

    struct CrushCandidate {
        uint8_t key = 0;             ///< slot + 1
        glm::vec3 feet{0.0f};
    };
    struct Crush {
        uint8_t key = 0;
        scene::Entity by = scene::kNoEntity;
        bool load = false;           ///< a falling load (kLoadCrushDamage), else a mechanism (kCrushDamage)
    };
    /// @brief The players crushed at `tick`, each once per closing segment of a mechanism and once per falling load: a
    /// Portcullis or Drawbridge in the last kCrushWindowTicks of a segment toward minPos whose posed solid voxels meet the
    /// capsule's box (2 cm inside, as PushOutOfMechanisms), and the load of a rope cut within kLoadCrushTicks falling faster
    /// than kLoadCrushSpeed whose bounds meet that box. Candidates and mechanisms in a fixed order.
    std::vector<Crush> FindCrushes(Simulation& simulation, uint32_t tick, std::span<const CrushCandidate> players, const PlayerTuning& tuning);
    /// @brief What a template's mechanisms are called, for the prompts (docs/design/mechanisms.md "Names"): a gate's prompt
    /// tells where its lever is, a lever's names its gate. Found by the spawn voxel, so a client that made the same plan
    /// needs no message. Presentation only.
    class MechanismLabels {
    public:
        struct Label {
            std::string name, where;
            glm::ivec3 bar{0};        ///< a barred door: its bar's spawn voxel
            bool barred = false;      ///< a door with a bar
            bool isBar = false, cauldron = false, bell = false;
        };
        MechanismLabels() = default;
        explicit MechanismLabels(std::span<const TemplateMechanism> mechanisms);
        const Label* Find(const glm::ivec3& spawnVoxel) const;

    private:
        std::map<std::array<int, 3>, Label> m_Labels;
    };
    /// @brief HUD text of a target: "[E] Open", "[E] Close", "[E] Raise gate", "[E] Lower gate", "Gate - opened by a lever",
    /// "Lift - step on", "Locked". With `labels`: "[E] Raise the outer portcullis", "Outer portcullis - lever in the room above". With `eye`: a
    /// door whose thrown bar is on its other side answers "Barred from the other side".
    std::string UsePrompt(const Simulation& simulation, const UseTarget& target, uint32_t tick, bool& greyed, const MechanismLabels* labels = nullptr,
                          const glm::dvec3* eye = nullptr);
    /// @brief The thrown `bar` of `door` refuses an eye on the door's other side.
    bool BarredAgainst(const Simulation& simulation, scene::Entity door, scene::Entity bar, const glm::dvec3& eye, uint32_t tick);

    // ---------------------------------------------------------------------------------------------
    //  The open castle (docs/design/castle-siege.md "The open castle"): its gates stand open outside the event.
    // ---------------------------------------------------------------------------------------------

    inline constexpr uint32_t kCastleKeeperTicks = 1800;   ///< a gate lowered or a bar thrown in the open castle goes back after 30 s

    /// @brief Raises every lowered portcullis, with its lever where it has one, and draws every thrown bar, of `mechanisms` (one template's
    /// entities). A gate and its lever move together, so the lever's next use does what its prompt says. A jammed or freed
    /// gate stays. The segments go to `changes`.
    void OpenCastle(Simulation& simulation, std::span<const scene::Entity> mechanisms, uint32_t tick, uint32_t leadTicks, std::vector<MechanismChange>& changes);
    /// @brief The same for those that stand shut since kCastleKeeperTicks: whoever shut a gate of the open castle shuts nobody
    /// out or in for longer.
    void StepCastleKeeper(Simulation& simulation, std::span<const scene::Entity> mechanisms, uint32_t tick, uint32_t leadTicks, std::vector<MechanismChange>& changes);
    /// @brief The gates of `levers` go down with their levers, whatever moved them last: a gate that is down stays down, a
    /// gate on its way up turns back. A jammed or locked gate stays. The segments go to `changes`.
    void ShutCastleGates(Simulation& simulation, std::span<const scene::Entity> levers, uint32_t tick, uint32_t leadTicks, std::vector<MechanismChange>& changes);

    // ---------------------------------------------------------------------------------------------
    //  The winch ([mech-3], docs/design/mechanisms.md "The siege kit: [mech-3] as built").
    // ---------------------------------------------------------------------------------------------

    inline constexpr uint32_t kWinchMaxCrew = 3;
    inline constexpr uint32_t kWinchReleaseTicks = 12;   ///< E up (or the look off the box) this long leaves the crew
    inline constexpr uint16_t kChainDropTicks = 60;      ///< a drawbridge whose last chain is cut falls in 1 s

    /// @brief Server and offline state of a winch: who held E on it last, the crew of its last decision.
    struct WinchCrew {
        std::vector<std::pair<uint8_t, uint32_t>> held;   ///< (holder, last tick seen holding), by holder
        uint8_t crew = 0;
        bool lowering = false;                            ///< the direction fixed when the crew formed
    };
    /// @brief "[E] Hold to raise [###.......]" / "[E] Hold to lower ...": the target's progress from its timetable.
    std::string WinchPrompt(const Simulation& simulation, scene::Entity winch, uint32_t tick);
    /// @brief Every tick, for every player with E held: notes `holder` on the first winch (in mechanism order) whose
    /// use box, grown by kPromptHysteresis, its look ray meets within reach at `tick`. True when it noted one.
    /// [mech-5] A winch team-locked against `team` (TeamLocked) is skipped.
    bool NoteWinchHolder(Simulation& simulation, uint8_t holder, const glm::dvec3& eye, const glm::vec3& dir, uint32_t tick, uint8_t team = 0);
    /// @brief Every tick after the players: a winch not decided in the last kMechanismBusyTicks counts its crew (the
    /// holders seen in the last kWinchReleaseTicks, at most kWinchMaxCrew); a change gives its target a segment, starting
    /// after `leadTicks`: crew 0 stops it, a crew of n moves it at the winch's open (raise) or close (lower) ticks x 2 /
    /// (n + 1) for the whole range. The segments go to `changes`.
    void StepWinches(Simulation& simulation, uint32_t tick, uint32_t leadTicks, std::vector<MechanismChange>& changes);

    struct MechanismHit {
        uint32_t removed = 0;
        bool freed = false;         ///< door or portcullis off its hinge (MechanismFlag_Freed)
        bool broken = false;        ///< lever destroyed (MechanismFlag_Broken)
    };
    /// @brief The damage rule on one mechanism at `centre` (aimed: the caller checked kMechanismHitRadius).
    /// Appends to `into` (objectsHit, fragments, objectEvents, mechanismChanges).
    MechanismHit DamageMechanism(Simulation& simulation, scene::Entity entity, const glm::dvec3& centre, uint16_t powerQ,
                                 BlastResult& into);
    /// @brief A cast that resolved on a mechanism's body: no terrain operation, DamageMechanism, the push to other bodies.
    BlastResult MechanismBlast(Simulation& simulation, scene::Entity target, const voxel::SphereQ& sphere, uint16_t power);
    /// @brief Metres from `point` to the mechanism's posed model box (0 inside).
    float DistanceToMechanism(const Simulation& simulation, scene::Entity entity, const glm::dvec3& point);
    /// @brief Offline and server: frees a door or portcullis (Dynamic, no Mechanism component) or breaks a lever.
    void ReleaseMechanism(Simulation& simulation, scene::Entity entity, uint32_t tick, uint8_t flag, std::vector<MechanismChange>& changes);

    // ---------------------------------------------------------------------------------------------
    //  Holding a small object with E (docs/design/mechanisms.md "One use key: E").
    // ---------------------------------------------------------------------------------------------

    inline constexpr float kHoldDistance = 1.5f, kHoldClearance = 0.1f, kHoldMaxExtent = 1.25f;   ///< metres
    inline constexpr float kHoldDrop = 0.5f;               ///< metres: the hold anchor below the eye
    inline constexpr float kHoldMaxVolume = 0.6f;          ///< m^3 of solid voxels
    inline constexpr uint32_t kHoldPinnedTicks = 30, kHoldBusyTicks = 12;
    inline constexpr uint32_t kHoldGroundTicks = 30;       ///< a body stood on this recently is not a pick-up
    inline constexpr int16_t kHoldPitchLimit = 16384;      ///< 45 deg in PlayerInput pitch units
    inline constexpr float kThrowSpeed = 6.0f;             ///< m/s along the look
    inline constexpr float kHoldReleaseMin = 0.3f;         ///< metres: the release fix-up's nearest centre
    static_assert(kHoldDistance >= 0.8660254f * kHoldMaxExtent + kHoldClearance);

    /// @brief How a hold moves its body (mechanisms.md "The drag"). Not wire format.
    enum class HoldStyle : uint8_t {
        Pose = 0,   ///< kinematic in Layer::Held, posed at the hold point every tick (a session's client copy)
        Drag = 1,   ///< dynamic in Layer::Dragged, pulled toward the hold point by a capped, damped spring
    };
    inline constexpr float kDragFrequency = 10.0f;     ///< rad/s: the spring's natural frequency
    inline constexpr float kDragDampingRatio = 1.0f;   ///< critically damped, relative to the holder's velocity
    inline constexpr float kDragMaxAccel = 40.0f;      ///< m/s^2: the most a light object gets, the support against gravity included
    inline constexpr float kDragMaxForce = 18000.0f;   ///< N: the most a heavy object gets, so it lags ...
    inline constexpr float kDragMinAccel = 15.0f;      ///< m/s^2: ... but every holdable object can still be lifted
    inline constexpr float kDragMaxSpeed = 8.0f;       ///< m/s: the object's speed relative to its holder
    inline constexpr float kDragTurnRate = 8.0f;       ///< 1/s: the turn toward the hold yaw
    inline constexpr float kDragSpinBlend = 0.25f;     ///< per tick: how much of the wanted spin replaces the body's own
    inline constexpr float kDragMaxSpin = 8.0f;        ///< rad/s
    inline constexpr float kDragStrainDistance = 0.6f; ///< m from the hold point: the prompt turns amber
    inline constexpr float kDragDropDistance = 2.5f;   ///< m from the hold point ...
    inline constexpr float kDragDropSeconds = 1.0f;    ///< ... for this long drops it (HoldEnd::Pinned)

    /// @brief Why a hold ended (EntityRelease). Values are wire format.
    enum class HoldEnd : uint8_t { Drop = 1, Throw = 2, HolderDead = 3, HolderGone = 4, Damaged = 5, Pinned = 6 };
    inline constexpr uint8_t kMaxHoldEnd = 6;

    /// @brief Where a hold is posed and released besides the holder: the play area and the other players.
    struct HoldEnv {
        PlayerTuning tuning;
        PlayArea area;                         ///< sim::PlayAreaOf(region, tuning) in a session; PlayArea{} offline
        std::span<const glm::vec3> playerFeet; ///< every player's feet (the release fix-up's capsules)
    };

    /// @brief clamp(pitch, -kHoldPitchLimit, kHoldPitchLimit) / 256.
    int8_t HoldPitch(int16_t pitch);
    /// @brief llround(kHoldMaxVolume / vs^3): the most solid voxels a holdable body may have.
    uint32_t HoldMaxVoxels(float voxelSize);
    /// @brief The object's yaw at the pick-up less the holder's, in PlayerInput yaw units.
    uint16_t RelYawAtPickup(const glm::quat& rotation, uint16_t holderYaw);
    /// @brief feet + (0, eyeHeight - kHoldDrop, 0): where a hold hangs from.
    glm::dvec3 HoldAnchor(const glm::vec3& feet, const PlayerTuning& tuning);
    /// @brief Every side: VoxelBody and RigidBody, no Mechanism, no Held, every extent at most kHoldMaxExtent,
    /// solid voxels in [debrisBodyVoxels, HoldMaxVoxels].
    bool IsHoldableShape(const Simulation& simulation, scene::Entity entity);
    /// @brief Server and offline: the shape test, RigidBody::motion == Dynamic, and with `replicatedOnly` a NetId != 0.
    bool IsHoldable(const Simulation& simulation, scene::Entity entity, bool replicatedOnly);
    /// @brief The pick-up path: the sphere of the object's radius swept from `anchor` to its centre meets no solid
    /// voxel and no mechanism block box.
    bool PickupPathClear(const Simulation& simulation, scene::Entity entity, const glm::dvec3& anchor);

    struct HeldPose {
        MechanismPose pose;          ///< shape origin and rotation
        float distance = 0.0f;       ///< d: anchor to the object's centre
        bool pinned = false;
    };
    /// @brief The pose of `held` for a holder at `feet` looking (yaw, holdPitch * 256); mechanisms at `tick` clamp it.
    HeldPose HeldPoseAt(const Simulation& simulation, scene::Entity held, const glm::vec3& feet, uint16_t yaw, int8_t holdPitch,
                        const HoldEnv& env, uint32_t tick);
    /// @brief Authority: picks `entity` up for `holder` (None, Busy or NoTarget); `out` is the EntityHold. `stoodOn`:
    /// a player stood on the body within kHoldGroundTicks (the caller knows; offline the own ground body now).
    /// `style` Drag keeps the body dynamic in Layer::Dragged with continuous collision; Pose makes it kinematic in
    /// Layer::Held.
    UseResult BeginHold(Simulation& simulation, scene::Entity entity, uint8_t holder, uint16_t yaw, uint32_t tick,
                        uint32_t lastChangeTick, bool anyChange, bool stoodOn, bool replicated, HoldChange& out,
                        HoldStyle style = HoldStyle::Pose);
    /// @brief Every tick after the players, before the physics step. Pose: MoveKinematic to the pose; with
    /// `authority` counts pinned ticks and returns true at kHoldPinnedTicks. Drag: sets the velocities of one step
    /// of the spring toward the pose; with `authority` counts the ticks the body is over kDragDropDistance from
    /// it and returns true after kDragDropSeconds. True: the caller ends the hold Pinned.
    bool StepHeld(Simulation& simulation, scene::Entity entity, const PlayerState& holder, uint16_t yaw, int8_t holdPitch,
                  const HoldEnv& env, uint32_t tick, bool authority);
    /// @brief Server and offline: ends the hold at `pose` (a fix-up out of walls, bodies and players), Dynamic,
    /// quantised `velocity`; `out` is the EntityRelease. `anchor` (the holder's; nullptr for Damaged and
    /// HolderGone) enables the fix-up; a drag has none (its body is where the physics put it).
    void EndHold(Simulation& simulation, scene::Entity entity, HoldEnd reason, const MechanismPose& pose, const glm::vec3& velocity,
                 const glm::dvec3* anchor, const HoldEnv& env, uint32_t tick, bool replicated, HoldChange& out);
    /// @brief The pose and velocity a hold ends with (server and offline).
    struct HeldRelease {
        MechanismPose pose;
        glm::vec3 velocity{0.0f};
    };
    /// @brief Pose: the hold pose and ReleaseVelocity. Drag: the body's own pose and velocity, plus kThrowSpeed along
    /// the look for a Throw.
    HeldRelease ReleaseOf(const Simulation& simulation, scene::Entity entity, HoldEnd reason, const PlayerState& holder, uint16_t yaw,
                          int16_t pitch, const HoldEnv& env, uint32_t tick);
    /// @brief The velocities one drag tick gives a body.
    struct DragMotion {
        glm::vec3 linear{0.0f};
        glm::vec3 spin{0.0f};
    };
    /// @brief One tick of the drag spring (mechanisms.md "The drag") for a body with its centre, velocity, rotation and
    /// spin, toward `goal` / `goalRotation`. The linear velocity holds the support against gravity: a caller that
    /// integrates without Jolt adds gravity * dt itself.
    DragMotion DragVelocities(const glm::vec3& centre, const glm::vec3& velocity, const glm::quat& rotation, const glm::vec3& spin,
                              const glm::vec3& goal, const glm::quat& goalRotation, const glm::vec3& holderVelocity, float mass,
                              const glm::vec3& gravity, float dt);
    /// @brief Pose: the pose is pinned. Drag: the body is over kDragStrainDistance from its hold point.
    bool HoldStrained(const Simulation& simulation, scene::Entity entity, const glm::vec3& feet, uint16_t yaw, int8_t holdPitch,
                      const HoldEnv& env, uint32_t tick);
    /// @brief Throw: the holder's velocity plus kThrowSpeed along the look; every other reason: the holder's velocity.
    glm::vec3 ReleaseVelocity(HoldEnd reason, const glm::vec3& holderVelocity, uint16_t yaw, int16_t pitch);
    /// @brief A client copy (kinematic, never simulated): `hold` emplaces Held and Layer::Held; a release removes
    /// Held and teleports to the release pose. The layer after a release and the samples are the caller's (net).
    void ApplyHoldChange(Simulation& simulation, scene::Entity entity, const HoldChange& change);
    /// @brief "[E] Drop   [LMB] Throw".
    std::string HoldPrompt();
    /// @brief A velocity as the wire carries it: int16 per axis in 1/256 m/s (net::QuantizeVelocity forwards here).
    glm::vec3 QuantizeVelocity(const glm::vec3& velocity);
}
