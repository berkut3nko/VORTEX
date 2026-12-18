module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <utility>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The Sealed Levels of the Builder (LandBuilder.cppm; goblin-mines.md "The maze"): three districts of a grid maze under the
// goblin mine, a locked room between two of them, and the Ledger's vault at the end.

namespace vortex::voxel {

    namespace {
        constexpr int kI = kMineMazeWide, kJ = kMineMazeDeep;
        constexpr float kPitch = 4.5f;                      // a cell with half of the walls round it
        constexpr float kU0 = 42.0f, kV0 = -37.0f;          // the grid's corner in the mine's frame
        constexpr float kMidU = 60.0f, kMidV = -21.25f;     // the site's place in the mine's frame
        constexpr float kDown = 11.25f;                     // the maze's floor under the Great Dig's
        constexpr float kLodeUp = 7.25f;                    // the Mother Lode's floor over the maze's
        constexpr float kHigh = 3.5f, kLow = 2.75f;         // the drifts' and the warren's clear height
        constexpr float kDoorHigh = 2.5f;
        constexpr float kRoom1U = 55.5f, kRoom1V = -23.5f, kRoom2U = 69.0f, kRoom2V = -32.5f, kRoom3U = 69.0f, kRoom3V = -12.25f;
        constexpr float kAnteU = 61.875f;                   // the middle of the second blade's passage
        constexpr float kLogPivotUp = 2.375f, kBladePivotUp = 3.375f;
        constexpr std::array<glm::ivec2, 4> kSides = {glm::ivec2(1, 0), glm::ivec2(0, 1), glm::ivec2(-1, 0), glm::ivec2(0, -1)};

        size_t At(glm::ivec2 c) { return size_t(c.x + c.y * kI); }
        float CellU(int i) { return kU0 + kPitch * (float(i) + 0.5f); }
        float CellV(int j) { return kV0 + kPitch * (float(j) + 0.5f); }
        /// The district of a cell: 1 the miners' drifts, 2 the warren, 3 the Ledger's drifts, 0 none.
        int DistrictOf(glm::ivec2 c) {
            if (c.y >= 4) return c.x <= 3 ? 1 : 0;
            if (c.y <= 1) return c.x <= 4 ? 2 : c.x == 7 ? 3 : 0;
            return c.x >= 4 ? 3 : 0;
        }
        /// How many sides of a cell are open, and one of them.
        int Ways(const MineMazePlan& plan, glm::ivec2 c, glm::ivec2& in) {
            int ways = 0;
            for (const glm::ivec2 s : kSides)
                if (plan.Open(c, c + s)) {
                    ++ways;
                    in = s;
                }
            return ways;
        }

        struct MazeFrame {
            glm::vec2 at{0.0f};   // the mine's place
            int turn = 0;
            float floor = 0.0f;
            glm::vec3 P(float u, float v, float h) const {
                const glm::vec2 p = at + landbuild::Turned(turn, {u, v});
                return {p.x, floor + h, p.y};
            }
            TowerBox Box(float u0, float v0, float u1, float v1, float h0, float h1) const {
                const glm::vec3 a = P(u0, v0, h0), b = P(u1, v1, h1);
                return {glm::min(a, b), glm::max(a, b)};
            }
        };
        MazeFrame FrameOf(const LandStructureSite& site) { return {site.at - landbuild::Turned(site.turn, {kMidU, kMidV}), site.turn, site.ground}; }

