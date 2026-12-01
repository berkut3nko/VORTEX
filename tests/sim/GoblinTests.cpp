// engine/docs/design/characters.md "Goblins" ([chr-3]): the goblins' sight, chase, swing, flight, death, corpse and respawn
// on flat ground, kinematic on the voxels. GPU-free and network-free: what the session server and the offline game step.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <memory>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVoxel = 0.125f;
    constexpr int kGroundVoxels = 96;   // flat ground: top at y = 12 m
    constexpr float kGround = kGroundVoxels * kVoxel;

    sim::SimulationConfig CaveConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVoxel;
        config.world.windowSize = {12, 6, 12};
        config.physics.maxBodies = 256;
        config.physics.maxBodyPairs = 512;
        config.physics.maxContactConstraints = 512;
        config.physics.threads = 1;
        return config;
    }

    struct Cave {
        Cave() : simulation(CaveConfig()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone));
            if (initialized) simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
        }
        sim::Simulation simulation;
        bool initialized = false;
    };

    sim::GoblinSet OneGoblin(glm::vec3 home, const sim::GoblinRules& rules = {}) {
        const voxel::GoblinHome h{home, false};
        return sim::MakeGoblins(std::span<const voxel::GoblinHome>(&h, 1), home, rules);
    }
}

TEST(GoblinBrain, ItSeesAPlayerChasesItOnTheFloorAndSwingsOncePerAttackTime) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    const voxel::World& world = cave.simulation.World();
    sim::GoblinSet set = OneGoblin({0.0f, kGround, 0.0f});
    const sim::GoblinTarget player{1, {8.0f, kGround, 0.0f}, true};
    std::vector<sim::GoblinHit> hits;
    uint32_t tick = 1;
    for (; tick < 400; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits);
    const sim::Goblin& g = set.goblins[0];
    EXPECT_EQ(g.state, sim::GoblinState::Attack);
    EXPECT_NEAR(g.feet.y, kGround, 1e-4f);
    EXPECT_LT(glm::length(player.feet - g.feet), 1.4f);
    ASSERT_FALSE(hits.empty());
    EXPECT_EQ(hits.front().player, 1);
    EXPECT_EQ(hits.front().amount, 6);
    // 7 m at 2.6 m/s is about 160 ticks; the rest swings every 60 ticks.
    EXPECT_GE(hits.size(), 3u);
    EXPECT_LE(hits.size(), 6u);
    EXPECT_GT(set.sightChecks, 0u);
    EXPECT_LE(set.sightChecks, 40u);   // one ray every 10 ticks
}

TEST(GoblinBrain, AWallHidesThePlayer) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    voxel::World& world = cave.simulation.World();
    const glm::ivec3 g = world.WorldToVoxel(glm::dvec3(3.0, kGround, -4.0));
    world.FillBox(g, g + glm::ivec3(2, 24, 64), cave.simulation.WorldMaterialIds().stone);
    sim::GoblinSet set = OneGoblin({0.0f, kGround, 0.0f});
    const sim::GoblinTarget player{1, {8.0f, kGround, 0.0f}, true};
    std::vector<sim::GoblinHit> hits;
    for (uint32_t tick = 1; tick < 200; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits);
    EXPECT_EQ(set.goblins[0].state, sim::GoblinState::Idle);
    EXPECT_TRUE(hits.empty());
}

TEST(GoblinBrain, AWoundedGoblinFleesThenDiesAndItsCorpseGoes) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    const voxel::World& world = cave.simulation.World();
    sim::GoblinRules rules;
    rules.corpseTicks = 30;
    sim::GoblinSet set = OneGoblin({0.0f, kGround, 0.0f}, rules);
    const sim::GoblinTarget player{2, {3.0f, kGround, 0.0f}, true};
    std::vector<sim::GoblinHit> hits;
    EXPECT_FALSE(sim::DamageGoblin(set, 1, 20, 2, 1, rules));
    EXPECT_EQ(set.goblins[0].state, sim::GoblinState::Chase);
    EXPECT_EQ(set.goblins[0].target, 2);
    EXPECT_FALSE(sim::DamageGoblin(set, 1, 20, 2, 2, rules));
    EXPECT_EQ(set.goblins[0].state, sim::GoblinState::Flee);
    for (uint32_t tick = 3; tick < 60; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits, rules);
    EXPECT_GT(glm::length(set.goblins[0].feet - player.feet), 3.5f);   // ran away
    EXPECT_TRUE(sim::DamageGoblin(set, 1, 50, 2, 60, rules));
    EXPECT_EQ(set.goblins[0].health, 0);
    EXPECT_EQ(sim::LivingGoblins(set), 0u);
    EXPECT_EQ(set.kills, 1u);
    EXPECT_FALSE(sim::DamageGoblin(set, 1, 5, 2, 61, rules));   // the dead take nothing
    for (uint32_t tick = 61; tick < 100; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits, rules);
    EXPECT_TRUE(set.goblins[0].gone);
}

