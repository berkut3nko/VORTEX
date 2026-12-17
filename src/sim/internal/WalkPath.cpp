module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <queue>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.voxel;
import :walkpath;

namespace vortex::sim {

    namespace {
        /// The voxels a walk reads, with a cache of collider tests and of standing places.
        class WalkField {
        public:
            WalkField(const voxel::World& world, const voxel::MaterialLibrary& materials, const WalkPathSettings& s,
                      std::span<const WalkBlock> blocks)
                : m_World(world), m_Materials(materials), m_S(s), m_Blocks(blocks) {}

            bool Solid(const glm::ivec3& v) {
                for (const WalkBlock& b : m_Blocks)
                    if (v.x >= b.min.x && v.y >= b.min.y && v.z >= b.min.z && v.x < b.max.x && v.y < b.max.y && v.z < b.max.z) return true;
                return WalkSolid(m_Materials, m_World.GetVoxel(v));
            }

            /// A standing place in cell (cx, cz) with its floor at voxel y.
            bool Stands(int cx, int cz, int y) {
                const uint64_t key = Key(cx, cz, y);
                if (const auto it = m_Stands.find(key); it != m_Stands.end()) return it->second;
                const int mid = m_S.cell / 2;
                const int x0 = cx * m_S.cell + mid - m_S.body / 2, z0 = cz * m_S.cell + mid - m_S.body / 2;
                const int cmid = m_S.body / 2;
                bool ok = !Solid({x0 + cmid, y, z0 + cmid}) && !Solid({x0 + cmid, y + 1, z0 + cmid});
                if (ok) {
                    int support = 0;
                    for (int z = 0; z < m_S.body && ok; ++z)
                        for (int x = 0; x < m_S.body && ok; ++x) {
                            support += Solid({x0 + x, y - 1, z0 + z}) ? 1 : 0;
                            // A bump under the step height inside the footprint is stepped over (a terrain step of one voxel
                            // across a cell would else leave it with no standing place at either height).
                            for (int h = m_S.stepClimb; h < m_S.headroom && ok; ++h)
                                if (Solid({x0 + x, y + h, z0 + z})) ok = false;
                        }
                    ok = ok && support >= 4;
                }
                m_Stands.emplace(key, ok);
                return ok;
            }

            /// The highest standing floor in the cell from y + up down to y - down; none under ground that does not stand (a
            /// steep slope over a tunnel is no way into it).
            std::optional<int> Floor(int cx, int cz, int y, int up, int down) {
                const int mid = m_S.cell / 2;
                for (int f = y + up; f >= y - down; --f) {
                    // Cheap filter first: the cell's middle column has a collider under the floor and air on it.
                    if (!Solid({cx * m_S.cell + mid, f - 1, cz * m_S.cell + mid}) && !Solid({cx * m_S.cell + mid - 1, f - 1, cz * m_S.cell + mid - 1}))
                        continue;
                    if (Stands(cx, cz, f)) return f;
                    if (f <= y - m_S.climb) return std::nullopt;
                }
                return std::nullopt;
            }

            static uint64_t Key(int cx, int cz, int y) {
                return (static_cast<uint64_t>(static_cast<uint32_t>(cx) & 0x1fffffu) << 43) |
                       (static_cast<uint64_t>(static_cast<uint32_t>(cz) & 0x1fffffu) << 22) | (static_cast<uint64_t>(static_cast<uint32_t>(y) & 0x3fffffu));
            }

        private:
            const voxel::World& m_World;
            const voxel::MaterialLibrary& m_Materials;
            const WalkPathSettings& m_S;
            std::span<const WalkBlock> m_Blocks;
            std::unordered_map<uint64_t, bool> m_Stands;
        };

        int FloorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
    }

    std::optional<glm::vec3> LiftedOut(const voxel::World& world, glm::vec3 feet, std::span<const glm::ivec3> batch) {
        if (batch.empty() || world.Materials() == nullptr) return std::nullopt;
        // Only feet this batch can have buried (the body's chunks among the made-again ones).
        bool inBatch = false;
        for (const float h : {0.1f, 1.6f}) {
            const glm::ivec3 c = voxel::VoxelToChunk(world.WorldToVoxel(glm::dvec3(feet.x, feet.y + h, feet.z)));
            inBatch = inBatch || std::find(batch.begin(), batch.end(), c) != batch.end();
        }
        const voxel::MaterialLibrary& materials = *world.Materials();
        const auto blocked = [&](const glm::vec3& at) {
            for (const float h : {0.1f, 0.6f, 1.1f, 1.6f})
                if (WalkSolid(materials, world.GetVoxel(world.WorldToVoxel(glm::dvec3(at.x, at.y + h, at.z))))) return true;
            return false;
        };
        if (!inBatch || !blocked(feet)) return std::nullopt;
        for (int k = 0; k < 400 && blocked(feet); ++k) feet.y += world.VoxelSize();
        if (blocked(feet)) return std::nullopt;
        return feet;
    }

    bool WalkSolid(const voxel::MaterialLibrary& materials, uint8_t id) {
        return id != 0 && (materials.Get(voxel::kWorldPalette, id).flags & voxel::kNonColliderFlags) == 0;
    }

    std::optional<int> StandingFloor(const voxel::World& world, const voxel::MaterialLibrary& materials, const glm::vec3& at,
                                     const WalkPathSettings& settings, std::span<const WalkBlock> blocks) {
        WalkField field(world, materials, settings, blocks);
        const glm::ivec3 v = world.WorldToVoxel(glm::dvec3(at));
        return field.Floor(FloorDiv(v.x, settings.cell), FloorDiv(v.z, settings.cell), v.y, settings.climb, settings.drop);
    }

