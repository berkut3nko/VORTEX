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
    };
    inline constexpr int kLandStructureKinds = 24;

    /// @brief The name of a kind in logs ("farmstead", "burned row", ...).
    const char* LandStructureName(LandStructureKind kind);

    /// @brief What a kind belongs to: the wayside fill of the starter region, the village, or the cave's dungeon.
    enum class LandStructureGroup : uint8_t { Wayside = 0, Village = 1, Dungeon = 2 };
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
    };
    inline constexpr int kLandRoles = 11;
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
}
