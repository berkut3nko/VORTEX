module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string_view>
#include <utility>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The flooded cave of the Builder (LandBuilder.cppm; castle-siege.md "The flooded cave way"): the way under water from
// Hollowkeep's cistern to the goblin mine's pillar gallery.

namespace vortex::voxel::landbuild {

    // The mine's end of the cave in its own frame, whose zero is the cistern's broken wall: the middle of the opening in the
    // pillar gallery's far wall.
    constexpr glm::vec2 kCaveMouth(32.5f, 169.0f);
    // The water's level over F, the floor at both ends.
    constexpr float kCaveWater = -0.5f;

    /// The flooded cave. The frame's zero is the middle of the cistern's broken wall, +v runs to the mine, F is the floor at both
    /// ends and the water stands 0.5 m under it. 4 halls with air under their roofs, and between them passages that are
    /// full to the roof; the longest has no air for 23 m. A lamp or a crystal marks each air place and each passage.
    void Builder::FloodedCave() {
        const auto snap = [&](float y) { return std::floor(y / vs + 0.5f) * vs; };
        const bool placed = m_Site.ground != 0.0f;   // beside the castle's cistern, not alone on the bench
        const float F = m_Site.ground != 0.0f ? snap(m_Site.ground) : snap(G(0.0f, 0.0f) - 12.0f);
        m_Site.ground = F;
        const uint8_t rock = m.stone, dark = Or(m.stoneDark, m.stone), crystal = Or(m.crystal, m.torch);

        std::vector<FortRecord> caverns;   // after the rock round all of them
        bool low = false;                  // the ground cuts into a hall or its roof
        // A cavern from `lo` to `hi` over F, flooded up to the water's level.
        const auto cavern = [&](const char* name, float u0, float v0, float u1, float v1, float lo, float hi, float rough, float vault, bool wet = true) {
            float ground = 0.0f, top = 0.0f;
            Range(u0 - 2.5f, v0 - 2.5f, u1 + 2.5f, v1 + 2.5f, ground, top);
            low = low || ground < F + hi + 3.5f;
            const glm::vec2 a = W(u0, v0), b = W(u1, v1);
            FortRecord r = FortCavernRecord(glm::min(a, b), glm::max(a, b), F + lo, F + hi, rough, vault, 0, 0, vs);
            if (wet) r.length = kCaveWater - lo;
            caverns.push_back(r);
            FortRoom room;
            room.name = name;
            room.box = {glm::vec3(std::min(a.x, b.x), F + lo, std::min(a.y, b.y)), glm::vec3(std::max(a.x, b.x), F + hi, std::max(a.y, b.y))};
            const glm::vec2 e = W(0.5f * (u0 + u1), v0 + 1.0f), l = W(0.5f * (u0 + u1), v1);
            const float eye = std::min(std::max(1.6f, lo + 1.0f), hi - 0.75f);
            room.eye = {e.x, F + eye, e.y};
            room.look = {l.x, F + std::min(eye, hi) - 1.0f, l.y};
            room.floor = F + lo;
            m_Site.plan.rooms.push_back(room);
        };
        cavern("way-in", -1.5f, -0.5f, 1.5f, 11.0f, -3.5f, 0.75f, 0.5f, 0.5f);
        cavern("north-hall", -6.5f, 10.0f, 8.0f, 28.0f, -5.0f, 3.0f, 1.0f, 2.0f);
        cavern("first-dive", 4.0f, 27.0f, 6.5f, 43.0f, -4.5f, -2.0f, 0.5f, 0.5f);
        cavern("low-hall", -2.0f, 42.0f, 9.5f, 58.0f, -6.0f, 2.5f, 1.0f, 2.0f);
        cavern("second-dive", -1.5f, 57.0f, 1.0f, 75.0f, -4.5f, -2.0f, 0.5f, 0.5f);
        cavern("bell", -3.0f, 74.0f, 2.0f, 79.0f, -4.5f, 1.25f, 0.5f, 1.0f);
        cavern("third-dive", 0.0f, 78.0f, 2.5f, 96.0f, -4.5f, -2.0f, 0.5f, 0.5f);
        cavern("lake", -8.0f, 95.0f, 10.5f, 117.0f, -6.5f, 5.5f, 1.0f, 4.0f);
        cavern("long-dive", 7.0f, 116.0f, 9.5f, 139.0f, -5.0f, -2.25f, 0.5f, 0.5f);
        cavern("south-hall", 0.0f, 138.0f, 12.0f, 152.0f, -5.5f, 3.0f, 1.0f, 2.0f);
        cavern("last-dive", 11.0f, 142.0f, 24.0f, 144.5f, -4.5f, -2.0f, 0.5f, 0.5f);
        cavern("landing", 23.0f, 138.0f, 35.0f, 152.0f, -4.0f, 3.5f, 1.0f, 2.0f);
        cavern("dry-way", 31.0f, 151.0f, 34.0f, 166.0f, 0.0f, 3.0f, 0.5f, 0.75f, false);
        // One mass of rock where the ground is too low: the bench's slopes. The castle's hill covers every hall.
        if (low) Pillar(-10.5f, -3.0f, 37.5f, 168.5f, F - 8.5f, F + 9.0f, rock);
        for (const FortRecord& r : caverns) Add(r);
        // The long dive's mouth, cut clean: the ragged edges of the lake and of the passage would leave a crumb between them.
        Box(7.0f, 116.0f, 9.5f, 118.5f, F - 5.0f, F - 1.75f, m.water);

        // A ledge of rock out of the water, its outline worn and a shelf under it on every side.
        const auto ledge = [&](float u0, float v0, float u1, float v1, float from) {
            Box(u0 - 0.75f, v0 - 0.75f, u1 + 0.75f, v1 + 0.75f, F + from, F - 1.25f, dark);
            Box(u0 - 0.375f, v0 + 0.25f, u1 + 0.25f, v1 - 0.5f, F - 1.25f, F - 0.625f, dark);
            Box(u0, v0 + 1.125f, u1, v1 - 0.75f, F - 1.25f, F, rock);
            Box(u0 + 0.375f, v0 + 0.5f, u1 - 0.625f, v1 - 0.25f, F - 1.25f, F, rock);
            Box(u0 + 1.0f, v0, u1 - 1.0f, v1, F - 1.25f, F - 0.125f, rock);
            Box(u1 - 0.875f, v0 + 1.25f, u1 - 0.125f, v0 + 1.875f, F, F + 0.375f, dark);   // a fallen stone
        };
        ledge(5.5f, 13.0f, 8.5f, 18.5f, -5.0f);
        ledge(-2.0f, 47.0f, 1.0f, 52.0f, -6.0f);
        ledge(-1.5f, 103.0f, 3.0f, 108.0f, -6.5f);
        ledge(0.0f, 147.0f, 3.0f, 152.0f, -5.5f);
        // The landing's beach up to the dry way.
        Box(22.5f, 146.0f, 35.5f, 152.5f, F - 4.0f, F - 1.0f, dark);
        Box(22.5f, 147.25f, 35.5f, 151.0f, F - 1.0f, F, rock);
        Box(24.5f, 146.75f, 28.0f, 147.25f, F - 1.0f, F - 0.125f, rock);
        Box(30.0f, 146.25f, 33.5f, 147.25f, F - 1.0f, F - 0.25f, rock);
        Box(28.75f, 147.5f, 29.75f, 148.25f, F, F + 0.5f, dark);   // a fallen stone
        Box(30.5f, 151.0f, 34.5f, 152.5f, F - 1.0f, F, rock);
        // Pillars the water left in the lake.
        for (const glm::vec2 p : {glm::vec2(-4.5f, 99.0f), glm::vec2(5.5f, 110.5f)}) {
            Pillar(p.x, p.y, p.x + 2.0f, p.y + 2.0f, F - 6.5f, F + 7.0f, dark);
            Box(p.x - 0.5f, p.y - 0.25f, p.x + 2.5f, p.y + 2.25f, F - 6.5f, F - 3.0f, dark);
        }

        // The mouth into the mine: a clean opening with the miners' timber in it.
        Box(kCaveMouth.x - 2.0f, 165.0f, kCaveMouth.x + 2.0f, kCaveMouth.y, F - 0.5f, F, rock);
        Box(kCaveMouth.x - 2.0f, 165.0f, kCaveMouth.x + 2.0f, kCaveMouth.y, F, F + 4.0f, 0);
        TimberSet({kCaveMouth.x, 166.0f}, {0.0f, 1.0f}, 2.0f, F, 3.875f);
        TimberSet({kCaveMouth.x, 168.5f}, {0.0f, 1.0f}, 2.0f, F, 3.875f);

        // A lamp on each ledge. The castle's people hung them, the first one in the cistern.
        if (placed) LampPost(-3.25f, -6.5f, F);
        LampPost(6.5f, 15.5f, F, 11.0f, 7.0f);
        LampPost(0.0f, 49.5f, F, 11.0f, 7.0f);
        LampPost(0.75f, 105.5f, F, 14.0f, 10.0f);
        LampPost(1.5f, 149.5f, F, 11.0f, 7.0f);
        LampPost(27.0f, 149.5f, F, 11.0f, 7.0f);
        LampPost(33.5f, 158.5f, F);
        // Crystals in the rock beside each passage's way in, seen from the hall before it, and in the bell.
        const auto glow = [&](float u, float v, float y) {
            Pillar(u, v - 0.25f, u + 0.5f, v + 1.25f, F + y, F + y + 1.25f, crystal);
            Pillar(u + 0.5f, v - 0.25f, u + 0.75f, v + 1.25f, F + y, F + y + 0.625f, crystal);
            Light(u + 0.25f, v - 0.625f, F + y + 0.75f, glm::vec3(0.5f, 0.78f, 1.0f), 5.0f, 8.0f);
        };
        glow(7.0f, 28.0f, -4.0f);
        glow(1.25f, 58.0f, -4.5f);
        glow(-2.75f, 78.5f, -0.75f);
        glow(2.75f, 117.0f, -5.0f);
        glow(5.5f, 117.0f, -5.0f);
        // In the far wall of the south hall, under water: the end of the long dive, seen from its start.
        Pillar(7.75f, 151.5f, 8.75f, 153.25f, F - 4.5f, F - 2.75f, crystal);
        Pillar(12.0f, 145.0f, 12.75f, 145.75f, F - 4.5f, F - 3.0f, crystal);
        Light(11.5f, 145.25f, F - 3.5f, glm::vec3(0.5f, 0.78f, 1.0f), 5.0f, 8.0f);

        const auto at = [&](float u, float v) {
            const glm::vec2 p = W(u, v);
            return glm::vec3(p.x, F, p.y);
        };
        m_Site.plan.walkFrom = at(32.5f, 149.0f);
        m_Site.plan.walkTargets = {at(32.5f, 160.0f), at(kCaveMouth.x, 168.0f)};
        m_Site.way = {at(0.0f, -6.5f), at(kCaveMouth.x, 168.0f)};
    }
}

