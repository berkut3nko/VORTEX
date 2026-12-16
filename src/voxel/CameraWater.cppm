module;

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

export module vortex.voxel:camerawater;

import :material;
import :world;

// What a camera in a liquid needs to know (docs/design/water.md "The view under water"). Presentation only: nothing
// here decides a voxel, a move or a byte on the wire.
export namespace vortex::voxel {

    /// @brief One frame's answer of CameraWaterTracker::Update.
    struct CameraWater {
        uint8_t liquid = 0;        ///< the id of the liquid the camera is in; 0 = not in one
        float depth = 0.0f;        ///< metres from `eye` up to the liquid's level
        float bed = 0.0f;          ///< metres from `eye` down to where the liquid ends (at most kMaxDepthVoxels)
        float skyShare = 0.0f;     ///< 0..1: how much of the sky over the camera the daylight reaches it from (0 in a flooded cave)
        glm::dvec3 eye{0.0};       ///< where to draw from: the given eye, kept clear of a surface so the near plane never cuts it
        bool crossed = false;      ///< this update went into or out of the liquid
    };

    /// @brief The world material is a liquid that does not glow: water, not lava.
    bool IsViewLiquid(const MaterialLibrary& materials, uint8_t id);
    /// @brief The first world material that a camera can be under: a liquid that does not glow. 0: there is none.
    uint8_t FirstViewLiquid(const MaterialLibrary& materials);

    /**
     * @brief Follows one camera through liquids that do not glow (water, not lava).
     * @details The change is per frame and sharp: a whole frame is drawn from one side. Within kHold of an open surface
     * the last side is kept, so an eye that stands at the water line does not flicker. The eye it returns is never
     * nearer than the clearance to an open surface (a step of 2 x the clearance at the change, when everything else on
     * the screen changes too).
     */
    class CameraWaterTracker {
    public:
        static constexpr double kHold = 0.02;         ///< metres
        static constexpr int kSkyRays = 16;
        static constexpr int kSkyRaysPerUpdate = 2;   ///< after the first update in the liquid, which traces all
        static constexpr int kMaxDepthVoxels = 512;

        /// @param clearance metres the near plane's corners reach from the eye
        const CameraWater& Update(const World& world, const MaterialLibrary& materials, const glm::dvec3& eye, float clearance, float dt);
        const CameraWater& State() const { return m_State; }
        void Reset() { *this = CameraWaterTracker{}; }

        /// @brief For each light (world metres) whether the camera sees it through the liquid, 0..1, followed over time
        /// so a lamp that goes behind a wall fades. Only after an Update that found a liquid.
        void LightShares(const World& world, std::span<const glm::dvec3> lights, float dt, std::vector<float>& out);

    private:
        struct SeenLight {
            glm::dvec3 position{0.0};
            float share = 0.0f;
        };
        bool TraceSky(const World& world, int ray) const;

        CameraWater m_State;
        bool m_First = true;
        double m_Level = 0.0;          ///< world y of the liquid's level, kept under a rock ceiling
        uint32_t m_SkySeen = 0;        ///< bit i: ray i reached the sky
        int m_NextRay = 0;
        std::vector<SeenLight> m_Lights, m_LightsBefore;
    };
}
