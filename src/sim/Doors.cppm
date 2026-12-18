module;

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <set>
#include <vector>

export module vortex.sim:doors;

import vortex.voxel;
import vortex.scene;
import :simulation;
import :region;
import :blast;

// The open world's building doors (engine/docs/design/mechanisms.md "Building doors"): a hinged Door in every doorway a
// land structure cuts, planned from the structure plan (the same on a server and on every machine), and the set of them
// one simulation holds near its players. GPU-free.

export namespace vortex::sim {

    /// @brief What a planned mechanism of the door set is (not wire format).
    enum class TrapKind : uint8_t {
        None = 0,      ///< a building door
        Slab = 1,      ///< [tower-2d] a sliding slab of the summit tower
        Blade = 2,     ///< [trap-1] a swinging blade or log (voxel::LandTrapBlade)
        Crumble = 3,   ///< [trap-1] a crumbling block (voxel::LandTrapCrumble)
        Seal = 4,      ///< the roof seal of the summit tower (voxel::TowerArena::portal), driven by the fight over it
        Lift = 5,      ///< [phys-6] a lift's pad (voxel::LandLift): a rideable slide, up for half its cycle
    };
    /// [trap-1] Keys of the traps' mechanisms: kTrapKeyBase + site index * 256 + trap index (the doors' keys are site
    /// index * 8 + doorway).
    inline constexpr uint32_t kTrapKeyBase = 1u << 30;
    /// The trap index of a site's roof seal.
    inline constexpr uint32_t kRoofSealTrap = 255;
    /// Ticks the roof seal slides.
    inline constexpr uint16_t kRoofSealTicks = 90;
    /// [phys-6] Keys of the lifts: kLiftKeyBase + site index * 8 + lift index.
    inline constexpr uint32_t kLiftKeyBase = 1u << 29;
    /// [phys-6] Ticks a lift waits at each end of its way, and its peak speed in 1/16 voxel a second (under kRideMaxSpeedQ).
    inline constexpr uint16_t kLiftWaitTicks = 180;
    inline constexpr int32_t kLiftSpeedQ = 230;

    /// @brief One building door of a plan: its name, where its doorway is, and its leaf as a template mechanism.
    struct BuildingDoor {
        /// The door's name in its plan: site index * 8 + doorway index (a site has at most 8 doorways).
        uint32_t key = 0;
        voxel::LandStructureKind kind = voxel::LandStructureKind::House;
        glm::dvec3 middle{0.0};          ///< metres: the doorway's middle on its sill
        /// metres: no player may stand nearer the middle than this when the door is built (half the leaf's width plus
        /// kDoorKeepClearMargin, at least kDoorKeepClearMin), so a closed leaf is never built into a player.
        double keepClear = 1.5;
        TemplateMechanism leaf;          ///< one Door, usable with E, hinged on one jamb (DoorSet builds it from a copy of the model)
        /// [tower-2d] A summit tower's sliding slab (voxel::SummitTowerSlab) when periodTicks > 0: `leaf` is a Portcullis-kind
        /// slab, in the wall at minPos, out at maxPos. DoorSet::Step drives it: out from `phaseTicks + n * periodTicks`,
        /// back in `outTicks` later. A door has periodTicks 0.
        uint16_t periodTicks = 0, phaseTicks = 0, outTicks = 0;
        TrapKind trap = TrapKind::None;
        /// [trap-1] A Blade (periodTicks > 0, outTicks = periodTicks / 2: a swing each way): the hazard line under the
        /// bottom of its swing, from `hazardA` to `hazardB` in q (1/16 voxel), the way it swings toward maxPos; a swing
        /// toward minPos runs it the other way. Its reach round the line in q.
        glm::ivec3 hazardA{0}, hazardB{0};
        uint16_t hazardRadiusQ = 0;
        /// [trap-1] A Crumble: the top of the block in its place (world metres); feet on it make it sag and fall.
        glm::vec3 topMin{0.0f}, topMax{0.0f};
    };

    /**
     * @brief The doors of every doorway the land structures cut (voxel::LandStructureSite::plan.openings: houses,
     * longhouses, barns, the chapel, farmsteads, burned rows, tower stumps, ruined halls, shepherd huts), in plan order.
     * @details The leaf fills the doorway's air (its width and its height, voxels of the plan's own edge rule) in the
     * middle of the wall, one voxel thick; it swings both ways about the hinge jamb (away from the user). The hinge side
     * comes from an integer hash of the doorway's voxels; a ruin (a burned farmstead or row, a tower stump, a ruined hall)
     * keeps a door in 3 of 4 doorways, by the same hash. Integers and the plan's floats only: every machine makes the
     * same doors. A site's lifts (voxel::LandLift) follow as rideable slides. A summit tower adds its sliding slabs (voxel::SummitTowerCourse::slabs), keys site index * 8 + slab.
     */
    std::vector<BuildingDoor> PlanBuildingDoors(const voxel::LandStructures& structures, float voxelSize, const voxel::WorldMaterials& m);

