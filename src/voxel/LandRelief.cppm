module;

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <vector>

export module vortex.voxel:landrelief;

import :generator;
import :land;
import :landstructures;

// The land's relief (engine/docs/design/land-detail.md "Relief"): gullies, ledges, hummocks, outcrops and dunes that the
// generator adds to the map's ground. Plans (the castle, the structures) read LandHeight, the ground without relief, and
// the relief fades out round everything they plan: so relief never moves a site.
export namespace vortex::voxel {

    /// @brief How much of the relief each map cell takes, 0 (none) to 255 (all).
    struct LandRelief {
        std::vector<uint8_t> share;   ///< one per cell of the map; empty: no relief anywhere
    };

    /// @brief The most the relief and the fine noise together move the ground from LandCoarseHeight, in metres.
    inline constexpr float kMaxLandRelief = 8.5f;

    /// @brief The shares for a map and what is planned on it. Deterministic: the server and every client build it.
    LandRelief PlanLandRelief(const LandMap& map, const LandGeneratorSettings& settings, const FortPlan& fort, const LandStructures& structures);

    /// @brief A generator that stands on `relief`, not on one of its own plan: without the castle and the structures it
    /// still makes the ground that the world has round them (the map's survey).
    std::shared_ptr<IWorldGenerator> CreateLandGenerator(std::shared_ptr<const LandMap> map, const LandGeneratorSettings& settings, LandRelief relief);

    /// @brief The generated ground's height in metres: LandHeight with the relief.
    float LandReliefHeight(const LandMap& map, const LandGeneratorSettings& settings, const LandRelief& relief, float x, float z);
}