        /// Joins the cells of [i0, i1] x [j0, j1] into a tree whose edges come in the order of their hashes, and adds the first
        /// edge left over as a loop.
        void Carve(MineMazePlan& plan, uint32_t hash, int i0, int i1, int j0, int j1) {
            struct Edge {
                uint32_t key;
                glm::ivec2 c;
                int dir;   // 0: to +u, 1: to +v
            };
            std::vector<Edge> edges;
            for (int j = j0; j <= j1; ++j)
                for (int i = i0; i <= i1; ++i)
                    for (int dir = 0; dir < 2; ++dir) {
                        if (dir == 0 ? i == i1 : j == j1) continue;
                        edges.push_back({Hash32(hash + uint32_t(i + j * kI + dir * kI * kJ) * 0x9e3779b9u), {i, j}, dir});
                    }
            std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) {
                return a.key != b.key ? a.key < b.key : std::make_pair(At(a.c), a.dir) < std::make_pair(At(b.c), b.dir);
            });
            std::array<size_t, size_t(kI * kJ)> root{};
            for (size_t k = 0; k < root.size(); ++k) root[k] = k;
            const auto find = [&](size_t k) {
                while (root[k] != k) k = root[k];
                return k;
            };
            bool loop = false;
            for (const Edge& e : edges) {
                const size_t a = find(At(e.c)), b = find(At(e.c + kSides[size_t(e.dir)]));
                if (a == b && loop) continue;
                loop = loop || a == b;
                root[a] = b;
                plan.open[At(e.c)] |= uint8_t(1u << e.dir);
            }
        }

        /// Adds the shortest way from `from` to `to` through the open sides to `way`.
        void FindWay(const MineMazePlan& plan, glm::ivec2 from, glm::ivec2 to, std::vector<glm::ivec2>& way) {
            std::array<int, size_t(kI * kJ)> next;
            next.fill(-1);
            std::vector<glm::ivec2> queue = {to};
            next[At(to)] = int(At(to));
            for (size_t n = 0; n < queue.size(); ++n) {
                const glm::ivec2 c = queue[n];
                for (const glm::ivec2 s : kSides) {
                    if (!plan.Open(c, c + s) || next[At(c + s)] >= 0) continue;
                    next[At(c + s)] = int(At(c));
                    queue.push_back(c + s);
                }
            }
            for (glm::ivec2 c = from; next[At(c)] >= 0;) {
                way.push_back(c);
                if (c == to) break;
                const int k = next[At(c)];
                c = {k % kI, k / kI};
            }
        }
    }

    bool MineMazePlan::Open(glm::ivec2 a, glm::ivec2 b) const {
        if (b.x < a.x || b.y < a.y) std::swap(a, b);
        if (a.x < 0 || a.y < 0 || b.x >= kI || b.y >= kJ) return false;
        return (open[At(a)] & (b.x > a.x ? 1u : 2u)) != 0;
    }

    MineMazePlan PlanMineMaze(uint32_t hash) {
        MineMazePlan p;
        const uint32_t h = Hash32(hash + 0x6d617a65u);
        p.door1 = 2 + int(h & 1u);
        p.door2 = p.door1 == 2 ? 0 : int((h >> 1) & 1u);   // never the log's way straight on from the first lock
        p.door3 = int((h >> 2) & 1u);
        const uint32_t first = (h >> 3) & 3u;
        p.elements = {ShrineElement(first), ShrineElement((first + 1u + (h >> 5) % 3u) & 3u)};
        p.open[At({4, 0})] |= 2u;         // the totem's two cells
        p.open[At({3, p.door2})] |= 1u;   // the log's narrow place
        p.open[At({7, 0})] |= 2u;
        p.open[At({7, 1})] |= 2u;         // the first blade
        // A district whose way has under kWayCells cells is no maze: the next of kTries hashes cuts it again.
        constexpr size_t kWayCells = 5;
        constexpr uint32_t kTries = 64;
        const auto district = [&](uint32_t salt, int i0, int i1, int j0, int j1, glm::ivec2 from, glm::ivec2 to) {
            const std::array<uint8_t, size_t(kI * kJ)> before = p.open;
            const size_t walked = p.way.size();
            for (uint32_t n = 0; n < kTries; ++n) {
                p.open = before;
                p.way.resize(walked);
                Carve(p, h + salt + 16u * n, i0, i1, j0, j1);
                FindWay(p, from, to, p.way);
                if (p.way.size() - walked >= kWayCells) return;
            }
        };
        district(1u, 0, 3, 4, 6, {1, 4}, {p.door1, 4});
        district(2u, 0, 3, 0, 1, {5 - p.door1, 1}, {4, 1 - p.door2});
        district(3u, 4, 7, 2, 3, {7, p.door3}, {4, 3});
        return p;
    }

    MineMaze MineMazeOf(const LandStructureSite& site) {
        MineMaze out;
        if (site.kind != LandStructureKind::MineMaze) return out;
        const MazeFrame f = FrameOf(site);
        const MineMazePlan p = PlanMineMaze(site.hash);
        out.placed = true;
        out.elements = p.elements;
        out.entrance = f.P(43.75f, -20.75f, kDown);
        out.exit = f.P(84.0f, 10.25f, kLodeUp);
        const float in1 = CellU(p.door1), out1 = CellU(5 - p.door1), in2 = CellV(1 - p.door2), out2 = CellV(p.door3);
        out.locks[0] = {f.P(kRoom1U, kRoom1V, 0.0f), site.turn, out1 - kRoom1U, f.P(in1, -17.5f, 0.0f),
                        f.Box(out1 - 1.0f, -28.75f, out1 + 1.0f, -27.25f, 0.0f, kDoorHigh)};
        out.locks[1] = {f.P(kRoom2U, kRoom2V, 0.0f), (site.turn + 1) & 3, out2 - kRoom2V, f.P(63.125f, in2, 0.0f),
                        f.Box(72.75f, out2 - 1.0f, 74.25f, out2 + 1.0f, 0.0f, kDoorHigh)};
        out.locks[2] = {f.P(kRoom3U, kRoom3V, 0.0f), (site.turn + 1) & 3, 0.0f, f.P(kAnteU, kRoom3V, 0.0f),
                        f.Box(73.0f, kRoom3V - 1.0f, 74.0f, kRoom3V + 1.0f, 0.0f, kDoorHigh)};
        out.vault = f.Box(74.0f, kRoom3V - 1.75f, 77.0f, kRoom3V + 1.75f, 0.0f, 3.0f);
        out.back = f.Box(77.0f, kRoom3V - 1.0f, 78.0f, kRoom3V + 1.0f, 0.0f, kDoorHigh);
        return out;
    }

    LandTraps MineMazeTrapsOf(const LandStructureSite& site) {
        LandTraps traps;
        const MazeFrame f = FrameOf(site);
        const glm::vec2 across = landbuild::Turned(site.turn, {0.0f, 1.0f});
        const glm::ivec3 axis(int(std::lround(across.x)), 0, int(std::lround(across.y)));
        LandTrapBlade log;   // as the low drift's
        log.pivot = f.P(60.0f, CellV(PlanMineMaze(site.hash).door2), kLogPivotUp);
        log.axis = axis;
        log.arm = 1.5f;
        log.head = {2.0f, 0.5f, 0.5f};
        log.swing = 512;
        log.periodTicks = 168;
        log.floor = f.floor;
        log.spanHalf = 0.25f;
        log.radius = 1.125f;
        log.log = true;
        traps.blades.push_back(log);
        // The blades swing across their passages; the second passage is narrower. Each head stays a voxel off the walls.
        for (const bool second : {false, true}) {
            LandTrapBlade b;
            b.pivot = f.P(second ? kAnteU : CellU(7), second ? -19.0f : -28.0f, kBladePivotUp);
            b.axis = axis;
            b.arm = 2.25f;
            b.head = {1.25f, 0.75f, 0.25f};
            b.swing = second ? 200 : 273;
            b.periodTicks = 180;
            b.phaseTicks = second ? 90 : 0;
            b.floor = f.floor;
            b.spanHalf = second ? 0.75f : 1.0f;
            traps.blades.push_back(b);
        }
        return traps;
    }
}

