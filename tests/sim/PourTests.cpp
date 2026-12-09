// Molten Pour's pour grid alone (docs/design/magic.md "Molten Pour's pour (decided 2026-12-08)"): the metal runs
// further and thinner down a slope than on flat ground, fills a dip on its way, keeps its volume, mirrors with the
// ground, and its thin edges freeze before its thick core.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVs = 0.125f;
    constexpr int G = 96;   // flat ground: voxels y < 96

    sim::SimulationConfig PourConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVs;
        config.world.windowSize = {8, 6, 8};
        config.physics.maxBodies = 64;
        config.physics.maxBodyPairs = 128;
        config.physics.maxContactConstraints = 128;
        config.physics.threads = 1;
        return config;
    }

    struct PourYard {
        PourYard() : simulation(PourConfig()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            stone = ids.stone;
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(G, ids.grass, ids.stone));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, G * 0.125, 0.0));
        }

        /// An incline through the source column: the ground falls one voxel every `run` columns toward +x.
        void Slope(int run) {
            for (int x = -64; x < 64; ++x) {
                const int top = G - (x >= 0 ? x / run : -((-x + run - 1) / run));
                if (top < G) simulation.World().FillBox({x, top, -64}, {x + 1, G, 64}, 0);
                if (top > G) simulation.World().FillBox({x, G, -64}, {x + 1, top, 64}, stone);
            }
        }

        sim::PourResult Run(sim::PourParams p = {}) {
            if (p.sources.empty()) p.sources = {glm::ivec3(0, G, 0)};
            sim::VoxelCache cache(simulation.World(), sim::WindowWalls(simulation.World()));
            return sim::RunPourGrid(cache, p);
        }

        sim::Simulation simulation;
        uint8_t stone = 0;
        bool initialized = false;
    };

    struct Shape {
        int reachPlusX = 0, reachMinusX = 0, maxThick = 0, columns = 0;
        int upperThick = 0;   ///< the thickest column between the source and half the downhill reach (the run)
    };
    Shape ShapeOf(const sim::PourResult& r) {
        Shape s;
        std::map<std::pair<int, int>, int> thick;
        for (const sim::PourCell& c : r.cells) {
            ++thick[{c.cell.x, c.cell.z}];
            s.reachPlusX = std::max(s.reachPlusX, c.cell.x);
            s.reachMinusX = std::max(s.reachMinusX, -c.cell.x);
        }
        for (const auto& [col, n] : thick) s.maxThick = std::max(s.maxThick, n);
        s.columns = static_cast<int>(thick.size());
        for (const auto& [col, n] : thick)
            if (col.first >= 0 && col.first <= s.reachPlusX / 2) s.upperThick = std::max(s.upperThick, n);
        return s;
    }
}

// Every q poured is in a column or counted lost, and the voxels follow the q kept (one rounding per column).
TEST(Pour, TheVolumeIsKept) {
    PourYard yard;
    ASSERT_TRUE(yard.initialized);
    const sim::PourParams p;
    const sim::PourResult r = yard.Run(p);
    EXPECT_EQ(r.pouredQ, uint64_t{p.volume} * 16u);
    EXPECT_EQ(r.keptQ + r.lostQ, r.pouredQ);
    EXPECT_EQ(r.lostQ, 0u) << "flat ground keeps it all inside the grid";
    const int64_t voxels = static_cast<int64_t>(r.cells.size()), kept = static_cast<int64_t>(r.keptQ / 16u);
    EXPECT_LE(std::abs(voxels - kept), static_cast<int64_t>(r.wetColumns)) << voxels << " voxels for " << kept;
    for (const sim::PourCell& c : r.cells) EXPECT_GE(c.cell.y, G) << "on the ground, never in it";
    // The same voxels and params give the same result.
    const sim::PourResult again = yard.Run(p);
    ASSERT_EQ(again.cells.size(), r.cells.size());
    for (size_t i = 0; i < r.cells.size(); ++i) {
        EXPECT_EQ(again.cells[i].cell, r.cells[i].cell);
        EXPECT_EQ(again.cells[i].arriveStep, r.cells[i].arriveStep);
        EXPECT_EQ(again.cells[i].frozenStep, r.cells[i].frozenStep);
    }
    EXPECT_EQ(again.visits, r.visits);
}

