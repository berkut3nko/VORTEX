module;

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

export module vortex.sim:walkpath;

import vortex.voxel;

// A walk path over the voxels (docs/design/castle-siege.md "Bots"): A* over standing places on a World, for the siege
// simulation's bots. GPU-free; it reads voxels only and decides nothing that replicates.

export namespace vortex::sim {

    /// @brief A box (voxels, [min, max)) the walk treats as solid: a closed gate, a mechanism's body.
    struct WalkBlock {
        glm::ivec3 min{0}, max{0};
    };

    struct WalkPathSettings {
        int cell = 4;               ///< voxels per cell side (0.5 m at 0.125 m)
        int body = 4;               ///< voxels: the side of the square round a cell's middle that must be clear (and hold the floor)
        int headroom = 15;          ///< voxels of free space a standing place needs over its floor (1.875 m)
        int climb = 4;              ///< voxels a step may rise between cells (over `stepClimb` the pilot jumps)
        int stepClimb = 2;          ///< voxels a step rises without a jump (StepPlayer's 0.35 m less a margin)
        int drop = 40;              ///< voxels a step may fall (5 m)
        glm::ivec3 boxMin{0}, boxMax{0};   ///< voxels: the search stays inside (both 0: 160 m round the start and goal)
        uint32_t maxNodes = 60000;  ///< standing places expanded at most
        float reach = 1.0f;         ///< metres: the goal is reached within this on x / z, and within 2.5 m on y
        float greed = 1.0f;         ///< the heuristic's weight: over 1 expands fewer places for a path at most this much longer
    };

    struct WalkPath {
        bool found = false;
        std::vector<glm::vec3> points;      ///< feet (world metres), from the start's cell to the goal's
        std::vector<uint8_t> jumps;         ///< 1 where the step to that point rises more than `stepClimb`
        uint32_t expanded = 0;
        float length = 0.0f;                ///< metres along the points
        glm::vec3 nearest{0.0f};            ///< the feet of the expanded place nearest to the goal (where a failed walk ends)
    };

    /**
     * @brief The shortest walk from `from` to within `reach` of `to` over standing places: a cell (cell x cell voxels)
     * whose footprint holds at least 4 colliders under its floor and none in `headroom` over it (a WalkBlock counts as a
     * collider). Steps go to the 8 neighbours (a diagonal only past 2 standing orthogonals), rise at most `climb` and fall
     * at most `drop` voxels. Deterministic for the voxels.
     */
    WalkPath FindWalkPath(const voxel::World& world, const voxel::MaterialLibrary& materials, const glm::vec3& from, const glm::vec3& to,
                          const WalkPathSettings& settings = {}, std::span<const WalkBlock> blocks = {});

    /// @brief A voxel a player stands on or bumps into: not air and none of voxel::kNonColliderFlags (as TerrainColliders).
    bool WalkSolid(const voxel::MaterialLibrary& materials, uint8_t id);
    /// @brief Feet that chunks made again (`batch`) have buried, lifted to the first free place over them; nullopt: not buried.
    std::optional<glm::vec3> LiftedOut(const voxel::World& world, glm::vec3 feet, std::span<const glm::ivec3> batch);

    /// @brief The floor (voxel y) of the standing place in the cell over (x, z) highest at or under `y` + climb and at
    /// most `drop` under `y` (world metres).
    std::optional<int> StandingFloor(const voxel::World& world, const voxel::MaterialLibrary& materials, const glm::vec3& at,
                                     const WalkPathSettings& settings = {}, std::span<const WalkBlock> blocks = {});
}