namespace vortex::voxel::landbuild {

    void Builder::MineMaze() {
        const glm::vec2 middle = m_Site.at;
        m_Site.at = middle - Turned(m_Site.turn, {kMidU, kMidV});   // the records are given in the mine's frame
        const LandCave& cave = m_Map.cave;
        const glm::vec2 offset = m_Site.at - (m_Land.origin + glm::vec2(cave.x[1], cave.z[1]));
        const bool underMine = cave.placed && offset.x * offset.x + offset.y * offset.y < 1.0f;
        float lo = 0.0f, hi = 0.0f;
        Range(41.25f, -37.75f, 85.5f, 11.5f, lo, hi);
        // Off the map (a bench preset) the shaft's head lies just under the lowest ground.
        const float dig = underMine ? std::floor((cave.y[1] - 0.55f * cave.radius) / vs + 0.5f) * vs - 8.0f : std::floor(lo - 5.0f);
        const float M = dig - kDown, L = M + kLodeUp;
        m_Site.ground = M;
        const MineMazePlan plan = PlanMineMaze(m_Hash);

        const uint8_t granite = Or(m.granite, m.stone), core = Or(m.bedrock, granite), dark = Or(m.stoneDark, m.stone);
        const uint8_t tuff = Or(m.tuff, m.stone), quoin = Or(m.graniteQuoin, granite), ashlar = Or(m.ashlar, m.stone);

        // The rock that the levels are cut from: bedrock in a granite shell. Every face below stands before it.
        Pillar(41.25f, -37.75f, 78.75f, -4.75f, M - 1.25f, M + 4.5f, granite);
        Pillar(41.5f, -37.5f, 78.5f, -5.0f, M - 1.0f, M + 4.25f, core);
        Pillar(42.25f, -27.75f, 50.75f, -19.25f, M + 4.25f, dig + 4.0f, m.stone);   // the shaft's lining up to the smelter
        Pillar(78.0f, -13.75f, 85.5f, -4.5f, M - 1.0f, M + 3.75f, m.stone);         // round the way out
        Pillar(82.5f, -5.0f, 85.5f, 11.5f, M - 1.0f, L + 3.5f, m.stone);

        // A district is one block of its own stone, 0.5 m past its cells. Each closed side between two cells has a core of
        // bedrock 0.5 m thick with a post at every corner, so nobody digs from one way into the next.
        struct Area {
            int i0, j0, i1, j1;   // its first and its last cell
            float high;
            uint8_t face;
        };
        const std::array<Area, 4> areas = {{{0, 4, 3, 6, kHigh, dark}, {0, 0, 4, 1, kLow, tuff}, {4, 2, 7, 3, kHigh, granite}, {7, 0, 7, 1, kHigh, granite}}};
        for (const Area& a : areas)
            Box(CellU(a.i0) - 2.0f, CellV(a.j0) - 2.0f, CellU(a.i1) + 2.0f, CellV(a.j1) + 2.0f, M - 0.5f, M + a.high + 0.5f, a.face);
        struct Space {
            float u0, v0, u1, v1, high;
        };
        std::vector<Space> spaces;
        for (const Area& a : areas)
            for (int j = a.j0; j <= a.j1; ++j)
                for (int i = a.i0; i <= a.i1; ++i) {
                    const float u = CellU(i), v = CellV(j), y0 = M - 0.5f, y1 = M + a.high + 0.5f;
                    // The log's narrow place is 2.5 m wide; the warren's other ways 2.25 m, as goblins dig.
                    const float half = a.high == kHigh ? 1.5f : i == 3 ? 1.25f : 1.125f;
                    spaces.push_back({u - 1.5f, v - 1.5f, u + 1.5f, v + 1.5f, a.high});
                    if (i < a.i1 && j < a.j1) Box(u + 2.0f, v + 2.0f, u + 2.5f, v + 2.5f, y0, y1, core);
                    if (plan.Open({i, j}, {i + 1, j})) spaces.push_back({u + 1.5f, v - half, u + 3.0f, v + half, a.high});
                    else if (i < a.i1) Box(u + 2.0f, v - 2.0f, u + 2.5f, v + 2.0f, y0, y1, core);
                    if (plan.Open({i, j}, {i, j + 1})) spaces.push_back({u - half, v + 1.5f, u + half, v + 3.0f, a.high});
                    else if (j < a.j1) Box(u - 2.0f, v + 2.0f, u + 2.0f, v + 2.5f, y0, y1, core);
                }
        // The rooms, each with a face of its own.
        const auto faced = [&](float u0, float v0, float u1, float v1, float high, float thick, uint8_t face) {
            Box(u0 - thick, v0 - thick, u1 + thick, v1 + thick, M - thick, M + high + thick, face);
            spaces.push_back({u0, v0, u1, v1, high});
        };
        faced(42.75f, -27.25f, 50.25f, -19.75f, kHigh, 0.5f, dark);                      // the shaft's foot
        spaces.push_back({48.25f, -19.75f, 50.25f, -18.25f, kHigh});                     // ... and its way to the drifts
        faced(51.75f, -27.25f, 59.25f, -19.75f, kHigh, 0.25f, ashlar);                   // the first lock's
        faced(65.25f, -36.25f, 72.75f, -28.75f, kHigh, 0.25f, ashlar);                   // the second's
        faced(60.75f, -19.75f, 63.0f, -6.25f, kHigh, 0.25f, granite);                    // the antechamber and its passage
        faced(64.0f, kRoom3V - 5.0f, 73.0f, kRoom3V + 5.0f, kHigh, 0.25f, ashlar);       // the third's
        faced(74.0f, kRoom3V - 1.75f, 77.0f, kRoom3V + 1.75f, 3.0f, 0.25f, granite);     // the vault

        // The doors of the locks, each in a frame of quoins through the core.
        struct Opening {
            float u0, v0, u1, v1;
            bool alongV;   // the way through runs along v
        };
        const float in1 = CellU(plan.door1), out1 = CellU(5 - plan.door1), in2 = CellV(1 - plan.door2), out2 = CellV(plan.door3);
        const std::array<Opening, 7> doors = {{{in1 - 1.0f, -19.75f, in1 + 1.0f, -18.25f, true},
                                               {out1 - 1.0f, -28.75f, out1 + 1.0f, -27.25f, true},
                                               {63.75f, in2 - 1.0f, 65.25f, in2 + 1.0f, false},
                                               {72.75f, out2 - 1.0f, 74.25f, out2 + 1.0f, false},
                                               {63.0f, kRoom3V - 1.0f, 64.0f, kRoom3V + 1.0f, false},
                                               {73.0f, kRoom3V - 1.0f, 74.0f, kRoom3V + 1.0f, false},
                                               {77.0f, kRoom3V - 1.0f, 78.0f, kRoom3V + 1.0f, false}}};
        for (const Opening& d : doors) {
            const float gu = d.alongV ? 0.25f : 0.0f, gv = 0.25f - gu;
            Box(d.u0 - gu, d.v0 - gv, d.u1 + gu, d.v1 + gv, M - 0.25f, M + kDoorHigh + 0.25f, quoin);
        }
        for (const Space& s : spaces) Box(s.u0, s.v0, s.u1, s.v1, M, M + s.high, 0);
        for (const Opening& d : doors) Box(d.u0, d.v0, d.u1, d.v1, M, M + kDoorHigh, 0);
        // The niches of the first lock's 2 runes, in the side walls as a shrine's.
        Box(51.375f, kRoom1V - 0.75f, 51.75f, kRoom1V + 0.75f, M + 0.5f, M + 2.5f, 0);
        Box(59.25f, kRoom1V - 0.75f, 59.625f, kRoom1V + 0.75f, M + 0.5f, M + 2.5f, 0);

        MineMazeShaft(M, dig, underMine);
        MineMazeWayOut(M, L);

        // The screen of the second lock: a wall across the room with an arch 2 m wide, its core bedrock.
        for (const bool inner : {false, true}) {
            const float a = inner ? 70.0f : 69.875f, b = inner ? 70.25f : 70.375f;
            const uint8_t id = inner ? core : ashlar;
            Box(a, kRoom2V - 3.75f, b, kRoom2V - 1.0f, M, M + kHigh, id);
            Box(a, kRoom2V + 1.0f, b, kRoom2V + 3.75f, M, M + kHigh, id);
            Box(a, kRoom2V - 1.0f, b, kRoom2V + 1.0f, M + 2.25f, M + kHigh, id);
        }

        MineMazeDress(M, plan);

        // The vault: the tally slab with its iron plate, a chest, and the foot of the Mother Lode's crystal.
        Box(76.0f, kRoom3V + 1.125f, 77.0f, kRoom3V + 1.75f, M, M + 1.0f, granite);
        Box(76.125f, kRoom3V + 1.0f, 76.75f, kRoom3V + 1.125f, M + 0.25f, M + 0.875f, m.iron);
        Chest(74.25f, kRoom3V + 1.25f, M);
        Box(74.5f, kRoom3V - 2.0f, 76.5f, kRoom3V - 1.625f, M, M + 3.0f, Or(m.crystal, m.torch));
        Light(75.5f, kRoom3V - 1.125f, M + 2.0f, glm::vec3(0.5f, 0.78f, 1.0f), 5.0f, 7.0f);
        Note("maze_vault", 76.5f, kRoom3V + 0.75f, M + 1.25f);

        // What the checks read: every cell and room on foot from the shaft's head, and the cores.
        const MazeFrame f{m_Site.at, m_Site.turn, M};
        m_Site.plan.walkFrom = f.P(43.75f, -20.75f, kDown);
        for (int j = 0; j < kJ; ++j)
            for (int i = 0; i < kI; ++i) {
                const int d = DistrictOf({i, j});
                if (d == 0) continue;
                // A dead end's back is full; the totem stands in the middle of its cell.
                glm::ivec2 in(0);
                const float by = Ways(plan, {i, j}, in) == 1 ? 1.0f : 0.0f;
                const float u = CellU(i) + by * float(in.x) - (d == 2 && i == 4 ? 1.0f : 0.0f), v = CellV(j) + by * float(in.y);
                m_Site.plan.walkTargets.push_back(f.P(u, v, 0.0f));
            }
        for (const glm::vec3 t : {glm::vec3(49.25f, -20.75f, 0.0f), glm::vec3(kRoom1U, kRoom1V, 0.0f), glm::vec3(67.0f, kRoom2V, 0.0f), glm::vec3(71.75f, kRoom2V, 0.0f),
                                  glm::vec3(kAnteU, kRoom3V, 0.0f), glm::vec3(66.0f, kRoom3V, 0.0f), glm::vec3(75.0f, kRoom3V, 0.0f), glm::vec3(84.0f, kRoom3V, 0.0f),
                                  glm::vec3(84.0f, 10.25f, kLodeUp)})
            m_Site.plan.walkTargets.push_back(f.P(t.x, t.y, t.z));
        for (const TowerBox& c : {f.Box(50.75f, -26.0f, 51.25f, -21.0f, 0.0f, 0.5f), f.Box(51.75f, -37.375f, 59.25f, -37.0f, 0.0f, kLow),
                                  f.Box(59.75f, -22.0f, 60.25f, -20.5f, 0.0f, kHigh), f.Box(77.75f, -27.0f, 78.375f, -20.0f, 0.0f, kHigh),
                                  f.Box(61.0f, -26.0f, 77.0f, -20.0f, kHigh + 0.5f, kHigh + 0.75f), f.Box(73.25f, kRoom3V + 2.0f, 73.75f, kRoom3V + 4.0f, 0.0f, kDoorHigh)})
            m_Site.plan.cores.push_back({c.min, c.max});
        const auto room = [&](const char* name, const TowerBox& box, glm::vec3 eye, glm::vec3 look) {
            FortRoom r;
            r.name = name;
            r.box = {box.min, box.max};
            r.eye = eye;
            r.look = look;
            r.floor = box.min.y;
            m_Site.plan.rooms.push_back(r);
        };
        const float narrow = CellV(plan.door2);
        room("maze-shaft", f.Box(42.75f, -27.25f, 50.25f, -19.75f, 0.0f, kDown + 3.0f), f.P(43.0f, -20.75f, kDown + 1.6f), f.P(50.0f, -20.5f, kDown - 2.0f));
        room("maze-drift", f.Box(42.75f, -18.25f, 59.25f, -6.25f, 0.0f, kHigh), f.P(CellU(1), -18.0f, 1.6f), f.P(CellU(1), -8.0f, 1.2f));
        room("maze-pair", f.Box(51.75f, -27.25f, 59.25f, -19.75f, 0.0f, kHigh), f.P(in1, -19.875f, 1.6f), f.P(out1, -27.25f, 1.2f));
        room("maze-warren", f.Box(42.75f, -36.25f, 63.75f, -28.75f, 0.0f, kLow), f.P(56.5f, narrow, 1.6f), f.P(63.0f, narrow, 1.2f));
        room("maze-thicket", f.Box(65.25f, -36.25f, 72.75f, -28.75f, 0.0f, kHigh), f.P(65.0f, in2, 1.6f), f.P(70.0f, kRoom2V, 1.1f));
        room("maze-ledger", f.Box(60.75f, -27.25f, 77.25f, -19.75f, 0.0f, kHigh), f.P(CellU(7), -31.0f, 1.6f), f.P(CellU(7), -24.0f, 1.4f));
        room("maze-three", f.Box(64.0f, kRoom3V - 5.0f, 73.0f, kRoom3V + 5.0f, 0.0f, kHigh), f.P(64.25f, kRoom3V, 1.6f), f.P(73.0f, kRoom3V, 1.1f));
        room("maze-vault", f.Box(74.0f, kRoom3V - 1.75f, 77.0f, kRoom3V + 1.75f, 0.0f, 3.0f), f.P(74.25f, kRoom3V + 0.5f, 1.6f), f.P(76.5f, kRoom3V - 1.0f, 1.2f));
        room("maze-exit", f.Box(79.0f, 9.0f, 85.0f, 11.0f, kLodeUp, kLodeUp + 2.75f), f.P(76.5f, 7.5f, kLodeUp + 1.7f), f.P(82.0f, 10.25f, kLodeUp + 1.2f));
        m_Site.at = middle;
    }

