module;

#include <bit>
#include <cstdint>
#include <cstring>

module vortex.voxel;

namespace vortex::voxel {

    namespace {
        /// One bit per voxel of a block: its id is `liquid`.
        uint64_t VoxelsOf(const uint8_t* ids, uint8_t liquid) {
            constexpr uint64_t kLow = 0x7F7F7F7F7F7F7F7Full;
            uint64_t out = 0;
            for (int row = 0; row < 8; ++row) {
                uint64_t eight = 0;
                std::memcpy(&eight, ids + row * 8, sizeof(eight));
                eight ^= 0x0101010101010101ull * liquid;
                const uint64_t same = ~(((eight & kLow) + kLow) | eight | kLow) >> 7;   // 1 in each byte that matched
                out |= ((same * 0x0102040810204080ull) >> 56) << (row * 8);
            }
            return out;
        }
    }

    LiquidMasks BuildLiquidMasks(const Chunk& chunk, uint8_t liquid) {
        LiquidMasks masks;
        masks.otherCells = chunk.occ.cellMask;
        std::memcpy(masks.otherBlocks, chunk.occ.blockMask, sizeof(masks.otherBlocks));
        if (liquid == 0 || std::memchr(chunk.ids, liquid, sizeof(chunk.ids)) == nullptr) return masks;

        masks.otherCells = 0;
        uint8_t fullBlocksOfCell[64] = {};
        for (uint32_t block = 0; block < static_cast<uint32_t>(kBlocksPerChunk); ++block) {
            const uint64_t solid = chunk.occ.voxelMask[block];
            if (solid == 0) continue;
            const uint64_t wet = VoxelsOf(chunk.ids + static_cast<size_t>(block) * 64u, liquid);
            const uint32_t cell = ((block & 7u) >> 1) + (((block >> 3) & 7u) >> 1) * 4u + ((block >> 6) >> 1) * 16u;
            const uint64_t bit = 1ull << (block & 63u);
            if ((solid & ~wet) == 0) masks.otherBlocks[block >> 6] &= ~bit;
            else masks.otherCells |= 1ull << cell;
            if (wet == ~0ull) {
                masks.fullBlocks[block >> 6] |= bit;
                if (++fullBlocksOfCell[cell] == 8) masks.fullCells |= 1ull << cell;
            }
        }
        return masks;
    }
}