    /// @brief What a door set holds and builds (mechanisms.md "Building doors", "Budgets").
    struct DoorBudget {
        double buildMetres = 48.0;   ///< a door this near a player (x and z) is built
        double dropMetres = 64.0;    ///< a door farther than this from every player goes
        uint32_t maxLive = 32;       ///< doors one simulation holds at most
        uint32_t buildsPerStep = 4;  ///< doors made in one step at most
    };
    /// @brief The ticks between two steps of a door set (server and offline).
    inline constexpr uint32_t kDoorStepTicks = 10;
    /// metres added to half a leaf's width for its keep-clear distance (a player's capsule radius and some room)
    inline constexpr double kDoorKeepClearMargin = 0.6;
    /// metres: the smallest keep-clear distance
    inline constexpr double kDoorKeepClearMin = 1.5;

    /// @brief What one step did.
    struct DoorStepResult {
        std::vector<std::pair<uint32_t, scene::Entity>> built;   ///< key and entity of every door made, in build order
        uint32_t dropped = 0;                                     ///< doors taken away (far, or over the budget)
        std::vector<uint32_t> lost;                               ///< keys of doors destroyed or freed by damage
        /// [tower-2d] the segments the step gave the live sliding slabs (not those built in this step: their spawn carries
        /// them); a server sends each as a MechanismMove
        std::vector<MechanismChange> moves;
        uint32_t crumbled = 0;   ///< [trap-1] crumbling blocks set off in this step
    };
    /// @brief [tower-2d] Ticks ahead of its start a sliding slab's segment is given (DoorSet::Step runs every
    /// kDoorStepTicks): at least kMechanismLeadMax, so every client has it before it starts.
    inline constexpr uint32_t kSlabLeadTicks = 30;
    /// [trap-1] A crumbling block: feet on it give it a sag of kDropSagQ / 2 (the tell, solid) from kCrumbleLeadTicks
    /// after the step that saw them, for kCrumbleSagTicks, then a fall of its drop in kCrumbleFallTicks (a ghost); it
    /// rises back kCrumbleDownTicks after it landed, in kCrumbleRiseTicks.
    inline constexpr uint32_t kCrumbleLeadTicks = 24;
    inline constexpr uint16_t kCrumbleSagTicks = 30, kCrumbleFallTicks = 30, kCrumbleDownTicks = 240, kCrumbleRiseTicks = 90;

    /**
     * @brief The building doors one simulation holds now: built near its players once their chunks are loaded, taken
     * away when every player is far, never more than the budget.
     * @details A step (every kDoorStepTicks):
     * 1. A door whose entity is gone, or whose mechanism is Freed or Broken, is lost: forgotten, its key reported (the
     *    owner keeps it from being built again, `broken`).
     * 2. A door farther than `dropMetres` from every player, or whose chunks left the window, is destroyed
     *    (sim::Despawn, DespawnReason::Destroyed).
     * 3. Doors within `buildMetres` of a player and with no player within 1.5 m (one in the doorway would stand inside
     *    the leaf), not built, not in `broken`, with every chunk of the leaf's box loaded,
     *    are built nearest first (then by key), at most `buildsPerStep`, while fewer than `maxLive` live. When the
     *    budget is full and a candidate is nearer than the farthest live door, that door goes if it is past
     *    `buildMetres` and at rest.
     * A dented door that is taken away comes back whole. Visit orders are the plan's and the keys': no hash map order.
     */
    class DoorSet {
    public:
        DoorSet() = default;
        DoorSet(std::shared_ptr<const std::vector<BuildingDoor>> plan, DoorBudget budget = {});

        /// `broken`: the keys not to build (a server's, shared by its zones); none: the set's own record of its lost doors.
        DoorStepResult Step(Simulation& simulation, std::span<const glm::dvec3> players, const std::set<uint32_t>* broken = nullptr);
        /// @brief Sends the live seal `key` up (shut) or down (open) from `start` on. The change for the owner to send, or
        /// none when it is not built or goes there already.
        std::optional<MechanismChange> DriveSeal(Simulation& simulation, uint32_t key, bool shut, uint32_t start);
        size_t Broken() const { return m_Broken.size(); }
        /// @brief Forgets every door without touching the scene (something else destroyed every body: a castle reset).
        void Forget() { m_Live.clear(); }
        bool Planned() const { return m_Plan && !m_Plan->empty(); }
        size_t Live() const { return m_Live.size(); }
        /// @brief Key -> entity of every live door.
        const std::map<uint32_t, scene::Entity>& Doors() const { return m_Live; }
        const BuildingDoor* Find(uint32_t key) const;

    private:
        std::shared_ptr<const std::vector<BuildingDoor>> m_Plan;
        std::map<uint32_t, size_t> m_Index;          ///< key -> plan index
        DoorBudget m_Budget;
        std::map<uint32_t, scene::Entity> m_Live;
        std::set<uint32_t> m_Broken;                 ///< the lost doors, when Step is given no `broken`
    };
}
