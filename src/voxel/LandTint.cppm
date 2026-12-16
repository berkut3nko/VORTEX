module;

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

export module vortex.voxel:landtint;

import :material;
import :land;
import :landstructures;
import :landrelief;

// The ground colour map (engine/docs/design/land-detail.md "The ground colour map"): the land's surface colour at a low
// resolution, with gradients over tens of metres, which the composite pass blends into the natural ground's voxels.
// Presentation only: no voxel, collision or wire byte reads it, so libm and floats are free here.
export namespace vortex::voxel {

    /// @brief What the generator shows on top of one column (SampleLandGround).
    struct LandGroundSample {
        float height = 0.0f;        ///< natural ground, metres (LandReliefHeight)
        float slope = 0.0f;         ///< rise over run across the sample spacing
        uint8_t material = 0;       ///< the top voxel's world-palette id before plants and structures
        bool underwater = false;
    };

    /// @brief Samples the natural ground on a grid of `width` x `height` points `spacing` metres apart; the first point is
    /// at `first` (world metres). The cover comes from the generator's own rule with the slope of the grid.
    std::vector<LandGroundSample> SampleLandGround(const LandMap& map, const LandGeneratorSettings& settings, const LandRelief& relief, glm::vec2 first,
                                                   float spacing, int width, int height);

    /// Ground heights at and below this mark a texel under a structure: only soft covers take the tint there.
    inline constexpr float kLandTintBuilt = -1000.0f;
    /// Added to the height of the texels next to a marked one. The map is sampled linearly, so the share of stone and dirt
    /// fades over 1.25 m before it meets the mark, with no line along the texels.
    inline constexpr float kLandTintFade = -4.0f;

    /// @brief RGBA16F texels, row by row (z), one per map cell. rgb: linear colour. a: the natural ground's height in world
    /// metres, kLandTintFade lower beside a structure, or kLandTintBuilt under it.
    struct LandTint {
        int width = 0, height = 0;
        glm::vec2 corner{0.0f};     ///< world metres of texel (0, 0)'s outer corner
        glm::vec2 size{0.0f};       ///< metres
        std::vector<uint64_t> texels;
        double seconds = 0.0;       ///< the bake's time
        bool Empty() const { return texels.empty(); }
    };

    /// @brief The colour and the height of one texel, unpacked.
    glm::vec4 LandTintTexel(const LandTint& tint, int x, int z);

    /// @brief Bakes the map's ground colours from the materials' own. The same inputs give the same texels. `planned` is the
    /// map's PlanLandStructures result when the caller has one (the plan is most of the bake's time); null plans it here.
    LandTint BakeLandTint(const LandMap& map, const LandGeneratorSettings& settings, const MaterialLibrary& materials, const LandStructures* planned = nullptr);
}