namespace vortex::voxel {

    using namespace landbuild;

    void PlanFloodedCave(const LandMap& map, const LandGeneratorSettings& land, LandStructures& structures) {
        const LandStructureSite* mine = FindLandStructure(structures, LandStructureKind::GoblinDungeon);
        if (!mine || !map.site.placed) return;
        const FortPlan fort = PlanFort(map, land);
        // The pillar gallery's far wall and the way out of it (goblin-mines.md "The mouth of the flooded cave").
        const FortRoom* gallery = nullptr;
        for (const FortRoom& r : mine->plan.rooms)
            if (std::string_view(r.name) == "gallery") gallery = &r;
        if (!gallery) return;
        const glm::vec2 mouth = mine->at + Turned(mine->turn, {30.0f, 30.0f});
        const glm::vec2 from(fort.caveMouth.x, fort.caveMouth.z);
        // The cave is drawn for the hill between these 2 places: no other map gets one.
        if (glm::length(mouth - (from + kCaveMouth)) > 0.25f || std::abs(gallery->floor - fort.caveMouth.y) > 0.01f) return;
        LandStructureSite site;
        site.kind = LandStructureKind::FloodedCave;
        site.at = glm::floor(from / land.voxelSize + 0.5f) * land.voxelSize;
        site.ground = fort.caveMouth.y;
        site.hash = 1u;
        Builder(map, land, site).Build(site.hash);
        site.role = LandRole::Dungeon;
        site.cluster = 0;
        for (const LandStructureSite& s : structures.sites) site.cluster = std::max(site.cluster, s.cluster + 1);
        site.group = LandStructureGroup::Dungeon;
        structures.sites.push_back(std::move(site));
    }

