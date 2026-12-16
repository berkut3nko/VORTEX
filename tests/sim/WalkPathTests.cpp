// The siege bots' walk path (castle-siege.md "Bots", sim::FindWalkPath): A* over standing places on the voxels, round a
// wall through its gap, up a step only within the climb, and never through a WalkBlock (a closed gate).

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <span>
#include <vector>

import vortex.core;
import vortex.voxel;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVoxel = 0.125f;
    constexpr int kGroundVoxels = 96;   // flat ground: top at y = 12 m
    constexpr float kGround = kGroundVoxels * kVoxel;

    sim::SimulationConfig FieldConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVoxel;
        config.world.windowSize = {12, 6, 12};
        config.physics.maxBodies = 64;
        config.physics.maxBodyPairs = 128;
        config.physics.maxContactConstraints = 128;
        config.physics.threads = 1;
        return config;
    }

    struct Field {
        Field() : simulation(FieldConfig()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone));
            if (initialized) simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
        }
        sim::Simulation simulation;
        bool initialized = false;
        uint8_t Stone() { return simulation.WorldMaterialIds().stone; }
    };

    /// A wall along z at x = 4 m (0.5 m thick, 3 m high) from z = -16 m to 16 m, with a 1 m gap at z = `gap` m (none if
    /// `gap` is out of range).
    void Wall(Field& f, float gap) {
        voxel::World& w = f.simulation.World();
        const int x = 32, y = kGroundVoxels;
        for (int z = -128; z < 128; ++z) {
            const float zm = (static_cast<float>(z) + 0.5f) * kVoxel;
            if (zm > gap - 0.5f && zm < gap + 0.5f) continue;
            w.FillBox({x, y, z}, {x + 4, y + 24, z + 1}, f.Stone());
        }
    }
}

TEST(WalkPath, AWallIsPassedThroughItsGapOnly) {
    Field f;
    ASSERT_TRUE(f.initialized);
    Wall(f, 8.0f);
    const glm::vec3 from(0.0f, kGround, 0.0f), to(8.0f, kGround, 0.0f);
    const sim::WalkPath p = sim::FindWalkPath(f.simulation.World(), f.simulation.Materials(), from, to);
    ASSERT_TRUE(p.found);
    bool throughGap = false;
    for (const glm::vec3& q : p.points)
        if (q.x > 3.9f && q.x < 4.6f) throughGap = throughGap || std::abs(q.z - 8.0f) < 0.6f;
    EXPECT_TRUE(throughGap) << "the only way is the gap at z = 8 m";
    EXPECT_GT(p.length, 18.0f);   // 8 m out to the gap, 8 m back: longer than the 8 m straight line
    for (const glm::vec3& q : p.points) EXPECT_NEAR(q.y, kGround, 1e-3f);
}

TEST(WalkPath, NoGapNoPathAndABlockClosesTheGap) {
    Field f;
    ASSERT_TRUE(f.initialized);
    Wall(f, 8.0f);
    const glm::vec3 from(0.0f, kGround, 0.0f), to(8.0f, kGround, 0.0f);
    sim::WalkPathSettings s;
    s.boxMin = glm::ivec3(-120, 0, -120);
    s.boxMax = glm::ivec3(120, 200, 120);   // inside the wall's length: no way round its ends
    const sim::WalkBlock gate{{32, kGroundVoxels, 56}, {36, kGroundVoxels + 24, 72}};
    const sim::WalkPath p = sim::FindWalkPath(f.simulation.World(), f.simulation.Materials(), from, to, s, std::span(&gate, 1));
    EXPECT_FALSE(p.found);
    EXPECT_GT(p.expanded, 100u);
    EXPECT_TRUE(sim::FindWalkPath(f.simulation.World(), f.simulation.Materials(), from, to, s).found);
}

TEST(WalkPath, AStepWithinTheClimbIsTakenWithAJumpAndAHigherOneIsNot) {
    Field f;
    ASSERT_TRUE(f.initialized);
    voxel::World& w = f.simulation.World();
    // A 0.5 m platform (4 voxels: within the climb of 4) at x 2..6 m, and a 1 m one (8 voxels) at x -6..-2 m.
    w.FillBox({16, kGroundVoxels, -16}, {48, kGroundVoxels + 4, 16}, f.Stone());
    w.FillBox({-48, kGroundVoxels, -16}, {-16, kGroundVoxels + 8, 16}, f.Stone());
    sim::WalkPathSettings s;
    s.boxMin = glm::ivec3(-120, 0, -120);
    s.boxMax = glm::ivec3(120, 200, 120);
    const sim::WalkPath up = sim::FindWalkPath(w, f.simulation.Materials(), {0.0f, kGround, 0.0f}, {4.0f, kGround + 0.5f, 0.0f}, s);
    ASSERT_TRUE(up.found);
    EXPECT_NEAR(up.points.back().y, kGround + 0.5f, 1e-3f);
    uint32_t jumps = 0;
    for (const uint8_t j : up.jumps) jumps += j;
    EXPECT_EQ(jumps, 1u);
    EXPECT_FALSE(sim::FindWalkPath(w, f.simulation.Materials(), {0.0f, kGround, 0.0f}, {-4.0f, kGround + 1.0f, 0.0f}, s).found);
    // Down from the high one is a drop: allowed.
    EXPECT_TRUE(sim::FindWalkPath(w, f.simulation.Materials(), {-4.0f, kGround + 1.0f, 0.0f}, {0.0f, kGround, 0.0f}, s).found);
}

TEST(WalkPath, ADropNeverPassesThroughTheGroundIntoATunnel) {
    Field f;
    ASSERT_TRUE(f.initialized);
    voxel::World& w = f.simulation.World();
    // A tunnel 3 m under the ground, and posts 0.25 m apart over it: no place stands between them.
    w.FillBox({16, kGroundVoxels - 40, -8}, {64, kGroundVoxels - 22, 8}, 0);
    for (int x = 24; x < 64; x += 2)
        for (int z = -16; z < 16; z += 2) w.FillBox({x, kGroundVoxels, z}, {x + 1, kGroundVoxels + 8, z + 1}, f.Stone());
    const glm::vec3 from(0.0f, kGround, 0.0f), to(6.0f, kGround - 5.0f, 0.0f);
    sim::WalkPathSettings s;
    s.boxMin = glm::ivec3(-40, 0, -40);
    s.boxMax = glm::ivec3(80, 200, 40);
    EXPECT_FALSE(sim::FindWalkPath(w, f.simulation.Materials(), from, to, s).found);
    // Its own shaft leads down: 2 drops of at most 5 m.
    w.FillBox({16, kGroundVoxels - 40, -8}, {24, kGroundVoxels, 8}, 0);
    EXPECT_TRUE(sim::FindWalkPath(w, f.simulation.Materials(), from, to, s).found);
}
