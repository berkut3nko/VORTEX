module;

#include <glm/glm.hpp>

#include <cstdint>

export module vortex.voxel:sculpt;

import :volume;

// Rounded shapes for small voxel models: the parts of a character figure (engine/docs/design/characters.md "Shapes",
// [chr-5]). Every shape tests voxel centres (x + 0.5, ...), is clipped to the volume and writes only `id`; bounds are in
// voxels of the volume and may be fractional. GPU-free, deterministic.

export namespace vortex::voxel {

    /// @brief Fills the superellipsoid inscribed in the box [lo, hi): |u|^n + |v|^n + |w|^n <= 1 with u, v, w from -1 to 1
    /// across the box. n = 2 is an ellipsoid; a larger n gives a box with rounded edges (4: a soft cube). Returns the
    /// voxels written.
    uint32_t FillBlob(VoxelVolume& volume, const glm::vec3& lo, const glm::vec3& hi, float n, uint8_t id);

    /// @brief Fills a prism along y from lo.y to hi.y whose cross-section in x and z is the superellipse (exponent `n`)
    /// inscribed in [lo.x, hi.x) x [lo.z, hi.z), scaled about its centre by `bottom` at lo.y and by `top` at hi.y (linear
    /// between). A torso is wider at the top (bottom < top); a sleeve flares (bottom > top). Returns the voxels written.
    uint32_t FillTaper(VoxelVolume& volume, const glm::vec3& lo, const glm::vec3& hi, float bottom, float top, float n, uint8_t id);

    /// @brief Fills a cone from a circle of `radius` round `base` (its lowest row) up `height` voxels to a point. The
    /// axis bends: at the height fraction t its centre is moved by `bend` * t^2 (a floppy hat's tip). Returns the voxels
    /// written.
    uint32_t FillCone(VoxelVolume& volume, const glm::vec3& base, float radius, float height, const glm::vec3& bend, uint8_t id);

    /// @brief Sets every solid voxel in the box [lo, hi) to `id` (empty voxels stay empty): paint on a shape. With
    /// `only` != 0 only voxels of that id change. Returns the voxels changed.
    uint32_t Paint(VoxelVolume& volume, const glm::ivec3& lo, const glm::ivec3& hi, uint8_t id, uint8_t only = 0);

    /// @brief Paints the solid voxels that have an empty neighbour on the -z side (the front of a figure part) in the box
    /// [lo, hi). Returns the voxels changed.
    uint32_t PaintFront(VoxelVolume& volume, const glm::ivec3& lo, const glm::ivec3& hi, uint8_t id);

    /// @brief The volume mirrored in x (a left part from a right one).
    VoxelVolume MirroredX(const VoxelVolume& volume);

    /// @brief The volume at half the resolution (a far figure's part, [chr-5] "Far figures"): coarse voxel c covers the
    /// fine voxels `first + 2c` to `first + 2c + 1` on each axis (`first` may be negative: outside reads as empty) and is
    /// solid when at least 2 of its 8 are. Its id is the one with the most voxels in the cell for its count in the whole
    /// volume (the first found on a tie): a rare id (an eye, a rune, a trim line) wins its cells, so details stay. `size`
    /// is the coarse size.
    VoxelVolume Halved(const VoxelVolume& volume, const glm::ivec3& first, const glm::ivec3& size);
}
