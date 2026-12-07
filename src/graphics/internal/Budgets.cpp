module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

module vortex.graphics;

import vortex.math;

namespace vortex::graphics {

    namespace {
        /// Half the box's diagonal and the distance from `camera` to its centre (metres).
        void RadiusAndDistance(const math::AABB& box, const glm::vec3& camera, float& radius, float& distance) {
            radius = 0.5f * glm::length(box.max - box.min);
            distance = glm::length(box.Center() - camera);
        }
    }

    bool CastsShadow(const math::AABB& box, const glm::vec3& camera, float pixelAngle) {
        float radius = 0.0f, distance = 0.0f;
        RadiusAndDistance(box, camera, radius, distance);
        // Not finite: keep it (the BVH and the trace treat it as they always did).
        if (!std::isfinite(radius) || !std::isfinite(distance)) return true;
        if (distance <= kCasterNearDistance) return true;
        return radius >= kCasterPixels * pixelAngle * distance;
    }

    bool IsSubPixel(const math::AABB& box, const glm::vec3& camera, float pixelAngle) {
        float radius = 0.0f, distance = 0.0f;
        RadiusAndDistance(box, camera, radius, distance);
        if (!std::isfinite(radius) || !std::isfinite(distance)) return false;
        return radius < kSubPixelPixels * pixelAngle * distance;
    }

    uint32_t OrderShadowCastersFirst(std::span<const math::AABB> bounds, const glm::vec3& camera, float pixelAngle, bool budget,
                                     std::vector<uint32_t>& order) {
        order.clear();
        const uint32_t count = static_cast<uint32_t>(bounds.size());
        if (!budget || !(pixelAngle > 0.0f)) {
            for (uint32_t i = 0; i < count; ++i) order.push_back(i);
            return count;
        }
        // One pass: casters from the front, the others from the back (reversed afterwards to keep their input order).
        order.resize(count);
        uint32_t front = 0, back = count;
        for (uint32_t i = 0; i < count; ++i) {
            if (CastsShadow(bounds[i], camera, pixelAngle)) order[front++] = i;
            else order[--back] = i;
        }
        std::reverse(order.begin() + front, order.end());
        return front;
    }

}
