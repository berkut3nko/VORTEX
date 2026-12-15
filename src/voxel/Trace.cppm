module;

#include <glm/glm.hpp>

#include <cstdint>
#include <span>

export module vortex.voxel:trace;

import :chunk;
import :store;
import :instances;

export namespace vortex::voxel {

    /// @brief Result of a CPU ray query.
    struct RayHit {
        bool hit = false;
        float t = 0.0f;                      ///< Distance along the ray (ray space units).
        glm::vec3 position{0.0f};            ///< Hit point in ray space.
        glm::vec3 normal{0.0f, 1.0f, 0.0f};  ///< Face normal in ray space.
        glm::ivec3 voxel{0};                 ///< World voxel (world hit) or chunk-local voxel (instance hit).
        uint32_t slot = ChunkStore::kInvalidSlot;
        uint32_t instance = 0xFFFFFFFFu;     ///< Index into TraceScene::instances, or ~0 for the world.
        uint8_t material = 0;                ///< Voxel id at the hit.
        int steps = 0;                       ///< Traversal iterations spent.

        bool HitWorld() const { return hit && instance == 0xFFFFFFFFu; }
    };

    /**
     * @brief Non-owning view of everything a ray can hit.
     * @details This is the CPU twin of the buffers the shaders bind: the same world grid, the
     * same chunk slots, the same instance and BVH arrays, traversed by the same code
     * (shaders/shared/trace.glsl compiled as C++).
     */
    struct TraceScene {
        const ChunkStore* store = nullptr;

        // World window. `grid` holds gridSize.x * gridSize.y * gridSize.z entries, toroidally addressed.
        const uint32_t* grid = nullptr;
        glm::ivec3 gridSize{0};
        glm::ivec3 gridMinChunk{0};
        glm::vec3 gridOrigin{0.0f};          ///< Ray-space position of the window's minimum corner.
        float voxelSize = 1.0f;              ///< Ray-space edge length of a world voxel.
        /// Optional column-top table (gridSize.x * gridSize.z words, toroidal like the cells):
        /// window rows >= columnTops[i] are air in column i. nullptr = no column skipping.
        const uint32_t* columnTops = nullptr;
        uint32_t contentTop = 0;             ///< Largest column top (with columnTops only).
        /// Optional (with columnTops): per 4 x 4 columns of the window, window-relative
        /// (rx + rz * ceil(gridSize.x / 4)), the largest column top. nullptr = no region skipping.
        const uint32_t* regionTops = nullptr;
        /// World voxels of this id do not stop a ray (the water a camera is in, water.md); 0 = none. Objects never skip.
        uint8_t skipId = 0;
        /// Optional: BuildLiquidMasks of every slot for the liquid that TraceLiquid or skipId names. nullptr: the same hits,
        /// one step per voxel of the liquid.
        const LiquidMasks* liquidMasks = nullptr;

        // Dynamic objects (may be empty).
        std::span<const GpuInstance> instances;
        std::span<const GpuBvhNode> bvh;
    };

    /**
     * @brief Closest hit (or any hit) of a ray against world + instances.
     * @param direction Must be normalized.
     * @param anyHit Stop at the first intersection found (occlusion queries).
     */
    RayHit Trace(const TraceScene& scene, const glm::vec3& origin, const glm::vec3& direction,
                 float tMin, float tMax, bool anyHit = false);

    /// @brief Ray against the world only.
    RayHit TraceWorld(const TraceScene& scene, const glm::vec3& origin, const glm::vec3& direction,
                      float tMin, float tMax);

    /// @brief The primary ray of a camera inside a liquid (water.md): runs through the voxels of id `liquid` from
    /// `origin` (inside one) and ends at the first other voxel. On air the hit is the liquid's surface seen from inside:
    /// material == liquid, voxel the last liquid one. No hit: still in the liquid at tMax (shaders/shared/trace.glsl
    /// VxTraceLiquid compiled as C++).
    RayHit TraceLiquid(const TraceScene& scene, const glm::vec3& origin, const glm::vec3& direction, float tMax, uint8_t liquid);

    /// @brief The primary-ray end of perf.md G1, in voxel units: the ray parameter at which a ray of unit
    /// `direction` reaches the horizontal distance `radiusMetres`; 1.0e9 when radiusMetres <= 0
    /// (shaders/shared/trace.glsl VxEdgeFogTMax compiled as C++).
    float EdgeFogTMax(const glm::vec3& direction, float radiusMetres, float voxelSize);

    /// @brief The water column under a liquid surface (water.md): its length in voxels, the surface voxel included
    /// (1..kWaterMaxDepth), and the id under it (0: air, a chunk not loaded yet, the window's floor or no bed within
    /// kWaterMaxDepth). `surface` is a world voxel of id `liquid`; shaders/shared/trace.glsl VxWaterColumn compiled
    /// as C++, the G-buffer pass's probe.
    struct WaterColumn {
        int depth = 1;
        uint8_t bed = 0;
    };
    inline constexpr int kWaterMaxDepth = 15;
    WaterColumn ProbeWaterColumn(const TraceScene& scene, const glm::ivec3& surface, uint8_t liquid);

    /// @brief Ray against a single chunk, in chunk-local voxel units, restricted to [boundsMin, boundsMax).
    RayHit TraceChunk(const ChunkStore& store, uint32_t slot, const glm::vec3& origin, const glm::vec3& direction,
                      float tMin, float tMax, const glm::ivec3& boundsMin = glm::ivec3(0),
                      const glm::ivec3& boundsMax = glm::ivec3(kChunkSize));
}
