module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

export module vortex.voxel:landstructures;

import :chunk;
import :material;
import :land;
import :fort;

// Small themed structures over the starter region (engine/docs/design/land.md "Wayside structures"): ruins of the
// Unmaking and outposts of setting.md 5.1 and 5.7, planned from the baked map and stamped inside chunk generation with
// the fort's records. Like the fort plan, the plan uses only +, -, *, /, sqrt and floor on floats and integer hashes, so
// every machine makes the same records.

export namespace vortex::voxel {

    /// @brief The structure types. The values name them in logs and tests only (nothing is sent).
    enum class LandStructureKind : uint8_t {
        Farmstead = 0,    ///< a burned farmstead: a stone ground floor, its upper storey left as charred post stumps
        BurnedRow = 1,    ///< a fragment of a burned timber quarter: 2-3 narrow plots side by side, facing a road
        TowerStump = 2,   ///< a felled stage tower: a hollow stone stump, its fallen stage lying in a rubble line
        ChimeTower = 3,   ///< a wayside log chime tower: 4 posts, braces, a platform, a pyramid roof and an iron bell
        Waystone = 4,     ///< a Ledgerwards waystone beside a road, sometimes under a small roofed shrine
        HillTower = 5,    ///< an open-backed hill-fort tower on a slope, with stubs of its curtain wall
        WallRun = 6,      ///< a breached border wall: a rubble-core run with a slumped breach and rubble mounds
        Well = 7,         ///< a roadside well: a stone curb, a shaft, posts, a crossbeam and a small roof
        RuinedHall = 8,   ///< a roofless stone hall: ragged walls, a tall gable front with a door, a tally block, a fallen corner
        WoodcutterCamp = 9,   ///< a woodcutter's camp: a roofed shelter on posts, a log pile, a chopping block, a fire ring
        ShepherdHut = 10, ///< a shepherd's stone hut with a thatched roof beside a dry-stone sheep pen
        StoneRing = 11,   ///< a ring of Ledgerwards marker stones round a tally slab, 2 of them fallen
        House = 12,       ///< a lived-in house in 3 sizes: a stone ground floor, a timber upper storey on the 2 larger, a pitched roof
        Garden = 13,      ///< a fenced kitchen garden: beds of plants, a gate gap, a scarecrow
        Field = 14,       ///< a field of crops in furrows that step with the ground, a low fence on 2 sides
        Pen = 15,         ///< a wattle pen with a gate gap and a water trough
        Longhouse = 16,   ///< the village's longhouse (its inn): one long hall with 2 hearths, a long table and a sign
        Smithy = 17,      ///< an open-fronted smithy: a forge and its chimney, an anvil, a trough
        Market = 18,      ///< the village plaza on the spawn: paving, a well, 3 roofed stalls, crates and barrels
        VillageGate = 19, ///< a timber gate over a road where it leaves the village, with palisades either side
        Barn = 20,        ///< a plank barn on a stone plinth with a wide door and hay at the back
        Chapel = 21,      ///< the Ledgerwards' chapter house: a stone hall with a tally block and a chime tower at its corner
        GoblinDungeon = 22,   ///< the goblins' rooms in the starter cave (or dug under the ground off the map): 6 rooms and their tunnels
        VillageWall = 23, ///< an arc of the village ring: a dry-stone wall with gates, breaches and a shallow ditch outside
        SummitTower = 24, ///< the summit's tower with the movement course inside (summit-tower.md), planned at the landmark only
    };
    inline constexpr int kLandStructureKinds = 25;

    /// @brief The name of a kind in logs ("farmstead", "burned row", ...).
    const char* LandStructureName(LandStructureKind kind);

    /// @brief What a kind belongs to: the wayside fill of the starter region, the village, the cave's dungeon, or a
    /// landmark's own structure (the summit tower).
    enum class LandStructureGroup : uint8_t { Wayside = 0, Village = 1, Dungeon = 2, Landmark = 3 };
    LandStructureGroup LandStructureGroupOf(LandStructureKind kind);

    /// @brief Why a site stands where it stands (engine/docs/design/settlements.md "Roles"). Logs and tests only.
    enum class LandRole : uint8_t {
        Waypost = 0,      ///< a junction or a crossing of the routes
        Lookout = 1,      ///< a hill over a road
        Farm = 2,         ///< flat fertile ground near water and a road
        Hamlet = 3,       ///< a few houses round a well
        BurnedFarm = 4,   ///< a farm of the Unmaking's ruins
        Woodcutter = 5,   ///< a forest edge near a route
        Shepherd = 6,     ///< pasture slopes far from roads
        OldSite = 7,      ///< a rise far from every road
        Border = 8,       ///< a ridge far from roads
        Village = 9,      ///< the town round the village point
        Dungeon = 10,     ///< the goblins in the starter cave
        Summit = 11,      ///< the summit's tower at the landmark
    };
    inline constexpr int kLandRoles = 12;
    const char* LandRoleName(LandRole role);

