// The defenders' siege compass (castle-siege.md "Siege compass (defenders)", [castle-7]): a breach opens when half its
// colliders are gone and closes when it is sealed, an operation at a gate marks it for 10 s, attackers in a ward are
// counted, respawns on a side are counted, a lost point stays until it is regained.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <vector>

import vortex.voxel;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVoxel = 0.125f;
    constexpr int kGroundVoxels = 96;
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
    };

    sim::SiegeCompassPlan Plan() {
        sim::SiegeCompassPlan p;
        p.breaches = {{{4.0f, kGround, -1.0f}, {5.0f, kGround + 2.0f, 1.0f}}};
        p.gates = {{{-1.0f, kGround, 8.0f}, {1.0f, kGround + 3.0f, 9.0f}}};
        p.wards = {{{-10.0f, kGround - 1.0f, -10.0f}, {0.0f, kGround + 5.0f, 0.0f}}};
        p.plug = {{20.0f, kGround, 20.0f}, {21.0f, kGround + 2.0f, 21.0f}};
        p.mine = {{30.0f, kGround - 3.0f, 30.0f}, {31.0f, kGround, 31.0f}};
        return p;
    }

    const sim::SiegeMarkView* Find(const sim::SiegeCompass& c, sim::SiegeMarkKind kind) {
        for (const sim::SiegeMarkView& m : c.Marks())
            if (m.kind == kind) return &m;
        return nullptr;
    }
}

TEST(SiegeCompass, ABreachOpensAtHalfItsCollidersAndASealClearsIt) {
    Field f;
    ASSERT_TRUE(f.initialized);
    voxel::World& w = f.simulation.World();
    const uint8_t stone = f.simulation.WorldMaterialIds().stone;
    // The wall: the breach's box full of stone.
    w.FillBox({32, kGroundVoxels, -8}, {40, kGroundVoxels + 16, 8}, stone);
    sim::SiegeCompass c(Plan());
    std::vector<glm::vec3> none;
    EXPECT_TRUE(c.Step(w, f.simulation.Materials(), none, 1).empty()) << "the first reading counts the wall whole";
    // A hole through a third of it: no breach yet; through all of it: a breach, sticky.
    w.FillBox({32, kGroundVoxels, -8}, {40, kGroundVoxels + 5, 8}, 0);
    c.OnOperation({4.0f, kGround, -1.0f}, {5.0f, kGround + 1.0f, 1.0f}, 2);
    c.Step(w, f.simulation.Materials(), none, 2);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Breach), nullptr);
    w.FillBox({32, kGroundVoxels, -8}, {40, kGroundVoxels + 16, 8}, 0);
    c.OnOperation({4.0f, kGround, -1.0f}, {5.0f, kGround + 2.0f, 1.0f}, 3);
    EXPECT_FALSE(c.Step(w, f.simulation.Materials(), none, 3).empty());
    const sim::SiegeMarkView* breach = Find(c, sim::SiegeMarkKind::Breach);
    ASSERT_NE(breach, nullptr);
    EXPECT_TRUE(breach->sticky);
    EXPECT_TRUE(breach->fresh);
    EXPECT_NEAR(breach->at.x, 4.5f, 1e-4f);
    // Sealed (a Barricade Wave's knit would do): the mark goes.
    w.FillBox({32, kGroundVoxels, -8}, {40, kGroundVoxels + 16, 8}, stone);
    c.OnOperation({4.0f, kGround, -1.0f}, {5.0f, kGround + 2.0f, 1.0f}, 4000);
    c.Step(w, f.simulation.Materials(), none, 4000);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Breach), nullptr);
}

TEST(SiegeCompass, GatesWardsSpawnsAndPointsMarkForTheirTimes) {
    Field f;
    ASSERT_TRUE(f.initialized);
    const voxel::World& w = f.simulation.World();
    sim::SiegeCompass c(Plan());
    std::vector<glm::vec3> attackers = {{-5.0f, kGround, -5.0f}, {-3.0f, kGround, -7.0f}};
    c.OnOperation({0.0f, kGround, 8.5f}, {0.5f, kGround + 1.0f, 8.6f}, 30);
    c.OnAttackerSpawn(2, {60.0f, kGround, 0.0f}, 30);
    c.OnAttackerSpawn(2, {60.0f, kGround, 0.0f}, 31);
    c.OnPoint(1, {10.0f, kGround, 10.0f}, true, 31);
    c.Step(w, f.simulation.Materials(), attackers, 60);
    ASSERT_NE(Find(c, sim::SiegeMarkKind::Gate), nullptr);
    const sim::SiegeMarkView* ward = Find(c, sim::SiegeMarkKind::Ward);
    ASSERT_NE(ward, nullptr);
    EXPECT_EQ(ward->count, 2u);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Spawn)->count, 2u);
    ASSERT_NE(Find(c, sim::SiegeMarkKind::PointLost), nullptr);
    // 10 s on: the gate's mark is gone (its 10 s), the spawns' too (15 s from 31 is tick 931), the ward's 5 s after the
    // attackers left; the lost point stays until it is regained.
    attackers.clear();
    for (uint32_t t = 61; t <= 1000; ++t) c.Step(w, f.simulation.Materials(), attackers, t);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Gate), nullptr);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Spawn), nullptr);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Ward), nullptr);
    ASSERT_NE(Find(c, sim::SiegeMarkKind::PointLost), nullptr);
    c.OnPoint(1, {10.0f, kGround, 10.0f}, false, 1001);
    c.Step(w, f.simulation.Materials(), attackers, 1001);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::PointLost), nullptr);
}
