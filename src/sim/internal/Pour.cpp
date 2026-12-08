module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <tuple>
#include <vector>

module vortex.sim;

import vortex.voxel;

// Molten Pour's pour grid (magic.md "Molten Pour's pour (decided 2026-12-08)"): a column model of a viscous,
// cooling metal. Integers only; the columns all send at once, so their order changes nothing.

namespace vortex::sim {

    namespace {
        constexpr uint8_t kUnknown = 0, kGround = 1, kWall = 2;
        constexpr std::array<glm::ivec2, 4> kSides = {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)};

        /// The first metal row of column (x, z) seen from a sender whose first metal row is `from`: the open cell over
        /// the topmost solid voxel, at most `climb` up or `fallMax` down. False: a wall (higher, deeper, or outside).
        bool GroundRow(VoxelCache& cache, int32_t x, int32_t z, int32_t from, int32_t climb, int32_t fallMax, int32_t& row, uint32_t& reads) {
            const uint8_t at = cache.Get({x, from, z});
            ++reads;
            if (at == VoxelCache::kWallId) return false;
            if (IsOpenId(at)) {
                for (int32_t d = 1; d <= fallMax; ++d) {
                    const uint8_t id = cache.Get({x, from - d, z});
                    ++reads;
                    if (id == VoxelCache::kWallId) return false;
                    if (!IsOpenId(id)) {
                        row = from - d + 1;
                        return true;
                    }
                }
                return false;
            }
            for (int32_t u = 1; u <= climb; ++u) {
                const uint8_t id = cache.Get({x, from + u, z});
                ++reads;
                if (id == VoxelCache::kWallId) return false;
                if (IsOpenId(id)) {
                    row = from + u;
                    return true;
                }
            }
            return false;
        }
    }

    PourResult RunPourGrid(VoxelCache& cache, const PourParams& p) {
        PourResult out;
        const int32_t R = std::max<int32_t>(1, p.reach), W = 2 * R + 1;
        const size_t n = static_cast<size_t>(W) * static_cast<size_t>(W);
        std::vector<uint8_t> state(n, kUnknown);
        std::vector<int32_t> ground(n, 0), h(n, 0), heat(n, 0), outQ(n, 0), inQ(n, 0), maxVox(n, 0), frozenSince(n, -1);
        std::vector<int64_t> heatIn(n, 0);
        const auto index = [W](int32_t lx, int32_t lz) { return static_cast<size_t>(lz) * static_cast<size_t>(W) + static_cast<size_t>(lx); };
        const auto border = [W](int32_t lx, int32_t lz) { return lx == 0 || lz == 0 || lx == W - 1 || lz == W - 1; };
        struct Arrival {
            size_t col;
            int32_t row;
            uint32_t step;
        };
        std::vector<Arrival> arrivals;

        // The sources: one per column (the highest landing), inside the border ring, in z then x order.
        std::vector<glm::ivec3> sources = p.sources;
        std::sort(sources.begin(), sources.end(), [](const glm::ivec3& a, const glm::ivec3& b) { return std::tie(a.z, a.x, b.y) < std::tie(b.z, b.x, a.y); });
        std::vector<size_t> src;
        int32_t x0 = W, x1 = -1, z0 = W, z1 = -1;
        for (const glm::ivec3& s : sources) {
            const int32_t lx = s.x - p.centre.x + R, lz = s.z - p.centre.z + R;
            if (lx < 1 || lz < 1 || lx > W - 2 || lz > W - 2) continue;
            const size_t i = index(lx, lz);
            if (state[i] != kUnknown) continue;
            state[i] = kGround;
            ground[i] = s.y;
            src.push_back(i);
            x0 = std::min(x0, lx - 1), x1 = std::max(x1, lx + 1), z0 = std::min(z0, lz - 1), z1 = std::max(z1, lz + 1);
        }
        if (src.empty()) return out;

        const uint32_t emitSteps = std::max<uint32_t>(1, std::min(p.emitSteps, p.steps));
        const uint64_t total = uint64_t{p.volume} * 16u;
        const int32_t span = std::max<int32_t>(1, p.heatPour - p.heatCrust);
        const uint32_t substeps = std::max<uint32_t>(1, p.substeps);
        uint64_t emitted = 0;
        for (uint32_t step = 0; step < p.steps; ++step) {
            // 1. The sources take their share at the pour heat.
            if (step < emitSteps) {
                const uint64_t cum = total * (step + 1u) / emitSteps;
                const uint64_t a = cum - emitted;
                emitted = cum;
                const uint64_t share = a / src.size(), rem = a % src.size();
                for (size_t k = 0; k < src.size(); ++k) {
                    const int32_t q = static_cast<int32_t>(share + (k < rem ? 1u : 0u));
                    if (q == 0) continue;
                    const size_t i = src[k];
                    heat[i] = static_cast<int32_t>((int64_t{heat[i]} * h[i] + int64_t{p.heatPour} * q) / (h[i] + q));
                    h[i] += q;
                }
            }
            for (uint32_t sub = 0; sub < substeps; ++sub) {
                // 2a. The ground rows next to every wet column, before any send: the sends read only known columns, so
                // the order of the columns changes nothing.
                const int32_t rx0 = x0, rx1 = x1, rz0 = z0, rz1 = z1;
                for (int32_t lz = rz0; lz <= rz1; ++lz)
                    for (int32_t lx = rx0; lx <= rx1; ++lx) {
                        const size_t i = index(lx, lz);
                        if (h[i] == 0 || border(lx, lz)) continue;
                        for (const glm::ivec2& d : kSides) {
                            const int32_t nx = lx + d.x, nz = lz + d.y;
                            const size_t j = index(nx, nz);
                            if (state[j] != kUnknown) continue;
                            int32_t row = 0;
                            const bool open = GroundRow(cache, p.centre.x - R + nx, p.centre.z - R + nz, ground[i], p.climb, p.fallMax, row, out.visits);
                            state[j] = open ? kGround : kWall;
                            ground[j] = row;
                            x0 = std::min(x0, nx), x1 = std::max(x1, nx), z0 = std::min(z0, nz), z1 = std::max(z1, nz);
                        }
                    }
                // 2b. Every molten column sends to its lower neighbours, all at once.
                for (int32_t lz = z0; lz <= z1; ++lz)
                    for (int32_t lx = x0; lx <= x1; ++lx) {
                        const size_t i = index(lx, lz);
                        if (h[i] == 0) continue;
                        ++out.visits;
                        if (heat[i] <= p.heatCrust) continue;
                        const int32_t mobile = h[i] - p.film;
                        if (mobile <= 0) continue;
                        const int32_t yield = p.yieldHot + (p.heatPour - std::min(heat[i], p.heatPour)) * p.yieldSpan / span;
                        const int32_t surface = ground[i] * 16 + h[i];
                        std::array<int32_t, 4> want{};
                        std::array<size_t, 4> to{};
                        int64_t sum = 0;
                        for (size_t k = 0; k < kSides.size(); ++k) {
                            const int32_t nx = lx + kSides[k].x, nz = lz + kSides[k].y;
                            const size_t j = index(nx, nz);
                            if (state[j] != kGround) continue;
                            const int32_t drop = surface - (ground[j] * 16 + h[j]);
                            if (drop <= 0) continue;
                            // The spread: half the surface drop over the yield (no overshoot).
                            const int32_t spread = drop > yield ? (drop - yield) / 2 : 0;
                            // The run downhill: a share of the mobile metal by the ground's slope over half the yield (a
                            // sheared film), the slope over three columns where the two behind are ground (voxel ground
                            // is stepped). Which columns are known does not depend on the order (2a).
                            int32_t slope = 16 * (ground[i] - ground[j]);
                            const int32_t bx = lx - kSides[k].x, bz = lz - kSides[k].y, b2x = bx - kSides[k].x, b2z = bz - kSides[k].y;
                            if (state[index(bx, bz)] == kGround) {
                                slope = 8 * (ground[index(bx, bz)] - ground[j]);
                                if (b2x >= 0 && b2z >= 0 && b2x < W && b2z < W && state[index(b2x, b2z)] == kGround)
                                    slope = 16 * (ground[index(b2x, b2z)] - ground[j]) / 3;
                            }
                            const int32_t runYield = yield / 2;
                            const int32_t run = slope > runYield ? static_cast<int32_t>(int64_t{mobile} * (slope - runYield) / (slope - runYield + p.viscosity)) : 0;
                            const int32_t w = std::max(spread, run);
                            if (w <= 0) continue;
                            want[k] = w;
                            to[k] = j;
                            sum += w;
                        }
                        if (sum == 0) continue;
                        for (size_t k = 0; k < kSides.size(); ++k) {
                            if (want[k] == 0) continue;
                            const int32_t w = sum > mobile ? static_cast<int32_t>(int64_t{want[k]} * mobile / sum) : want[k];
                            if (w == 0) continue;
                            outQ[i] += w;
                            inQ[to[k]] += w;
                            heatIn[to[k]] += int64_t{w} * heat[i];
                        }
                    }
                // 2c. Apply and mix heat by volume; the border drains (lost).
                for (int32_t lz = z0; lz <= z1; ++lz)
                    for (int32_t lx = x0; lx <= x1; ++lx) {
                        const size_t i = index(lx, lz);
                        if (outQ[i] != 0 || inQ[i] != 0) {
                            const int32_t stay = h[i] - outQ[i], nh = stay + inQ[i];
                            if (nh > 0 && inQ[i] > 0) heat[i] = static_cast<int32_t>((int64_t{heat[i]} * stay + heatIn[i]) / nh);
                            h[i] = nh;
                            outQ[i] = inQ[i] = 0;
                            heatIn[i] = 0;
                        }
                        if (h[i] != 0 && border(lx, lz)) {
                            out.lostQ += static_cast<uint64_t>(h[i]);
                            h[i] = 0;
                            heat[i] = 0;
                        }
                    }
            }
            // 3. Cool, note arrivals and freezing. The box sweep is work too (CastWork charges it).
            out.visits += static_cast<uint32_t>((x1 - x0 + 1) * (z1 - z0 + 1));
            bool molten = false;
            for (int32_t lz = z0; lz <= z1; ++lz)
                for (int32_t lx = x0; lx <= x1; ++lx) {
                    const size_t i = index(lx, lz);
                    if (h[i] == 0) continue;
                    heat[i] = std::max(0, heat[i] - p.cool * 16 / std::max(h[i], 16));
                    const int32_t vox = (h[i] + 8) / 16;
                    for (int32_t r = maxVox[i]; r < vox; ++r) arrivals.push_back({i, r, step});
                    maxVox[i] = std::max(maxVox[i], vox);
                    if (heat[i] <= p.heatCrust) {
                        if (frozenSince[i] < 0) frozenSince[i] = static_cast<int32_t>(step);
                    } else {
                        frozenSince[i] = -1;
                        molten = true;
                    }
                }
            // Once the sources are dry and every wet column has crusted, nothing moves, rises or melts again: the rest of the
            // steps would change no state (the cells and their steps are the same).
            if (!molten && step + 1 >= emitSteps) break;
        }
        out.pouredQ = emitted;

        // The cells: each column's voxels from its ground row up, open cells only, with their arrival.
        std::sort(arrivals.begin(), arrivals.end(), [](const Arrival& a, const Arrival& b) { return std::tie(a.col, a.row) < std::tie(b.col, b.row); });
        size_t blocked = n;
        for (const Arrival& a : arrivals) {
            if (a.col == blocked) continue;
            const int32_t vox = (h[a.col] + 8) / 16;
            if (a.row >= vox) continue;
            const int32_t lx = static_cast<int32_t>(a.col % static_cast<size_t>(W)), lz = static_cast<int32_t>(a.col / static_cast<size_t>(W));
            const glm::ivec3 cell(p.centre.x - R + lx, ground[a.col] + a.row, p.centre.z - R + lz);
            ++out.visits;
            if (!IsOpenId(cache.Get(cell))) {
                blocked = a.col;
                continue;
            }
            PourCell c;
            c.cell = cell;
            c.arriveStep = a.step;
            c.core = frozenSince[a.col] < 0;
            c.frozenStep = c.core ? p.steps : static_cast<uint32_t>(frozenSince[a.col]);
            out.cells.push_back(c);
        }
        for (size_t i = 0; i < n; ++i) {
            out.keptQ += static_cast<uint64_t>(h[i]);
            out.wetColumns += h[i] > 0 ? 1u : 0u;
        }
        std::sort(out.cells.begin(), out.cells.end(),
                  [](const PourCell& a, const PourCell& b) { return std::tie(a.cell.z, a.cell.y, a.cell.x) < std::tie(b.cell.z, b.cell.y, b.cell.x); });
        return out;
    }
}