    SwimWay FindSwimWay(const std::function<uint8_t(const glm::ivec3&)>& voxel, uint8_t water, float vs, glm::vec3 lo, glm::vec3 hi, glm::vec3 from,
                        glm::vec3 to) {
        // A grid of 2 voxels. A place is one of the feet: the body's 5 x 5 voxels are free of solid from them up to the head.
        constexpr int kCell = 2;
        const glm::ivec3 b0(glm::floor(lo / vs)), size = (glm::ivec3(glm::ceil(hi / vs)) - b0) / kCell;
        SwimWay out;
        if (size.x <= 0 || size.y <= 0 || size.z <= 0) return out;
        const int body = int(std::lround(1.75f / (vs * kCell))), eye = int(std::lround(1.5f / (vs * kCell))), climb = int(std::lround(1.125f / (vs * kCell)));
        const auto index = [&](const glm::ivec3& c) { return (size_t(c.y) * size_t(size.z) + size_t(c.z)) * size_t(size.x) + size_t(c.x); };
        const auto inside = [&](const glm::ivec3& c) { return c.x >= 0 && c.y >= 0 && c.z >= 0 && c.x < size.x && c.y < size.y && c.z < size.z; };
        const size_t total = size_t(size.x) * size_t(size.y) * size_t(size.z);
        enum : uint8_t { Air = 0, Water = 1, Solid = 2 };
        std::vector<uint8_t> cell(total, Air);
        for (int y = 0; y < size.y; ++y)
            for (int z = 0; z < size.z; ++z)
                for (int x = 0; x < size.x; ++x) {
                    uint8_t& c = cell[index({x, y, z})];
                    for (int k = 0; k < kCell * kCell * kCell; ++k) {
                        const uint8_t id = voxel(b0 + glm::ivec3(x, y, z) * kCell + glm::ivec3(k & 1, (k >> 1) & 1, k >> 2));
                        c = std::max<uint8_t>(c, id == 0 ? Air : id == water ? Water : Solid);
                    }
                }
        // 0 no place, 1 the eye under water, 2 the eye in air.
        std::vector<uint8_t> place(total, 0);
        for (int y = 0; y + body < size.y; ++y)
            for (int z = 1; z + 1 < size.z; ++z)
                for (int x = 1; x + 1 < size.x; ++x) {
                    bool free = true;
                    for (int h = 0; h < body && free; ++h)
                        for (int k = 0; k < 9 && free; ++k) free = cell[index({x + k % 3 - 1, y + h, z + k / 3 - 1})] != Solid;
                    if (!free) continue;
                    bool held = cell[index({x, y, z})] == Water;
                    for (int d = 1; d <= climb && !held && y - d >= 0; ++d) held = cell[index({x, y - d, z})] != Air;
                    if (held) place[index({x, y, z})] = cell[index({x, y + eye, z})] == Water ? 1 : 2;
                }
        const auto nearest = [&](glm::vec3 p) {
            const glm::ivec3 c = (glm::ivec3(glm::floor(p / vs)) - b0) / kCell;
            glm::ivec3 best(-1);
            int bestD = 1 << 30;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dz = -2; dz <= 2; ++dz)
                    for (int dx = -2; dx <= 2; ++dx) {
                        const glm::ivec3 q = c + glm::ivec3(dx, dy, dz);
                        const int d = dx * dx + dy * dy + dz * dz;
                        if (inside(q) && place[index(q)] == 2 && d < bestD) {
                            bestD = d;
                            best = q;
                        }
                    }
            return best;
        };
        const glm::ivec3 start = nearest(from), goal = nearest(to);
        if (start.x < 0 || goal.x < 0) return out;
        static constexpr int kStep[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        // The air reached so far grows by the nearest air over water each time, so the longest of these dives is the least
        // that a way to the goal can have.
        std::vector<uint8_t> reached(total, 0);
        std::vector<glm::ivec3> air, stack{start};
        reached[index(start)] = 1;
        std::vector<int32_t> dive(total, -1);
        for (;;) {
            while (!stack.empty()) {
                const glm::ivec3 c = stack.back();
                stack.pop_back();
                air.push_back(c);
                for (const auto& s : kStep) {
                    const glm::ivec3 q = c + glm::ivec3(s[0], s[1], s[2]);
                    if (!inside(q) || place[index(q)] != 2 || reached[index(q)]) continue;
                    reached[index(q)] = 1;
                    stack.push_back(q);
                }
            }
            if (reached[index(goal)]) {
                out.reached = true;
                return out;
            }
            std::fill(dive.begin(), dive.end(), -1);
            std::vector<glm::ivec3> queue = air;
            for (const glm::ivec3& c : queue) dive[index(c)] = 0;
            bool found = false;
            for (size_t n = 0; n < queue.size() && !found; ++n) {
                const glm::ivec3 c = queue[n];
                for (const auto& s : kStep) {
                    const glm::ivec3 q = c + glm::ivec3(s[0], s[1], s[2]);
                    if (!inside(q) || place[index(q)] == 0 || dive[index(q)] >= 0) continue;
                    dive[index(q)] = dive[index(c)] + 1;
                    if (place[index(q)] == 2) {
                        const float metres = float(dive[index(q)]) * vs * float(kCell);
                        // A dip under a low roof is no dive.
                        if (metres > 2.0f) ++out.dives;
                        out.longestDive = std::max(out.longestDive, metres);
                        reached[index(q)] = 1;
                        stack.push_back(q);
                        found = true;
                        break;
                    }
                    queue.push_back(q);
                }
            }
            if (!found) return out;
        }
    }
}
