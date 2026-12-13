module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

export module vortex.voxel:structurebench;

import :chunk;
import :material;
import :generator;
import :land;
import :fort;
import :landstructures;

// The structure bench (engine/docs/design/land.md "Structure bench"): one structure (Hollowkeep, one of its parts, or one
// wayside type) on one terrain (a synthetic preset or a place of the baked world map). It generates only the chunks
// around the structure, stamps the plan's records through StampFort one by one (so each voxel knows the record that
// wrote it last) and runs automatic checks for the faults a stamped plan can have: floating parts, seams, buried
// openings, unsupported ends, steps a player cannot climb and features one voxel out of line.

export namespace vortex::voxel {

    /// @brief The terrain kinds of the bench.
    enum class BenchGround : uint8_t {
        Flat = 0,     ///< level ground
        Slope = 1,    ///< a plane rising `degrees` towards `facing`
        Ridge = 2,    ///< a 6 m ridge along x through the middle, sides of 30 degrees
        Valley = 3,   ///< a 6 m valley along x through the middle, sides of 30 degrees
        Step = 4,     ///< a 2 m step up towards `facing` through the middle
        Mound = 5,    ///< a round mound 6 m high, 14 m in radius
        Site = 6,     ///< Hollowkeep's own site on the baked world map (the fort only)
        World = 7,    ///< the baked world map at `at` (world metres)
    };

    /// @brief A terrain of the bench. Directions: 0 north (-z), 1 east (+x), 2 south (+z), 3 west (-x).
    struct BenchTerrain {
        BenchGround ground = BenchGround::Flat;
        int degrees = 0;
        int facing = 0;
        glm::vec2 at{0.0f};
    };

    /// @brief Reads "flat", "slope:D:north|east|south|west", "ridge", "valley", "step[:dir]", "mound", "site", "world:x,z".
    bool ParseBenchTerrain(std::string_view text, BenchTerrain& out, std::string& error);

    /// @brief The terrain's name as ParseBenchTerrain reads it ("slope:20:north").
    std::string BenchTerrainName(const BenchTerrain& terrain);

    /// @brief The synthetic presets of `--bench all`: flat, slopes of 10, 20, 30 and 40 degrees towards each direction,
    /// the ridge, the valley, the step and the mound.
    std::vector<BenchTerrain> BenchPresetTerrains();

    /// @brief What the bench builds: Hollowkeep (whole, or the records of one part), one wayside structure, or a site of
    /// the baked map's structure plan as it stands there.
    struct BenchStructure {
        bool fort = false;
        FortPart part = FortPart::None;    ///< fort: None is the whole castle
        int site = -1;                     ///< >= 0: site N of PlanLandStructures on the baked map, its own plan, on its place
        /// Village: every site of that group the baked map plans, as one plan on their places, without the walk targets
        /// (each building's own walk is checked on its `site:N`). Wayside: none.
        LandStructureGroup group = LandStructureGroup::Wayside;
        LandStructureKind kind = LandStructureKind::Farmstead;
        uint32_t seed = 1;                 ///< wayside: the hash its choices are taken from
        int turn = 0;                      ///< wayside: quarter turns of its front (0: +x)
        /// Tests: stamp this plan instead (its records in world metres around kBenchMiddle on a preset; its openings checked).
        std::shared_ptr<const FortPlan> custom;
    };

    /// @brief The middle of a preset terrain (world metres, x and z) and its ground there (flat: the ground everywhere).
    inline constexpr float kBenchMiddle = 192.0f;
    inline constexpr float kBenchGround = 32.0f;

    /// @brief Reads "fort", "fort:<part>" (FortPartName), a structure type (BenchKindName: "farmstead", "burned-row",
    /// "ruined-chapel", ...) or "site:N".
    bool ParseBenchStructure(std::string_view text, BenchStructure& out, std::string& error);

    /// @brief The terrain a structure is benched on when none is named: "site" for the fort and a planned site, else "flat".
    const char* BenchDefaultTerrain(const BenchStructure& structure);

    /// @brief "farmstead seed 3 rot 1", "fort", "fort:curtain".
    std::string BenchStructureName(const BenchStructure& structure);

    /// @brief The command-line name of a wayside type ("burned-row").
    std::string BenchKindName(LandStructureKind kind);

    /// @brief The automatic checks, in report order.
    enum class BenchCheck : uint8_t {
        Floating = 0, Seam = 1, Buried = 2, Unsupported = 3, Step = 4, Misaligned = 5, Reach = 6,
        Sealed = 7,     ///< a plan's ward reached from its camp with every gate and door shut (castle-siege.md "Static checks first (the structure bench)")
        Route = 8,      ///< an attacker route of the plan that does not open
        Interior = 9,   ///< a defence point out of its time's reach from walkFrom
        Footing = 10,   ///< a building's floor over air, or dug into the ground deeper than the foundation rule allows (land.md "Foundations")
        Sight = 11,     ///< a glyph hidden from the door by more than kFortSightSolid of solid (puzzles.md "Readability" 5)
        Core = 12,      ///< a voxel in a plan's core box that is not bedrock (structures.md "The tally shrine")
    };
    inline constexpr int kBenchChecks = 13;

    /// @brief The check's name in the report line ("floating", "seams", "buried", "unsupported", "steps", "misaligned",
    /// "unreachable").
    const char* BenchCheckName(BenchCheck check);