    /// The shaft from the smelter: a square stair round a pillar, 5 sides of 9 steps, a landing at each corner.
    void Builder::MineMazeShaft(float M, float dig, bool underMine) {
        const uint8_t dark = Or(m.stoneDark, m.stone), granite = Or(m.granite, m.stone);
        constexpr float u0 = 42.75f, u1 = 50.25f, v0 = -27.25f, v1 = -19.75f, w = 2.0f, tread = 0.375f;
        Box(u0, v0, u1, v1, M, dig + 3.0f, 0);
        Pillar(u0 + w, v0 + w, u1 - w, v1 - w, M - 0.5f, dig + 3.5f, dark);
        // The hole in the smelter's wall, with what fell out of it.
        Box(40.75f, v1 - w, u0, v1, dig - 1.0f, dig, m.stone);
        Box(40.75f, v1 - w, u0, v1, dig, dig + 2.75f, 0);
        if (underMine) {   // in the smelter's hall
            Box(40.875f, v1 - w - 0.75f, 41.5f, v1 - w - 0.25f, dig, dig + 0.5f, granite);
            Box(40.625f, v1 + 0.25f, 41.125f, v1 + 0.625f, dig, dig + 0.375f, granite);
        }
        float y = dig;
        const auto slab = [&](float a0, float b0, float a1, float b1) { Box(a0, b0, a1, b1, std::max(y - 1.0f, M - 0.5f), y, dark); };
        const auto landing = [&](float a, float b) { slab(a, b, a + w, b + w); };
        const auto flight = [&](bool alongU, float from, float dir, float side) {
            for (int k = 0; k < 9; ++k) {
                y -= 0.25f;
                const float a = from + dir * tread * float(k), b = k == 8 ? from + dir * 3.5f : a + dir * tread;
                if (alongU) slab(std::min(a, b), side, std::max(a, b), side + w);
                else slab(side, std::min(a, b), side + w, std::max(a, b));
            }
        };
        landing(u0, v1 - w);
        flight(true, u0 + w, 1.0f, v1 - w);
        landing(u1 - w, v1 - w);
        flight(false, v1 - w, -1.0f, u1 - w);
        landing(u1 - w, v0);
        flight(true, u1 - w, -1.0f, v0);
        landing(u0, v0);
        flight(false, v0 + w, 1.0f, u0);
        landing(u0, v1 - w);
        flight(true, u0 + w, 1.0f, v1 - w);
        // The Ledgerwards' tally on the pillar at the shaft's foot.
        Letters("|||", u1 - w, v1 - w - 0.75f, {0.0f, -1.0f}, M + 2.0f, Or(m.barkPale, m.stone), vs);
        Note("maze_shaft", u0 + 1.0f, v1 - 0.375f, dig + 1.5f);
        const auto lamp = [&](float u, float v, float floor) {
            Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, floor + 2.25f, floor + 2.5f, Or(m.torch, m.iron));
            Light(u, v, floor + 2.125f, glm::vec3(1.0f, 0.62f, 0.32f), kLampPower, kLampRadius);
        };
        lamp(u0 + 0.125f, v1 - w - 0.125f, dig);
        lamp(u1 - 0.125f, v0 + 0.125f, dig - 4.5f);
        lamp(u0 + 0.125f, v1 - 0.125f, dig - 9.0f);
    }

    /// The way out behind the vault: a passage, 29 steps along +v and a doorway beside the crystal of the Mother Lode.
    void Builder::MineMazeWayOut(float M, float L) {
        constexpr float u0 = 83.0f, u1 = 85.0f, foot = -5.0f, tread = 0.5f;
        const int steps = int(std::lround((L - M) / 0.25f));
        Box(78.0f, kRoom3V - 1.0f, u1, kRoom3V + 1.0f, M, M + 2.75f, 0);
        Box(u0, kRoom3V - 1.0f, u1, foot, M, M + 2.75f, 0);
        for (int k = 0; k < steps; ++k) {
            const float a = foot + tread * float(k), y = M + 0.25f * float(k + 1);
            Box(u0, a, u1, a + tread, y - 0.75f, y, m.stone);
            Box(u0, a, u1, a + tread, y, y + 2.75f, 0);
        }
        const float head = foot + tread * float(steps);
        Box(u0, head, u1, 11.0f, L - 0.75f, L, m.stone);
        Box(u0, head, u1, 11.0f, L, L + 2.75f, 0);
        Box(79.0f, 9.0f, u0, 11.0f, L - 0.5f, L, m.stone);
        Box(79.0f, 9.0f, u0, 11.0f, L, L + 2.75f, 0);
        Box(u1 - 0.25f, kRoom3V - 0.125f, u1, kRoom3V + 0.125f, M + 2.0f, M + 2.25f, Or(m.torch, m.iron));
        Light(u1 - 0.375f, kRoom3V, M + 1.875f, glm::vec3(1.0f, 0.62f, 0.32f), kLampPower, kLampRadius);
        Note("maze_exit", 80.5f, 10.0f, L + 1.5f);
    }

    /// What stands in the districts: timber and lamps in the miners' drifts, bones and a totem in the warren, inlaid lines and
    /// a crystal column in the Ledger's drifts, a vein of crystal at each choice of way, and something in every dead end.
    void Builder::MineMazeDress(float M, const MineMazePlan& plan) {
        const uint8_t dark = Or(m.stoneDark, m.stone), bone = Or(m.barkPale, m.stone), straw = Or(m.thatch, m.planks);
        const uint8_t crystal = Or(m.crystal, m.torch), granite = Or(m.granite, m.stone), inlay = Or(m.bedrock, dark);
        // The crystal: in the wall beside the open side that leads on, where a cell has 3 ways or more.
        // The shaft, the locks and the antechamber open into a district too.
        for (size_t k = 0; k < plan.way.size(); ++k) {
            const glm::ivec2 c = plan.way[k];
            const bool first = k == 0 || glm::abs(plan.way[k - 1] - c).x + glm::abs(plan.way[k - 1] - c).y != 1;
            const bool last = k + 1 == plan.way.size() || glm::abs(plan.way[k + 1] - c).x + glm::abs(plan.way[k + 1] - c).y != 1;
            glm::ivec2 in(0);
            if (last || Ways(plan, c, in) + (first ? 1 : 0) < 3) continue;   // a lit doorway needs no sign; no choice needs none
            const glm::ivec2 step = plan.way[k + 1] - c;
            const float u = CellU(c.x) + 2.25f * float(step.x), v = CellV(c.y) + 2.25f * float(step.y);
            // A way between 2 cells has the width of its lower cell; in the warren the cells at i = 3 are wider.
            const int owner = step.x < 0 ? c.x - 1 : c.x;
            const float half = DistrictOf(c) != 2 ? 1.5f : owner == 3 ? 1.25f : 1.125f;
            if (step.x != 0) Box(u - 0.5f, v + half, u + 0.5f, v + half + 0.25f, M + 1.0f, M + 1.5f, crystal);
            else Box(u + half, v - 0.5f, u + half + 0.25f, v + 0.5f, M + 1.0f, M + 1.5f, crystal);
        }
        bool cart = false;
        int treasures = 0;
        for (int j = 0; j < kJ; ++j)
            for (int i = 0; i < kI; ++i) {
                const int d = DistrictOf({i, j});
                const float u = CellU(i), v = CellV(j);
                if (d == 1 && plan.Open({i, j}, {i, j + 1})) TimberSet({u, v + 2.25f}, {0.0f, 1.0f}, 1.5f, M, 3.375f);
                if (d == 3 && j >= 2) {
                    Box(u - 1.5f, v - 0.125f, u + 1.5f, v + 0.125f, M - 0.25f, M, inlay);
                    Box(u - 0.125f, v - 1.5f, u + 0.125f, v + 1.5f, M - 0.25f, M, inlay);
                }
                glm::ivec2 in(0);
                if (d == 0 || Ways(plan, {i, j}, in) != 1 || std::find(plan.way.begin(), plan.way.end(), glm::ivec2(i, j)) != plan.way.end()) continue;
                // The back of a dead end, away from its way in.
                const float bu = u - 0.875f * float(in.x), bv = v - 0.875f * float(in.y);
                if (d == 1 && !cart) {
                    cart = true;   // the cart that never came back
                    const glm::vec2 way(float(in.x), float(in.y));
                    TrackRun(glm::vec2(u, v) - way * 1.5f, glm::vec2(u, v) + way * 2.0f, M, M);
                    OreCart(bu, bv, M, in.x != 0, Or(m.gold, dark));
                    LampPost(u + (in.x != 0 ? 0.0f : 1.25f), v + (in.x != 0 ? 1.25f : 0.0f), M);
                } else if (d == 1) {
                    Crate(bu - 0.375f, bv - 0.375f, M);
                    Box(bu - 0.25f, bv - 0.125f, bu + 0.25f, bv + 0.125f, M + 0.75f, M + 0.875f, m.iron);
                } else if (d == 2) {
                    Box(bu - 0.5f, bv - 0.5f, bu + 0.5f, bv + 0.5f, M, M + 0.25f, straw);
                    Box(bu - 0.125f, bv - 0.125f, bu + 0.25f, bv + 0.25f, M + 0.25f, M + 0.5f, bone);
                } else if (j >= 2) {
                    Box(bu - 0.5f, bv - 0.5f, bu + 0.5f, bv + 0.5f, M, M + 0.75f, granite);
                    Box(bu - 0.25f, bv - 0.25f, bu + 0.25f, bv + 0.25f, M + 0.75f, M + 1.0f, ++treasures % 2 == 1 ? m.gold : crystal);
                }
            }
        if (!cart) LampPost(CellU(0) - 1.25f, CellV(6) + 1.25f, M);
        // The warren: the log's beam with bones before it, and the totem in the cell beside its way out.
        const float narrow = CellV(plan.door2), totem = CellV(1 - plan.door2);
        Box(59.875f, narrow - 1.25f, 60.125f, narrow + 1.25f, M + kLogPivotUp, M + kLogPivotUp + 0.25f, m.wood);
        Box(57.0f, narrow - 1.5f, 57.375f, narrow - 1.125f, M, M + 0.25f, bone);
        Note("maze_warren", 58.0f, narrow - 1.125f, M + 1.5f);
        Box(62.0f, totem + 0.75f, 62.5f, totem + 1.25f, M, M + 2.0f, m.wood);
        Box(61.75f, totem + 0.875f, 62.0f, totem + 1.125f, M + 1.25f, M + 1.625f, bone);
        Box(62.125f, totem + 0.875f, 62.375f, totem + 1.125f, M + 2.0f, M + 2.25f, Or(m.torch, m.iron));
        Light(61.75f, totem + 0.75f, M + 2.25f, glm::vec3(1.0f, 0.6f, 0.3f), 3.5f, 8.0f);
        // The Ledger's drifts: the blades' beams, and the crystal column in the cell beside the way in.
        Box(CellU(7) - 1.5f, -28.25f, CellU(7) + 1.5f, -27.75f, M + kBladePivotUp, M + kHigh, m.iron);
        Box(kAnteU - 1.125f, -19.25f, kAnteU + 1.125f, -18.75f, M + kBladePivotUp, M + kHigh, m.iron);
        const float column = CellV(1 - plan.door3);
        Pillar(CellU(7) + 0.875f, column - 0.375f, CellU(7) + 1.625f, column + 0.375f, M, M + kHigh + 0.25f, crystal);
        Light(CellU(7) + 0.5f, column, M + 2.0f, glm::vec3(0.5f, 0.78f, 1.0f), 6.0f, 9.0f);
        // The lamps of the three locks.
        const auto lamp = [&](float u, float v, glm::vec2 in) {
            Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, M + 2.75f, M + 3.0f, Or(m.torch, m.iron));
            Light(u + 0.25f * in.x, v + 0.25f * in.y, M + 2.875f, glm::vec3(1.0f, 0.72f, 0.42f), kLampPower, kLampRadius);
        };
        lamp(kRoom1U, -19.875f, {0.0f, -1.0f});
        lamp(65.375f, kRoom2V, {1.0f, 0.0f});
        lamp(72.625f, CellV(1 - plan.door3), {-1.0f, 0.0f});
        lamp(64.125f, kRoom3V, {1.0f, 0.0f});
        Letters("|||", 63.0f, -16.0f, {0.0f, 1.0f}, M + 2.0f, bone, vs);
    }
}