    /// @brief One placed structure: what it is, where, and its records (Box, Beam and Roof only).
    struct LandStructureSite {
        LandStructureKind kind = LandStructureKind::Farmstead;
        LandStructureGroup group = LandStructureGroup::Wayside;   ///< what planned it (not in LandStructuresHash)
        LandRole role = LandRole::Waypost;                        ///< why it stands here (not in LandStructuresHash)
        int cluster = -1;                                         ///< the sites of one cluster share it (not in LandStructuresHash)
        glm::vec2 at{0.0f};       ///< world metres of the footprint's middle
        int turn = 0;             ///< quarter turns (0..3) of the front, which faces +x at turn 0 and turns towards +z
        float ground = 0.0f;      ///< the floor level in metres (the footprint's lowest ground)
        float radius = 0.0f;      ///< metres from `at` that hold every record's footprint
        FortPlan plan;            ///< `records` in stamp order; the other fields stay unset
        glm::ivec3 min{0}, max{0};   ///< voxel bounds of every record, [min, max)
        std::vector<glm::vec3> gates;   ///< a village ring arc's gates: the middle of each on its ground (not in LandStructuresHash)
        /// A village ring arc's gate openings, one per `gates` entry: the inner faces of its two posts (world metres, x and z),
        /// the lowest ground in it (the floor) and whether a road goes through (not in LandStructuresHash). The village's
        /// doors hang here (sim::VillageGateTemplate).
        struct GateSpan {
            glm::vec2 a{0.0f}, b{0.0f};
            float floor = 0.0f;
            bool road = false;
        };
        std::vector<GateSpan> gateSpans;
    };

    /// @brief Every structure of a map and a spatial index of their voxel bounds.
    struct LandStructures {
        std::vector<LandStructureSite> sites;
        int bucket = 256;                     ///< voxels per index cell along x and z
        glm::ivec2 cellMin{0}, cells{0};      ///< the index's first cell and size
        std::vector<std::vector<uint32_t>> index;   ///< site indexes per cell (x fastest)
    };

    /**
     * @brief Places the structures on the starter region's fine grid by reason (engine/docs/design/settlements.md
     * "The settlement planner"): the land's features every 10 m, then each role's clusters where the features give it a
     * reason, best score first, within a quota per region; the same kind 300 m from itself outside a cluster, clusters
     * 38 m apart, clear of water, routes, Hollowkeep's site and its approach, and the village, landing, cave and
     * landmark. None without a fine grid.
     */
    LandStructures PlanLandStructures(const LandMap& map, const LandGeneratorSettings& land);

    /// @brief Plans one structure of `kind` at world metres `at` on the map's ground, its front turned `turn` quarter turns,
    /// its hashed choices taken from `hash` (PlanLandStructures places each site with it; the structure bench calls it
    /// directly).
    LandStructureSite PlanLandStructureAt(const LandMap& map, const LandGeneratorSettings& land, LandStructureKind kind, glm::vec2 at, int turn,
                                          uint32_t hash);

    /// @brief A hash of every site and record (the kinds, the places, every record field's bits).
    uint64_t LandStructuresHash(const LandStructures& structures);

    /// @brief The sites whose voxel bounds meet columns [x0, x1) x [z0, z1), in plan order.
    void LandStructuresIn(const LandStructures& structures, int x0, int z0, int x1, int z1, std::vector<uint32_t>& out);

    /// @brief The lowest and highest voxel rows the structures write in columns [x0, x1) x [z0, z1); false if none.
    bool LandStructureRows(const LandStructures& structures, int x0, int z0, int x1, int z1, int& lo, int& hi);

    /// @brief True when world metres (x, z) lie within `margin` of a structure's voxel bounds.
    bool NearLandStructure(const LandStructures& structures, float voxelSize, float x, float z, float margin);

    /// @brief The colour of a kind on the structures' review picture (RGB).
    std::array<uint8_t, 3> LandStructureColour(LandStructureKind kind);

    /// @brief The starter picture (`land_starter.png`) with every site's voxel bounds drawn in its kind's colour: the
    /// review picture of the plan (`vortex_land` writes it as `land_structures.png`).
    bool WriteLandStructuresPicture(const LandMap& map, const LandGeneratorSettings& settings, const LandStructures& structures,
                                    const std::filesystem::path& path, std::string& error);

    /// @brief Writes the structures' voxels into one chunk (after the ground and the plants: they replace them).
    void StampLandStructures(const LandStructures& structures, const WorldMaterials& materials, float voxelSize, const glm::ivec3& coord,
                             const float* ground, Chunk& chunk);

    /// @brief Builds the spatial index of `structures.sites` (PlanLandStructures does it; a test that makes its own sites
    /// calls it before LandStructuresIn or StampLandStructures).
    void IndexLandStructures(LandStructures& structures, float voxelSize);

    /// @brief The first site of `kind`, or null.
    const LandStructureSite* FindLandStructure(const LandStructures& structures, LandStructureKind kind);

    // --- The summit tower's course (engine/docs/design/summit-tower.md) -------------------------------------------