    /// @brief One defect: what, where (world metres), how much.
    struct BenchDefect {
        BenchCheck check = BenchCheck::Floating;
        std::string what;          ///< the rule that fired: "gap", "overlap", "blocked", "sill", ...
        glm::vec3 at{0.0f};        ///< world metres
        uint32_t voxels = 0;       ///< voxels (or columns) involved
        float size = 0.0f;         ///< metres: the gap, the rise, the offset (0 when it does not apply)
        int record = -1;           ///< the plan's record, or -1
        int other = -1;            ///< the record it should meet, or -1
        FortPart part = FortPart::None;
    };

    /// @brief The bench's settings.
    struct BenchOptions {
        float voxelSize = kDefaultVoxelSize;
        float stepHeight = 0.35f;            ///< the character's step (sim::PlayerTuning::stepHeight)
        float walkStep = 0.5f;               ///< the reach check: the most a walk climbs or drops between neighbouring columns
        /// the sealed check: the most a walk climbs between neighbouring columns (a player's jump, StepPlayer's 4.6 m/s:
        /// about 1.08 m, less a margin)
        float jumpStep = 1.0f;
        float walkHead = 1.875f;             ///< the reach check: the clear height a walk needs over its floor (a 1.8 m player)
        float margin = 4.0f;                 ///< metres of terrain generated around the records' bounds
        /// The baked world map: needed for Site and World terrains; the fort on a preset takes its site's radii from it.
        std::shared_ptr<const LandMap> world;
        bool checks = true;                  ///< false: build the field only
        int threads = 0;                     ///< generation workers (0: the hardware's)
    };

    /// @brief The generated voxels around the structure, chunk by chunk, with the record that last wrote each voxel.
    struct BenchField {
        glm::ivec3 chunkMin{0}, chunkMax{0};   ///< [min, max) in chunks
        uint8_t below = 0;                     ///< the id under the field (dark stone)
        std::vector<uint8_t> uniform;          ///< per chunk: its id when `dense` is null
        std::vector<std::unique_ptr<Chunk>> dense;
        /// Per chunk (null: no record wrote there): record index + 1 per voxel (Chunk::VoxelIndex), 0 for terrain.
        std::vector<std::unique_ptr<uint16_t[]>> owner;
        glm::ivec2 columnMin{0}, columnSize{0};   ///< voxel columns of `ground`
        std::vector<float> ground;                 ///< per voxel column: the generator's ground in voxels

        int ChunkIndex(const glm::ivec3& chunk) const;
        uint8_t Get(const glm::ivec3& voxel) const;
        uint16_t Owner(const glm::ivec3& voxel) const;
        float Ground(int x, int z) const;
    };

    /// @brief What the footing check measured on one of the plan's footings (FortPlan::footings), metres.
    struct BenchFooting {
        glm::vec2 min{0.0f}, max{0.0f};   ///< the building's outer faces (world metres, x and z)
        float floor = 0.0f;
        float relief = 0.0f;   ///< the ground's highest point under the footprint less its lowest (the generator's ground)
        float raised = 0.0f;   ///< the floor over the ground's lowest point under the footprint
        float dugIn = 0.0f;    ///< the ground's highest point under the footprint over the floor (0 when none is over it)
        float gap = 0.0f;      ///< the most air in one column between the floor and the ground, within 0.75 m inside the faces (the walls and the floor's edge; a well's shaft lies farther in)
        uint32_t gapColumns = 0;   ///< the columns with air there
    };

    /// @brief The deepest a floor may sit under the ground of its footprint (land.md "Foundations": the cut is at most
    /// 0.75 m, and the floor lies on a voxel plane).
    inline constexpr float kBenchFootingCut = 0.875f;

    /// @brief One bench run.
    struct BenchResult {
        std::string error;              ///< empty when it ran
        std::string name;               ///< "farmstead seed 3 rot 1 on slope:20:north"
        BenchStructure structure;
        BenchTerrain terrain;
        FortPlan plan;                  ///< the stamped records (one part only, when asked) and the openings checked
        std::shared_ptr<const LandMap> map;
        LandGeneratorSettings land;
        std::shared_ptr<BenchField> field;
        glm::vec3 boundsMin{0.0f}, boundsMax{0.0f};   ///< world metres of the records' voxels
        glm::vec2 middle{0.0f};         ///< world metres of the structure's middle
        float groundAtMiddle = 0.0f;
        std::vector<BenchDefect> defects;
        std::vector<BenchFooting> footings;   ///< one per FortPlan::footings entry, in its order
        std::vector<std::pair<std::string, float>> walks;   ///< the walk in metres to each defence and along each route that arrives
        std::array<uint32_t, kBenchChecks> counts{};
        uint64_t chunks = 0, denseChunks = 0;
        double seconds = 0.0, generateSeconds = 0.0, checkSeconds = 0.0;
    };

    /// @brief Builds the field and runs the checks (BenchOptions::checks).
    BenchResult RunStructureBench(const BenchStructure& structure, const BenchTerrain& terrain, const BenchOptions& options);

    /// @brief "Bench: <name>: 0 floating, 2 seams, 0 buried, 1 unsupported, 0 steps, 3 misaligned (0.18 s)".
    std::string BenchSummary(const BenchResult& result);

    /// @brief "  seams gap at (x, y, z) m: 3 voxels, 0.25 m; record 12 (curtain) and 14 (towers)".
    std::string BenchDefectLine(const BenchResult& result, const BenchDefect& defect);

    /// @brief A generator that serves the field's chunks (empty outside it, dark stone under it): the game's visual bench.
    std::shared_ptr<IWorldGenerator> CreateBenchGenerator(std::shared_ptr<const BenchResult> result);
}
