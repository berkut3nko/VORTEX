module;

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <set>
#include <tuple>
#include <vector>

module vortex.sim:cellset;

// A set of voxel cells for the operators' and the planners' dedupe (cleanup.md P2): one bit per cell of a box
// given up front, and an ordered set for any cell outside it, so a box that is too small costs speed, never a
// wrong answer. It only answers "seen before?": it is never iterated, so it decides no order. An internal
// partition: nothing outside vortex.sim sees it.

namespace vortex::sim {

    class CellSet {
    public:
        /// @brief The bit box [min, max) (voxels); an empty or inverted box keeps every cell in the ordered set.
        CellSet(const glm::ivec3& min, const glm::ivec3& max) : m_Min(min) {
            // A box too large for a bit array (a bad bound) falls back to the ordered set; the sides in 64 bits, each
            // checked before the product.
            constexpr int64_t kMaxCells = int64_t{1} << 26;
            const glm::i64vec3 size = glm::max(glm::i64vec3(max) - glm::i64vec3(min), glm::i64vec3(0));
            if (size.x == 0 || size.y == 0 || size.z == 0 || size.x > kMaxCells || size.y > kMaxCells || size.z > kMaxCells) return;
            if (size.x * size.y * size.z > kMaxCells) return;
            m_Size = glm::ivec3(size);
            m_Bits.assign(static_cast<size_t>((size.x * size.y * size.z + 63) / 64), 0u);
        }

        /// @brief Adds `c`; true when it was not in the set.
        bool Insert(const glm::ivec3& c) {
            const int64_t i = Index(c);
            if (i < 0) {
                if (!m_Outside.emplace(c.x, c.y, c.z).second) return false;
                ++m_Count;
                return true;
            }
            uint64_t& word = m_Bits[static_cast<size_t>(i >> 6)];
            const uint64_t bit = uint64_t{1} << (i & 63);
            if ((word & bit) != 0) return false;
            word |= bit;
            ++m_Count;
            return true;
        }

        bool Contains(const glm::ivec3& c) const {
            const int64_t i = Index(c);
            if (i < 0) return !m_Outside.empty() && m_Outside.contains({c.x, c.y, c.z});
            return ((m_Bits[static_cast<size_t>(i >> 6)] >> (i & 63)) & 1u) != 0;
        }

        /// @brief Distinct cells inserted.
        size_t Size() const { return m_Count; }

    private:
        int64_t Index(const glm::ivec3& c) const {
            const glm::i64vec3 l = glm::i64vec3(c) - glm::i64vec3(m_Min);
            if (l.x < 0 || l.y < 0 || l.z < 0 || l.x >= m_Size.x || l.y >= m_Size.y || l.z >= m_Size.z) return -1;
            return (l.z * m_Size.y + l.y) * m_Size.x + l.x;
        }

        glm::ivec3 m_Min{0}, m_Size{0};
        std::vector<uint64_t> m_Bits;
        std::set<std::tuple<int32_t, int32_t, int32_t>> m_Outside;
        size_t m_Count = 0;
    };
}