TEST(GoblinBrain, TheDeadComeBackWhenNobodyIsNearForTheRespawnTime) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    const voxel::World& world = cave.simulation.World();
    sim::GoblinRules rules;
    rules.respawnTicks = 100;
    sim::GoblinSet set = OneGoblin({0.0f, kGround, 0.0f}, rules);
    ASSERT_TRUE(sim::DamageGoblin(set, 1, 100, 1, 1, rules));
    std::vector<sim::GoblinHit> hits;
    const sim::GoblinTarget near{1, {5.0f, kGround, 0.0f}, true};
    for (uint32_t tick = 2; tick < 300; ++tick) sim::StepGoblins(set, world, std::span(&near, 1), tick, 1.0f / 60.0f, hits, rules);
    EXPECT_EQ(sim::LivingGoblins(set), 0u);   // a player near: no respawn
    const sim::GoblinTarget far{1, {500.0f, kGround, 0.0f}, true};
    for (uint32_t tick = 300; tick < 500; ++tick) sim::StepGoblins(set, world, std::span(&far, 1), tick, 1.0f / 60.0f, hits, rules);
    EXPECT_EQ(sim::LivingGoblins(set), 1u);
    EXPECT_EQ(set.goblins[0].health, rules.health);
    EXPECT_EQ(set.respawns, 1u);
}

TEST(GoblinBrain, AChaseGivesUpPastTheLeashAndTheGoblinWalksHome) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    const voxel::World& world = cave.simulation.World();
    sim::GoblinSet set = OneGoblin({-10.0f, kGround, 0.0f});
    sim::GoblinTarget player{1, {-4.0f, kGround, 0.0f}, true};
    std::vector<sim::GoblinHit> hits;
    uint32_t tick = 1;
    for (; tick < 60; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits);
    EXPECT_EQ(set.goblins[0].state, sim::GoblinState::Chase);
    player.feet = {30.0f, kGround, 0.0f};   // far past `lose`
    for (; tick < 1400; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits);
    EXPECT_EQ(set.goblins[0].state, sim::GoblinState::Idle);
    EXPECT_LT(glm::length(set.goblins[0].feet - set.goblins[0].home), 0.5f);
}

TEST(GoblinBrain, RaysAndBlastsFindTheGoblins) {
    sim::GoblinSet set = OneGoblin({0.0f, 0.0f, -5.0f});
    double distance = 0.0;
    EXPECT_EQ(sim::RayGoblin(set, glm::dvec3(0.0, 0.6, 0.0), glm::vec3(0.0f, 0.0f, -1.0f), 60.0, distance), 1);
    EXPECT_NEAR(distance, 5.0, 0.4);   // the closest approach to its axis
    EXPECT_EQ(sim::RayGoblin(set, glm::dvec3(0.0, 0.6, 0.0), glm::vec3(1.0f, 0.0f, 0.0f), 60.0, distance), 0);
    EXPECT_EQ(sim::RayGoblin(set, glm::dvec3(0.0, 0.6, 0.0), glm::vec3(0.0f, 0.0f, -1.0f), 3.0, distance), 0);   // a wall first
    std::vector<sim::GoblinDamage> damage;
    sim::GoblinsInBlast(set, {60, 1200}, glm::ivec3(0, 0, static_cast<int>(-5.0f / kVoxel * 16.0f)), kVoxel, damage);
    ASSERT_EQ(damage.size(), 1u);
    EXPECT_GT(damage[0].amount, 30);
    damage.clear();
    sim::GoblinsNear(set, {0.0f, 0.5f, -5.0f}, 2.5f, 25, damage);
    ASSERT_EQ(damage.size(), 1u);
    EXPECT_GE(damage[0].amount, 24);
}
