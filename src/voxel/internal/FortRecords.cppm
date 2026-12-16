module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

module vortex.voxel:fortrecords;

import :fort;

// The record builders that Hollowkeep's plan (Fort*.cpp) and the wayside structures (LandStructures*.cpp) share
// (cleanup.md R6). An internal partition: nothing outside vortex.voxel sees it. All lengths are world metres. Each
// builder does the same float operations in the same order as the copies it replaced, so the records keep their bits
// (Fort.GoldenHash and LandStructures.GoldenHash pin them).

namespace vortex::voxel {

    /// The voxel that holds `metres` along one axis (floor).
    inline int FortVoxelOf(float metres, float vs) { return int(std::floor(metres / vs)); }

    /// A box's edge as a voxel plane: the box holds the voxels whose centres lie in it, the rule of every other shape (a
    /// wall, a block, a beam, a roof), so a box and a block whose faces lie in one plane end on one voxel plane.
    inline int FortEdgeOf(float metres, float vs) { return int(std::ceil(metres / vs - 0.5f)); }

    /// Sets the record's voxel bounds: from the voxel that holds (lo, y0) to the one that holds (hi, y1), at least 1 voxel.
    inline void SetFortBounds(FortRecord& r, float vs, glm::vec2 lo, glm::vec2 hi, float y0, float y1) {
        r.min = glm::ivec3(FortVoxelOf(lo.x, vs), FortVoxelOf(y0, vs), FortVoxelOf(lo.y, vs));
        r.max = glm::max(glm::ivec3(FortVoxelOf(hi.x, vs) + 1, FortVoxelOf(y1, vs) + 1, FortVoxelOf(hi.y, vs) + 1), r.min + 1);
    }

    /// A Box of `id` (0: air) over [lo, hi] (x, z) from y0 to y1: the voxels whose centres lie in it, at least 1.
    inline FortRecord FortBoxRecord(glm::vec2 lo, glm::vec2 hi, float y0, float y1, uint8_t id, float vs) {
        FortRecord r;
        r.shape = FortShape::Box;
        r.id = id;
        r.a = lo;
        r.b = hi;
        r.lo = y0;
        r.hi = y1;
        r.min = glm::ivec3(FortEdgeOf(lo.x, vs), FortEdgeOf(y0, vs), FortEdgeOf(lo.y, vs));
        r.max = glm::max(glm::ivec3(FortEdgeOf(hi.x, vs), FortEdgeOf(y1, vs), FortEdgeOf(hi.y, vs)), r.min + 1);
        return r;
    }

    /// A Cavern over [lo, hi] (x, z) from y0 to y1, its walls and roof up to `rough` out, its upper edges cut by `vault`, the
    /// rock round it in bands of `dark` and `pale` (0: as it was).
    inline FortRecord FortCavernRecord(glm::vec2 lo, glm::vec2 hi, float y0, float y1, float rough, float vault, uint8_t dark, uint8_t pale, float vs) {
        FortRecord r = FortBoxRecord(lo, hi, y0, y1, 0, vs);
        r.shape = FortShape::Cavern;
        r.half = rough;
        r.height = vault;
        r.fill = dark;
        r.cover = pale;
        const int step = int(std::lround(rough / vs)) + (dark != 0 ? kCavernSkin : 0);
        r.min -= glm::ivec3(step, 0, step);
        r.max += glm::ivec3(step);
        return r;
    }

    /// A Beam of `id` from a to b, `half` either side, from y0 to y1, rising `rise` from a to b.
    inline FortRecord FortBeamRecord(glm::vec2 a, glm::vec2 b, float half, float y0, float y1, uint8_t id, float rise, float vs) {
        FortRecord r;
        r.shape = FortShape::Beam;
        r.a = a;
        r.b = b;
        r.half = half;
        r.lo = y0;
        r.hi = y1;
        r.id = id;
        r.height = rise;
        SetFortBounds(r, vs, glm::min(a, b) - half - vs, glm::max(a, b) + half + vs, y0 + std::min(0.0f, rise), y1 + std::max(0.0f, rise));
        return r;
    }

    /// A Vein of `id` from a to b, `half` either side, from y0 to y1, rising `rise` from a to b.
    inline FortRecord FortVeinRecord(glm::vec2 a, glm::vec2 b, float half, float y0, float y1, uint8_t id, float rise, float vs) {
        FortRecord r = FortBeamRecord(a, b, half, y0, y1, id, rise, vs);
        r.shape = FortShape::Vein;
        const int lump = std::max(1, int(std::lround(1.0f / vs)) / 4);   // the band wanders by a lump (FortStamper::Vein)
        r.min.y -= lump;
        r.max.y += lump;
        return r;
    }

    /// A Cone roof of `id` over the footprint of `footprint` round c, facing `axis`: its eaves `half` out at `eave`, rising
    /// `pitch` per metre in. `reach` is the bounds' half size round c.
    inline FortRecord FortConeRecord(glm::vec2 c, glm::vec2 axis, FortBlock footprint, float half, float eave, float pitch, uint8_t id, float reach,
                                     float vs) {
        FortRecord r;
        r.shape = FortShape::Roof;
        r.roof = FortRoof::Cone;
        r.block = footprint;
        r.a = c;
        r.b = axis;
        r.half = half;
        r.lo = eave;
        r.height = pitch;
        r.id = id;
        SetFortBounds(r, vs, c - reach, c + reach, eave - 0.5f, eave + pitch * half + vs);
        return r;
    }

    /// A Gable roof of `id` whose ridge runs through c along `ridge`, `length` either side; the slopes fall `pitch` per
    /// metre to the eaves `half` out at `eave`. `reach` is the bounds' half size round c.
    inline FortRecord FortGableRecord(glm::vec2 c, glm::vec2 ridge, float half, float length, float eave, float pitch, uint8_t id, float reach,
                                      float vs) {
        FortRecord r;
        r.shape = FortShape::Roof;
        r.roof = FortRoof::Gable;
        r.a = c;
        r.b = ridge;
        r.half = half;
        r.length = length;
        r.lo = eave;
        r.height = pitch;
        r.id = id;
        SetFortBounds(r, vs, c - reach, c + reach, eave - 0.5f, eave + pitch * half + vs);
        return r;
    }
}