// Down a slope the metal runs further and thinner than on flat ground, and stays on the downhill side.
TEST(Pour, ASlopeRunsFurtherAndThinnerThanFlatGround) {
    PourYard flatYard, slopeYard;
    ASSERT_TRUE(flatYard.initialized && slopeYard.initialized);
    slopeYard.Slope(3);
    const Shape flat = ShapeOf(flatYard.Run()), slope = ShapeOf(slopeYard.Run());
    std::printf("pour: flat reach %d voxels, thickest %d; slope reach %d downhill, %d uphill, thickest %d (%d on its upper half)\n",
                flat.reachPlusX, flat.maxThick, slope.reachPlusX, slope.reachMinusX, slope.maxThick, slope.upperThick);
    EXPECT_GE(flat.maxThick, 3) << "a thick puddle on flat ground";
    EXPECT_GT(slope.reachPlusX, flat.reachPlusX + 8) << "further downhill";
    // Thin where it runs; the cooled tail of the pour gathers in a thicker toe where the tongue stops.
    EXPECT_LT(slope.upperThick, flat.maxThick) << "thinner where it runs down the slope";
    EXPECT_LT(slope.reachMinusX, slope.reachPlusX / 4) << "little runs uphill";
    EXPECT_NEAR(flat.reachPlusX, flat.reachMinusX, 1) << "flat ground spreads evenly";
}

// A dip in the way fills before the metal runs past it.
TEST(Pour, ADipFillsOnTheWay) {
    PourYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.Slope(3);
    // A dip 1 m wide, 0.25 m deep, 1.5 m down the slope.
    for (int x = 12; x < 20; ++x) yard.simulation.World().FillBox({x, G - x / 3 - 2, -4}, {x + 1, G - x / 3, 4}, 0);
    const sim::PourResult r = yard.Run();
    // The dip fills to its top (both rows) along the middle of the tongue, and across most of its width; only the
    // tongue's thin fringe leaves a film on its floor.
    std::map<std::pair<int, int>, int> dipRows;
    uint32_t dipArrive = 0, pastArrive = 0xFFFFFFFFu;
    for (const sim::PourCell& c : r.cells) {
        if (c.cell.x >= 12 && c.cell.x < 20 && c.cell.z >= -4 && c.cell.z < 4 && c.cell.y < G - c.cell.x / 3) {
            ++dipRows[{c.cell.x, c.cell.z}];
            dipArrive = std::max(dipArrive, c.arriveStep);
        }
        if (c.cell.x >= 24) pastArrive = std::min(pastArrive, c.arriveStep);
    }
    int full = 0;
    for (const auto& [xz, rows] : dipRows) full += rows == 2 ? 1 : 0;
    int middle = 0;
    for (int x = 12; x < 20; ++x)
        for (int z = -1; z <= 0; ++z) middle += dipRows[std::make_pair(x, z)] == 2 ? 1 : 0;
    std::printf("pour: %d of 64 dip columns full, %d of the 16 in its middle\n", full, middle);
    EXPECT_GE(middle, 12) << "the middle of the dip fills";
    EXPECT_GE(full, 32) << "the metal fills most of the dip";
    EXPECT_LT(dipArrive, r.cells.empty() ? 0u : 96u);
    EXPECT_NE(pastArrive, 0xFFFFFFFFu) << "and the metal runs on past it";
}

// The grid mirrors with the ground: an obstacle on one side, or the same one mirrored, gives mirrored cells.
TEST(Pour, TheGridIsTheSameMirrored) {
    PourYard a, b;
    ASSERT_TRUE(a.initialized && b.initialized);
    a.simulation.World().FillBox({6, G, -2}, {10, G + 8, 6}, a.stone);
    b.simulation.World().FillBox({-9, G, -2}, {-5, G + 8, 6}, b.stone);
    const sim::PourResult ra = a.Run(), rb = b.Run();
    ASSERT_EQ(ra.cells.size(), rb.cells.size());
    std::vector<std::tuple<int, int, int, uint32_t, uint32_t>> ma, mb;
    for (const sim::PourCell& c : ra.cells) ma.emplace_back(-c.cell.x, c.cell.y, c.cell.z, c.arriveStep, c.frozenStep);
    for (const sim::PourCell& c : rb.cells) mb.emplace_back(c.cell.x, c.cell.y, c.cell.z, c.arriveStep, c.frozenStep);
    std::sort(ma.begin(), ma.end());
    std::sort(mb.begin(), mb.end());
    EXPECT_EQ(ma, mb);
}

// The thin edge freezes first (the crust); the thick middle stays molten longest.
TEST(Pour, TheEdgesFreezeBeforeTheCore) {
    PourYard yard;
    ASSERT_TRUE(yard.initialized);
    const sim::PourParams p;
    const sim::PourResult r = yard.Run(p);
    std::map<std::pair<int, int>, std::pair<int, uint32_t>> columns;   // thickness, the freeze step (steps: core)
    for (const sim::PourCell& c : r.cells) {
        auto& col = columns[{c.cell.x, c.cell.z}];
        ++col.first;
        col.second = c.core ? p.steps : c.frozenStep;
    }
    uint32_t edge = p.steps, middle = 0;
    for (const auto& [xz, col] : columns) {
        if (col.first == 1) edge = std::min(edge, col.second);
        if (xz == std::make_pair(0, 0)) middle = col.second;
    }
    std::printf("pour: the edge froze at step %u, the middle at %u (of %u)\n", edge, middle, p.steps);
    EXPECT_LT(edge, p.steps / 2) << "an early crust";
    EXPECT_GT(middle, edge + 16) << "the middle much later";
}
