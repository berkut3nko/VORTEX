module;

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

module vortex.graphics;

namespace vortex::graphics {

    MotionSphere MergeSpheres(const MotionSphere& a, const MotionSphere& b) {
        const glm::dvec3 d = b.centre - a.centre;
        const double distance = glm::length(d);
        const double ra = static_cast<double>(a.radius), rb = static_cast<double>(b.radius);
        if (distance + rb <= ra) return a;
        if (distance + ra <= rb) return b;
        const double radius = 0.5 * (distance + ra + rb);
        MotionSphere out;
        out.centre = distance > 1.0e-12 ? a.centre + d * ((radius - ra) / distance) : a.centre;
        out.radius = static_cast<float>(radius);
        return out;
    }

    namespace {
        /// Puts `s` into `list` (at most `cap`): kept whole when a sphere holds it; merged into the sphere it grows
        /// least (the first of equals) when the merge stays within `groupRadius` (the bones of one figure become one
        /// sphere: fewer spheres for the lighting pass to test); else appended while there is room; else merged the same
        /// way if the merge stays within `maxRadius`; else the sphere farthest from `camera` (a kept one, or `s`) is
        /// dropped. Returns whether a sphere was dropped.
        bool Absorb(std::vector<MotionSphere>& list, const MotionSphere& s, uint32_t cap, float groupRadius, float maxRadius,
                    const glm::dvec3& camera) {
            size_t best = 0;
            MotionSphere merged;
            for (size_t i = 0; i < list.size(); ++i) {
                if (glm::length(s.centre - list[i].centre) + static_cast<double>(s.radius) <= static_cast<double>(list[i].radius)) return false;
                const MotionSphere m = MergeSpheres(list[i], s);
                if (i == 0 || m.radius - list[i].radius < merged.radius - list[best].radius) {
                    best = i;
                    merged = m;
                }
            }
            if (!list.empty() && merged.radius <= groupRadius) {
                list[best] = merged;
                return false;
            }
            if (list.size() < cap) {
                list.push_back(s);
                return false;
            }
            if (merged.radius <= maxRadius) {
                list[best] = merged;
                return false;
            }
            size_t farthest = 0;
            for (size_t i = 1; i < list.size(); ++i)
                if (glm::length(list[i].centre - camera) > glm::length(list[farthest].centre - camera)) farthest = i;
            if (glm::length(s.centre - camera) < glm::length(list[farthest].centre - camera)) list[farthest] = s;
            return true;
        }
    }

    void MotionVolumes::BeginFrame(const glm::dvec3& camera) {
        m_Camera = camera;
        m_Head = (m_Head + 1) % kFrames;
        m_Frames[m_Head].clear();
        m_Dirty = true;
    }

    void MotionVolumes::AddMoved(const glm::dvec3& boxMin, const glm::dvec3& boxMax) {
        MotionSphere s;
        s.centre = 0.5 * (boxMin + boxMax);
        s.radius = static_cast<float>(0.5 * glm::length(boxMax - boxMin));
        if (Absorb(m_Frames[m_Head], s, kMaxSpheres, kGroupRadius, kMaxMergedRadius, m_Camera)) ++m_Dropped;
        m_Dirty = true;
    }

    std::span<const MotionSphere> MotionVolumes::Spheres() {
        if (m_Dirty) {
            m_Merged.clear();
            for (uint32_t i = 1; i <= kFrames; ++i)   // oldest first: the head is the newest
                for (const MotionSphere& s : m_Frames[(m_Head + i) % kFrames]) Absorb(m_Merged, s, kMaxSpheres, kGroupRadius, kMaxMergedRadius, m_Camera);
            m_Dirty = false;
        }
        return m_Merged;
    }

    void MotionVolumes::Clear() {
        for (std::vector<MotionSphere>& frame : m_Frames) frame.clear();
        m_Merged.clear();
        m_Dropped = 0;
        m_Dirty = true;
    }

    uint32_t PairMotionWithLights(std::span<const glm::vec4> spheres, std::span<const GpuLight> lights, std::vector<int32_t>& out) {
        out.clear();
        uint32_t met = 0;
        for (size_t s = 0; s < spheres.size() && s < 256; ++s) {
            for (size_t l = 0; l < lights.size() && l < 256; ++l) {
                const glm::vec4& light = lights[l].positionRadius;
                const float reach = light.w + spheres[s].w;
                const glm::vec3 d = glm::vec3(light) - glm::vec3(spheres[s]);
                if (!(light.w > 0.0f) || glm::dot(d, d) >= reach * reach) continue;
                ++met;
                if (out.size() < kMaxMotionPairs) out.push_back(static_cast<int32_t>(l | (s << 8)));
            }
        }
        return met;
    }
}
