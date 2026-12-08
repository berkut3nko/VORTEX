// The defenders' siege compass (castle-siege.md "Siege compass (defenders)", [castle-7]): a breach opens when half its
// colliders are gone and closes when it is sealed, an operation at a gate marks it for 10 s, attackers in a ward are
// counted, respawns on a side are counted, a lost point stays until it is regained.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <chrono>
#include <cstdio>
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

// [castle-7] A wall bay: a hole of 1 m x 1 m through it is no breach, a hole of 1.5 m x 2 m is one, its mark names the
// caster whose operation opened it, and a seal clears it. The test reads at most 32 x 14 lines across the wall.
TEST(SiegeCompass, AWallBayIsABreachAt112LinesThroughForItsOpener) {
    Field f;
    ASSERT_TRUE(f.initialized);
    voxel::World& w = f.simulation.World();
    const uint8_t stone = f.simulation.WorldMaterialIds().stone;
    // The wall: x 4..8 m, z -0.5..0.5 m, 3 m high; the attackers are on +z.
    w.FillBox({32, kGroundVoxels, -4}, {64, kGroundVoxels + 24, 4}, stone);
    sim::SiegeCompassPlan p;
    sim::WallBay bay;
    bay.a = {4.0f, 0.0f};
    bay.along = {1.0f, 0.0f};
    bay.out = {0.0f, 1.0f};
    bay.length = 4.0f;
    bay.inner = 0.75f;
    bay.outer = 3.0f;
    bay.top = kGround + 3.0f;
    bay.box = {{4.0f, kGround - 1.0f, -0.75f}, {8.0f, kGround + 4.0f, 3.0f}};
    p.bays = {bay};
    sim::SiegeCompass c(p);
    std::vector<glm::vec3> none;
    EXPECT_EQ(sim::BayLinesThrough(w, f.simulation.Materials(), bay, kGround), 0u) << "the whole wall";

    w.FillBox({40, kGroundVoxels, -4}, {48, kGroundVoxels + 8, 4}, 0);
    c.OnOperation({5.0f, kGround, -0.5f}, {6.0f, kGround + 1.0f, 0.5f}, 10, 3);
    c.Step(w, f.simulation.Materials(), none, 10);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Breach), nullptr) << "64 lines through: no breach";

    w.FillBox({40, kGroundVoxels, -4}, {52, kGroundVoxels + 16, 4}, 0);
    c.OnOperation({5.0f, kGround, -0.5f}, {6.5f, kGround + 2.0f, 0.5f}, 20, 7);
    EXPECT_GE(sim::BayLinesThrough(w, f.simulation.Materials(), bay, kGround), sim::kBreachLines);
    c.Step(w, f.simulation.Materials(), none, 20);
    const sim::SiegeMarkView* breach = Find(c, sim::SiegeMarkKind::Breach);
    ASSERT_NE(breach, nullptr);
    EXPECT_EQ(breach->opener, 7u) << "the caster whose operation opened it";
    EXPECT_EQ(breach->place, 0u) << "breaches.size() + the bay's index";
    EXPECT_TRUE(breach->sticky);
    EXPECT_EQ(c.BayTests(), 2u);
    EXPECT_LE(c.BayVoxels(), 2u * 32u * 14u * 31u);
    // The cost of one test over an open bay (its lines read through, the worst case): logged, not judged (CI load varies).
    const auto t0 = std::chrono::steady_clock::now();
    uint64_t reads = 0;
    for (int i = 0; i < 20; ++i) sim::BayLinesThrough(w, f.simulation.Materials(), bay, kGround, &reads);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 20.0;
    std::printf("SiegeCompass: a bay test %.4f ms, %llu voxels read\n", ms, static_cast<unsigned long long>(reads / 20));

    // An operation away from the bay does not test it again.
    c.OnOperation({20.0f, kGround, 20.0f}, {21.0f, kGround + 1.0f, 21.0f}, 30, 7);
    c.Step(w, f.simulation.Materials(), none, 30);
    EXPECT_EQ(c.BayTests(), 2u);

    w.FillBox({40, kGroundVoxels, -4}, {52, kGroundVoxels + 16, 4}, stone);
    c.OnOperation({5.0f, kGround, -0.5f}, {6.5f, kGround + 2.0f, 0.5f}, 4000, 2);
    c.Step(w, f.simulation.Materials(), none, 4000);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Breach), nullptr) << "sealed";
}

// [castle-7] A gate's mechanism touched (a hit that took its voxels, an attacker's use of it or its lever) marks the gate
// for 10 s when the point lies within 2 m of its box; a touch farther away marks nothing; Made counts new marks only.
TEST(SiegeCompass, AGateMechanismTouchedMarksTheGateOnce) {
    Field f;
    ASSERT_TRUE(f.initialized);
    sim::SiegeCompass c(Plan());
    const voxel::World& w = f.simulation.World();
    c.OnGateTouch({0.0f, kGround + 1.0f, 12.0f}, 100);   // 3 m past the box
    c.Step(w, *w.Materials(), {}, 101);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Gate), nullptr);
    c.OnGateTouch({0.0f, kGround + 1.0f, 10.5f}, 102);   // the hinge column, 1.5 m out
    c.Step(w, *w.Materials(), {}, 103);
    const sim::SiegeMarkView* m = Find(c, sim::SiegeMarkKind::Gate);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(m->place, 0);
    EXPECT_TRUE(m->fresh);
    c.OnGateTouch({0.0f, kGround + 1.0f, 8.5f}, 200);    // again while it lives: a refresh, not a new mark
    c.Step(w, *w.Materials(), {}, 201);
    EXPECT_EQ(c.Made()[size_t(sim::SiegeMarkKind::Gate)], 1u);
    for (uint32_t t = 202; t <= 802; ++t) c.Step(w, *w.Materials(), {}, t);
    EXPECT_EQ(Find(c, sim::SiegeMarkKind::Gate), nullptr) << "gone 10 s after the last touch";
}
