module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

module vortex.graphics;

import vortex.math;

namespace vortex::graphics {

    void SelectShadowedLights(std::span<const PointLight> lights, const glm::dvec3& origin, const glm::dvec3& camera,
                              const math::Frustum& frustum, uint32_t maxLights, std::vector<uint32_t>& out,
                              std::vector<float>& scratch) {
        out.clear();
        scratch.resize(lights.size());
        for (size_t i = 0; i < lights.size(); ++i) {
            const PointLight& light = lights[i];
            if (light.effect || !(light.radius > 0.0f)) continue;
            const double distance = glm::length(light.position - camera);
            if (light.reach > 0.0f && distance >= static_cast<double>(light.reach)) continue;
            const glm::vec3 centre(light.position - origin);
            const float reach = light.radius + 0.5f + 0.01f * static_cast<float>(distance);
            bool visible = true;
            for (const math::Plane& plane : frustum.planes) {
                if (plane.SignedDistance(centre) < -reach) {
                    visible = false;
                    break;
                }
            }
            if (!visible) continue;
            scratch[i] = static_cast<float>(std::max(distance - static_cast<double>(light.radius), 0.0));
            out.push_back(static_cast<uint32_t>(i));
        }
        if (out.size() > maxLights) {
            const auto nearer = [&scratch](uint32_t a, uint32_t b) {
                return scratch[a] != scratch[b] ? scratch[a] < scratch[b] : a < b;
            };
            std::nth_element(out.begin(), out.begin() + maxLights, out.end(), nearer);
            out.resize(maxLights);
            std::sort(out.begin(), out.end());
        }
    }

    void SelectWaterGlows(std::span<const PointLight> lights, const glm::dvec3& camera, float reach, std::vector<uint32_t>& out) {
        out.clear();
        const auto gap = [&](uint32_t i) { return glm::length(lights[i].position - camera) - static_cast<double>(lights[i].radius); };
        for (size_t i = 0; i < lights.size(); ++i)
            if (!lights[i].effect && lights[i].radius > 0.0f && gap(static_cast<uint32_t>(i)) <= static_cast<double>(reach))
                out.push_back(static_cast<uint32_t>(i));
        // Nearest by the lamp itself: the cameras inside several spheres see the near lamp's glow first.
        const auto nearer = [&](uint32_t a, uint32_t b) {
            const double da = glm::length(lights[a].position - camera), db = glm::length(lights[b].position - camera);
            return da != db ? da < db : a < b;
        };
        const size_t keep = std::min<size_t>(out.size(), kMaxWaterGlows);
        std::partial_sort(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(keep), out.end(), nearer);
        out.resize(keep);
    }

    float NearPlaneReach(const Camera& camera, float aspect) {
        const float half = std::tan(camera.fovY * 0.5f);
        return camera.nearPlane * std::sqrt(1.0f + half * half * (1.0f + aspect * aspect));
    }
}
