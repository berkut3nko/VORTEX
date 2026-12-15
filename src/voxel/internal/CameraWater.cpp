module;

#include <glm/glm.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

module vortex.voxel;

namespace vortex::voxel {

    namespace {
        constexpr float kSkyReach = 300.0f;        // metres
        constexpr float kSkyFollow = 0.4f;         // s
        constexpr float kLightFollow = 0.15f;      // s
        constexpr double kSameLight = 0.5;         // metres a light may move in a frame and stay the same one
        constexpr float kLampBody = 0.4f;          // metres before a light at which its own lamp may stand

        bool IsViewLiquid(const MaterialLibrary& materials, uint8_t id) {
            if (id == 0) return false;
            const Material& m = materials.Get(kWorldPalette, id);
            return (m.flags & MaterialFlag_Liquid) != 0 && m.emissive <= 0.0f;
        }

        /// The top of the liquid column at or just under a point.
        struct Column {
            uint8_t liquid = 0;
            double top = 0.0;      // world y of the column's top face
            bool open = false;     // air over it (a surface), not rock and not a chunk still to come
        };

        Column FindColumn(const World& world, const MaterialLibrary& materials, const glm::dvec3& eye, int voxelsBelow) {
            Column c;
            glm::ivec3 v = world.WorldToVoxel(eye);
            uint8_t id = world.GetVoxel(v);
            for (int i = 0; i < voxelsBelow && id == 0; ++i) {
                --v.y;
                id = world.GetVoxel(v);
            }
            if (!IsViewLiquid(materials, id)) return c;
            c.liquid = id;
            uint8_t over = id;
            for (int i = 0; i < CameraWaterTracker::kMaxDepthVoxels && over == id; ++i) {
                ++v.y;
                over = world.GetVoxel(v);
            }
            c.top = world.VoxelToWorld(v).y;
            c.open = over == 0 && world.IsChunkLoaded(VoxelToChunk(v));   // a chunk still to come reads as air
            return c;
        }
    }

    uint8_t FirstViewLiquid(const MaterialLibrary& materials) {
        for (int id = 1; id < 256; ++id)
            if (IsViewLiquid(materials, static_cast<uint8_t>(id))) return static_cast<uint8_t>(id);
        return 0;
    }

    bool CameraWaterTracker::TraceSky(const World& world, int ray) const {
        // A spiral over the cap 60 degrees wide about straight up: where daylight comes from under water.
        const float up = 1.0f - 0.5f * (static_cast<float>(ray) + 0.5f) / static_cast<float>(kSkyRays);
        const float around = 2.39996323f * static_cast<float>(ray);
        const float side = std::sqrt(1.0f - up * up);
        TraceScene scene = world.MakeTraceScene();
        scene.skipId = m_State.liquid;
        const RayHit hit = TraceWorld(scene, glm::vec3(m_State.eye - world.WindowOrigin()),
                                      glm::vec3(side * std::cos(around), up, side * std::sin(around)), 0.0f, kSkyReach);
        return !hit.hit;
    }

    const CameraWater& CameraWaterTracker::Update(const World& world, const MaterialLibrary& materials, const glm::dvec3& eye,
                                                  float clearance, float dt) {
        const double clear = std::isfinite(clearance) ? std::clamp(static_cast<double>(clearance), kHold, 1.0) : kHold;
        const int below = static_cast<int>(std::ceil(std::max(clear, kHold) / static_cast<double>(world.VoxelSize()))) + 1;
        const Column column = FindColumn(world, materials, eye, below);
        const bool was = m_State.liquid != 0;
        const bool in = column.liquid != 0 && eye.y < column.top;
        const bool atSurface = column.liquid != 0 && column.open && std::abs(eye.y - column.top) <= kHold;
        const bool wet = !m_First && atSurface ? was : in;

        CameraWater next;
        next.eye = eye;
        next.crossed = !m_First && wet != was;
        m_First = false;

        // Clear of the surface: by the clearance where there is room on that side, else by what there is.
        if (column.liquid != 0 && column.open) {
            const double side = wet ? -1.0 : 1.0;
            if ((eye.y - column.top) * side < clear) {
                for (const double c : {clear, 0.5 * clear, kHold}) {
                    const glm::dvec3 at(eye.x, column.top + side * c, eye.z);
                    const uint8_t id = world.GetVoxel(world.WorldToVoxel(at));
                    if (wet ? id == column.liquid : id == 0) {
                        next.eye = at;
                        break;
                    }
                }
            }
        }
        if (!wet) {
            m_Lights.clear();
            m_State = next;
            return m_State;
        }

        // Under a rock ceiling the level of the open water the camera came from stays: the ceiling is no surface.
        m_Level = column.open || !was ? column.top : std::max(m_Level, column.top);
        next.liquid = column.liquid;
        next.depth = static_cast<float>(m_Level - next.eye.y);
        glm::ivec3 under = world.WorldToVoxel(next.eye);
        for (int i = 0; i < kMaxDepthVoxels && world.GetVoxel(under) == next.liquid; ++i) --under.y;
        next.bed = static_cast<float>(next.eye.y - world.VoxelToWorld(under + glm::ivec3(0, 1, 0)).y);
        next.skyShare = m_State.skyShare;
        m_State = next;

        const int rays = was ? kSkyRaysPerUpdate : kSkyRays;
        for (int i = 0; i < rays; ++i) {
            const uint32_t bit = 1u << m_NextRay;
            m_SkySeen = TraceSky(world, m_NextRay) ? m_SkySeen | bit : m_SkySeen & ~bit;
            m_NextRay = (m_NextRay + 1) % kSkyRays;
        }
        const float seen = static_cast<float>(std::popcount(m_SkySeen)) / static_cast<float>(kSkyRays);
        const float follow = was ? 1.0f - std::exp(-std::max(dt, 0.0f) / kSkyFollow) : 1.0f;
        m_State.skyShare += (seen - m_State.skyShare) * follow;
        return m_State;
    }

    void CameraWaterTracker::LightShares(const World& world, std::span<const glm::dvec3> lights, float dt, std::vector<float>& out) {
        out.clear();
        std::swap(m_Lights, m_LightsBefore);
        m_Lights.clear();
        const float follow = 1.0f - std::exp(-std::max(dt, 0.0f) / kLightFollow);
        TraceScene scene = world.MakeTraceScene();
        scene.skipId = m_State.liquid;
        const glm::vec3 from = glm::vec3(m_State.eye - world.WindowOrigin());
        for (const glm::dvec3& light : lights) {
            const glm::vec3 to = glm::vec3(light - m_State.eye);
            const float distance = glm::length(to);
            const float reach = distance - kLampBody;
            const float seen = reach <= 0.0f || !TraceWorld(scene, from, to / distance, 0.0f, reach).hit ? 1.0f : 0.0f;
            const auto before = std::ranges::find_if(m_LightsBefore, [&](const SeenLight& l) { return glm::distance(l.position, light) <= kSameLight; });
            const float share = before == m_LightsBefore.end() ? seen : before->share + (seen - before->share) * follow;
            m_Lights.push_back(SeenLight{light, share});
            out.push_back(share);
        }
    }
}
