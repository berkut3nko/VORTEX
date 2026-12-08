module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

module vortex.voxel;

namespace vortex::voxel {

    namespace {
        /// The voxel rows [first, last) whose centres lie in [lo, hi), clipped to [0, size).
        void Rows(float lo, float hi, int size, int& first, int& last) {
            first = std::max(0, static_cast<int>(std::ceil(lo - 0.5f)));
            last = std::min(size, static_cast<int>(std::ceil(hi - 0.5f)));
        }

        float Pow(float x, float n) { return std::pow(std::abs(x), n); }
    }

    uint32_t FillBlob(VoxelVolume& volume, const glm::vec3& lo, const glm::vec3& hi, float n, uint8_t id) {
        const glm::vec3 c = (lo + hi) * 0.5f, r = (hi - lo) * 0.5f;
        if (r.x <= 0.0f || r.y <= 0.0f || r.z <= 0.0f) return 0;
        const glm::ivec3 s = volume.Size();
        int x0, x1, y0, y1, z0, z1;
        Rows(lo.x, hi.x, s.x, x0, x1);
        Rows(lo.y, hi.y, s.y, y0, y1);
        Rows(lo.z, hi.z, s.z, z0, z1);
        uint32_t written = 0;
        for (int z = z0; z < z1; ++z)
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) {
                    const glm::vec3 u = (glm::vec3(x, y, z) + 0.5f - c) / r;
                    if (Pow(u.x, n) + Pow(u.y, n) + Pow(u.z, n) > 1.0f) continue;
                    volume.Set(x, y, z, id);
                    ++written;
                }
        return written;
    }

    uint32_t FillTaper(VoxelVolume& volume, const glm::vec3& lo, const glm::vec3& hi, float bottom, float top, float n, uint8_t id) {
        const glm::vec3 c = (lo + hi) * 0.5f, r = (hi - lo) * 0.5f;
        if (r.x <= 0.0f || r.y <= 0.0f || r.z <= 0.0f) return 0;
        const glm::ivec3 s = volume.Size();
        int y0, y1;
        Rows(lo.y, hi.y, s.y, y0, y1);
        uint32_t written = 0;
        for (int y = y0; y < y1; ++y) {
            const float t = std::clamp((static_cast<float>(y) + 0.5f - lo.y) / (hi.y - lo.y), 0.0f, 1.0f);
            const float k = std::max(0.0f, bottom + (top - bottom) * t);
            if (k <= 0.0f) continue;
            const float rx = r.x * k, rz = r.z * k;
            int x0, x1, z0, z1;
            Rows(c.x - rx, c.x + rx, s.x, x0, x1);
            Rows(c.z - rz, c.z + rz, s.z, z0, z1);
            for (int z = z0; z < z1; ++z)
                for (int x = x0; x < x1; ++x) {
                    const float u = (static_cast<float>(x) + 0.5f - c.x) / rx, w = (static_cast<float>(z) + 0.5f - c.z) / rz;
                    if (Pow(u, n) + Pow(w, n) > 1.0f) continue;
                    volume.Set(x, y, z, id);
                    ++written;
                }
        }
        return written;
    }

    uint32_t FillCone(VoxelVolume& volume, const glm::vec3& base, float radius, float height, const glm::vec3& bend, uint8_t id) {
        if (radius <= 0.0f || height <= 0.0f) return 0;
        const glm::ivec3 s = volume.Size();
        int y0, y1;
        Rows(base.y, base.y + height, s.y, y0, y1);
        uint32_t written = 0;
        for (int y = y0; y < y1; ++y) {
            const float t = (static_cast<float>(y) + 0.5f - base.y) / height;
            const float rr = std::max(0.75f, radius * (1.0f - t));   // the tip keeps a voxel or two
            const glm::vec3 c = base + bend * (t * t);
            int x0, x1, z0, z1;
            Rows(c.x - rr, c.x + rr, s.x, x0, x1);
            Rows(c.z - rr, c.z + rr, s.z, z0, z1);
            for (int z = z0; z < z1; ++z)
                for (int x = x0; x < x1; ++x) {
                    const float dx = static_cast<float>(x) + 0.5f - c.x, dz = static_cast<float>(z) + 0.5f - c.z;
                    if (dx * dx + dz * dz > rr * rr) continue;
                    volume.Set(x, y, z, id);
                    ++written;
                }
        }
        return written;
    }

    uint32_t Paint(VoxelVolume& volume, const glm::ivec3& lo, const glm::ivec3& hi, uint8_t id, uint8_t only) {
        const glm::ivec3 a = glm::max(lo, glm::ivec3(0)), b = glm::min(hi, volume.Size());
        uint32_t changed = 0;
        for (int z = a.z; z < b.z; ++z)
            for (int y = a.y; y < b.y; ++y)
                for (int x = a.x; x < b.x; ++x) {
                    const uint8_t v = volume.Get(x, y, z);
                    if (v == 0 || v == id || (only != 0 && v != only)) continue;
                    volume.Set(x, y, z, id);
                    ++changed;
                }
        return changed;
    }

    uint32_t PaintFront(VoxelVolume& volume, const glm::ivec3& lo, const glm::ivec3& hi, uint8_t id) {
        const glm::ivec3 a = glm::max(lo, glm::ivec3(0)), b = glm::min(hi, volume.Size());
        uint32_t changed = 0;
        for (int y = a.y; y < b.y; ++y)
            for (int x = a.x; x < b.x; ++x)
                for (int z = a.z; z < b.z; ++z) {   // front to back: the first solid voxel of the column
                    const uint8_t v = volume.Get(x, y, z);
                    if (v == 0) continue;
                    if (volume.Get(x, y, z - 1) == 0 && v != id) {
                        volume.Set(x, y, z, id);
                        ++changed;
                    }
                    break;
                }
        return changed;
    }

    VoxelVolume MirroredX(const VoxelVolume& volume) {
        const glm::ivec3 s = volume.Size();
        VoxelVolume out(s);
        for (int z = 0; z < s.z; ++z)
            for (int y = 0; y < s.y; ++y)
                for (int x = 0; x < s.x; ++x) out.Set(s.x - 1 - x, y, z, volume.Get(x, y, z));
        return out;
    }

    VoxelVolume Halved(const VoxelVolume& volume, const glm::ivec3& first, const glm::ivec3& size) {
        VoxelVolume out(size);
        std::array<uint64_t, 256> total{};   // how common each id is in the whole part: a rare one is a detail
        for (const uint8_t id : volume.Data()) ++total[id];
        for (int z = 0; z < size.z; ++z)
            for (int y = 0; y < size.y; ++y)
                for (int x = 0; x < size.x; ++x) {
                    std::array<uint8_t, 8> ids{};
                    std::array<int, 8> counts{};
                    int kinds = 0, solid = 0;
                    for (int i = 0; i < 8; ++i) {
                        const glm::ivec3 at = first + 2 * glm::ivec3(x, y, z) + glm::ivec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
                        const uint8_t id = volume.Get(at);
                        if (id == 0) continue;
                        ++solid;
                        int k = 0;
                        while (k < kinds && ids[k] != id) ++k;
                        if (k == kinds) ids[kinds++] = id;
                        ++counts[k];
                    }
                    if (solid < 2) continue;
                    int best = 0;
                    for (int k = 1; k < kinds; ++k)   // counts[k] / total[id k] beats the best one's
                        if (static_cast<uint64_t>(counts[k]) * total[ids[best]] > static_cast<uint64_t>(counts[best]) * total[ids[k]]) best = k;
                    out.Set(x, y, z, ids[best]);
                }
        return out;
    }
}