    /// @brief The movement spell a stage of the course teaches. The values name them in logs and the HUD only.
    enum class TowerMove : uint8_t {
        Updraft = 0,          ///< a tap on the floor under the feet: the Lift carries the caster up through a hole
        Dash = 1,             ///< a tap along the aim: 8 m across a pit under a low ceiling
        PermafrostClimb = 2,  ///< a tap on a wall: ice ledges up its face, then jumps from ledge to ledge
        SpireStairs = 3,      ///< Rising Spire, a tap on a wall: knit stairs from the floor up to its top
        MeteorLeap = 4,       ///< a tap at the landing: the caster's own arc over a pit to a higher deck
        SpireBridge = 5,      ///< Rising Spire drawn across a chasm (a Rise from `from` to `aim`): a knit deck
    };
    inline constexpr int kTowerMoves = 6;
    /// @brief The spell's name on the HUD ("Updraft", "Dash", "Permafrost Climb", "Rising Spire", "Meteor Leap", ...).
    const char* TowerMoveSpell(TowerMove move);

    /// @brief An axis-aligned box in world metres; `Contains` tests feet.
    struct TowerBox {
        glm::vec3 min{0.0f}, max{0.0f};
        bool Contains(const glm::vec3& p) const {
            return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y && p.z >= min.z && p.z <= max.z;
        }
    };

    /// @brief One stage of the course (world metres). Its goal is the next stage's zone (the top's for the last).
    struct SummitTowerStage {
        TowerMove move = TowerMove::Updraft;
        TowerBox zone;          ///< the feet in it: the stage's hint shows
        glm::vec3 start{0.0f};  ///< the feet where the guide's cast starts
        glm::vec3 aim{0.0f};    ///< the point to cast at: the pad, along the dash, the wall, the landing, the bridge's far end
        glm::vec3 from{0.0f};   ///< SpireBridge: the stroke's start S on the near deck's edge (else the same as `aim`)
        glm::vec3 exit{0.0f};   ///< where to walk once the move is done: on the goal's floor
        /// PermafrostClimb: the climb is two walls of 2 m (a tap's ledges stand 1.5 m over each other on one side; a
        /// wall of 2 m has 2 ledges and no third over the head): the feet on the shelf between them, and the second
        /// wall's aim. Else both equal `exit`.
        glm::vec3 shelf{0.0f};
        glm::vec3 aim2{0.0f};
        float floor = 0.0f;     ///< the floor the stage starts on
        float goalFloor = 0.0f; ///< the floor of its goal
    };

    /// @brief One cast of a trial line and where the feet go after it (world metres).
    struct TowerStep {
        TowerMove move = TowerMove::Updraft;
        glm::vec3 from{0.0f};   ///< the feet where the cast starts (a pad, an edge, the floor in front of a wall)
        glm::vec3 aim{0.0f};    ///< the point to cast at
        glm::vec3 onto{0.0f};   ///< where the feet stand once the move is done; its height is that floor's
    };
    inline constexpr size_t kTowerStepsMax = 4;

    /// @brief A trial line of the Ascent (puzzles.md "The Ascent", summit-tower.md "Trial lines"): the hard path beside
    /// one floor's learn line, its steps one spell's casts at the edge of its reach. No hints beyond the floor's name.
    struct SummitTowerTrial {
        int floor = 0;          ///< the Ascent's floor: 1 Updraft, 2 Dash, 3 Permafrost Climb, 5 Meteor Leap
        TowerMove move = TowerMove::Updraft;
        TowerBox zone;          ///< the feet in it: the trial's name shows
        std::vector<TowerStep> steps;   ///< at most kTowerStepsMax, in order; the first starts at `steps[0].from`
        TowerBox goal;          ///< the feet on its floor in it: the trial is passed (the floor seal's place, [ascent-1])
        float gap = 0.0f;       ///< the widest gap (Dash, Meteor Leap) or face (Permafrost Climb) one step crosses, metres
    };

    /// @brief The course of a summit tower site (SummitTowerCourseOf).
    struct SummitTowerCourse {
        bool placed = false;
        std::vector<SummitTowerStage> stages;
        std::vector<SummitTowerTrial> trials;   ///< floors 1, 2, 3 and 5 (floor 4's needs a moving platform, [ascent-3])
        /// @brief The trial whose zone holds `feet`, -1 outside every one.
        int TrialAt(const glm::vec3& feet) const;
        TowerBox top;               ///< the air over the top platform, inside the parapet
        float topFloor = 0.0f;
        glm::vec3 door{0.0f};       ///< outside the door, on the step
        glm::vec3 centre{0.0f};     ///< the tower's middle on its ground floor
        /// @brief The stage whose zone holds `feet` (the later stage where two meet), kTop on the top, -1 outside.
        int StageAt(const glm::vec3& feet) const;
        static constexpr int kTop = 1000;
    };

    /// @brief The course of `site` (a SummitTower; not placed for any other kind), from its place, turn and floor.
    SummitTowerCourse SummitTowerCourseOf(const LandStructureSite& site);

    /// @brief The summit tower on any ground: `floor` is its ground floor's level and `footing` the bottom of its
    /// foundation (metres). PlanLandStructures takes both from the map's ground; tests build one on flat ground.
    LandStructureSite PlanSummitTower(const WorldMaterials& materials, float voxelSize, glm::vec2 at, int turn, float floor, float footing);
}