    WalkPath FindWalkPath(const voxel::World& world, const voxel::MaterialLibrary& materials, const glm::vec3& from, const glm::vec3& to,
                          const WalkPathSettings& s, std::span<const WalkBlock> blocks) {
        WalkPath out;
        WalkField field(world, materials, s, blocks);
        const double vs = static_cast<double>(world.VoxelSize());
        const glm::ivec3 a = world.WorldToVoxel(glm::dvec3(from)), b = world.WorldToVoxel(glm::dvec3(to));
        const int c = s.cell;
        glm::ivec3 lo = s.boxMin, hi = s.boxMax;
        if (lo == glm::ivec3(0) && hi == glm::ivec3(0)) {
            const int margin = static_cast<int>(std::lround(160.0 / vs));
            lo = glm::min(a, b) - glm::ivec3(margin);
            hi = glm::max(a, b) + glm::ivec3(margin);
        }
        // The start: the feet's cell, else the nearest of its 8 neighbours with a standing place (feet against a wall).
        int startX = FloorDiv(a.x, c), startZ = FloorDiv(a.z, c);
        std::optional<int> startY = field.Floor(startX, startZ, a.y, s.climb, s.drop);
        for (int k = 0; k < 9 && !startY; ++k) {
            const int nx = FloorDiv(a.x, c) + (k % 3) - 1, nz = FloorDiv(a.z, c) + (k / 3) - 1;
            if ((startY = field.Floor(nx, nz, a.y, s.climb, s.drop))) {
                startX = nx;
                startZ = nz;
            }
        }
        if (!startY) return out;
        const double reach = static_cast<double>(s.reach) / vs, reachY = 2.5 / vs;
        const glm::dvec3 goal(b);

        struct Node {
            int x, z, y;
            uint64_t parent;
            double g;
        };
        std::unordered_map<uint64_t, Node> nodes;
        using Entry = std::pair<double, uint64_t>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> open;
        const auto centre = [c](int cx, int cz, int y) { return glm::dvec3(cx * c + 0.5 * c, y, cz * c + 0.5 * c); };
        const auto h = [&](int cx, int cz, int y) { return glm::length(centre(cx, cz, y) - goal); };
        const uint64_t start = WalkField::Key(startX, startZ, *startY);
        nodes[start] = {startX, startZ, *startY, start, 0.0};
        open.push({s.greed * h(startX, startZ, *startY), start});
        uint64_t found = 0;
        bool reached = false;
        double nearestD = 1.0e30;
        std::unordered_map<uint64_t, bool> closed;
        while (!open.empty() && out.expanded < s.maxNodes) {
            const uint64_t key = open.top().second;
            open.pop();
            if (closed[key]) continue;
            closed[key] = true;
            ++out.expanded;
            const Node n = nodes[key];
            const glm::dvec3 p = centre(n.x, n.z, n.y);
            const glm::dvec2 dxz(p.x - goal.x, p.z - goal.z);
            if (const double d = glm::length(p - goal); d < nearestD) {
                nearestD = d;
                out.nearest = glm::vec3(world.VoxelToWorld(glm::ivec3(0)) + p * vs);
            }
            if (glm::length(dxz) <= reach + 0.5 * c && std::abs(p.y - goal.y) <= reachY) {
                found = key;
                reached = true;
                break;
            }
            std::optional<int> side[4];
            constexpr int kDx[8] = {1, -1, 0, 0, 1, 1, -1, -1}, kDz[8] = {0, 0, 1, -1, 1, -1, 1, -1};
            for (int k = 0; k < 8; ++k) {
                const int nx = n.x + kDx[k], nz = n.z + kDz[k];
                if (nx * c < lo.x || nz * c < lo.z || nx * c >= hi.x || nz * c >= hi.z) continue;
                std::optional<int> f;
                if (k < 4) {
                    f = field.Floor(nx, nz, n.y, s.climb, s.drop);
                    side[k] = f;
                } else {
                    // A diagonal only past 2 standing orthogonals (no corner cutting).
                    const int ix = kDx[k] > 0 ? 0 : 1, iz = kDz[k] > 0 ? 2 : 3;
                    if (!side[ix] || !side[iz]) continue;
                    f = field.Floor(nx, nz, n.y, s.climb, s.drop);
                }
                if (!f) continue;
                const uint64_t nk = WalkField::Key(nx, nz, *f);
                if (closed.count(nk) != 0 && closed[nk]) continue;
                const double step = glm::length(centre(nx, nz, *f) - p) + (*f > n.y ? 2.0 * (*f - n.y) : 0.0);
                const double g = n.g + step;
                auto it = nodes.find(nk);
                if (it != nodes.end() && it->second.g <= g) continue;
                nodes[nk] = {nx, nz, *f, key, g};
                open.push({g + s.greed * h(nx, nz, *f), nk});
            }
        }
        if (!reached) return out;
        std::vector<uint64_t> chain;
        for (uint64_t k = found;; k = nodes[k].parent) {
            chain.push_back(k);
            if (k == start) break;
        }
        std::reverse(chain.begin(), chain.end());
        int lastY = nodes[chain.front()].y;
        for (const uint64_t k : chain) {
            const Node& n = nodes[k];
            const glm::dvec3 v = centre(n.x, n.z, n.y);
            const glm::dvec3 w = world.VoxelToWorld(glm::ivec3(0)) + v * vs;
            const glm::vec3 feet(w);
            if (!out.points.empty()) out.length += glm::length(feet - out.points.back());
            out.points.push_back(feet);
            out.jumps.push_back(n.y - lastY > s.stepClimb ? 1 : 0);
            lastY = n.y;
        }
        out.found = true;
        return out;
    }
}
