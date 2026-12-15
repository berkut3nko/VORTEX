// engine/docs/design/characters.md "Goblins" ([chr-3]): the goblins' sight, chase, swing, flight, death, corpse and respawn
// on flat ground, kinematic on the voxels. GPU-free and network-free: what the session server and the offline game step.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <span>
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
    EXPECT_EQ(hits.front().amount, sim::GoblinRules{}.hit);
    // 7 m at 3.8 m/s is about 110 ticks; the rest swings every 42 ticks.
    EXPECT_GE(hits.size(), 5u);
    EXPECT_LE(hits.size(), 8u);
    EXPECT_GT(set.sightChecks, 0u);
    EXPECT_LE(set.sightChecks, 40u);   // one ray every 10 ticks
}

// magic.md "Frost": a frosted goblin's every step is slowQ sixteenths shorter.
TEST(GoblinBrain, AFrostedGoblinStepsSlower) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    const voxel::World& world = cave.simulation.World();
    sim::GoblinSet free = OneGoblin({0.0f, kGround, 0.0f}), frosted = OneGoblin({0.0f, kGround, 0.0f});
    frosted.goblins[0].slowQ = 8;
    const sim::GoblinTarget player{1, {12.0f, kGround, 0.0f}, true};
    std::vector<sim::GoblinHit> hits;
    for (uint32_t tick = 1; tick < 90; ++tick) {
        sim::StepGoblins(free, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits);
        sim::StepGoblins(frosted, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits);
    }
    const float a = free.goblins[0].feet.x, b = frosted.goblins[0].feet.x;
    ASSERT_GT(a, 1.0f) << "the free goblin chases";
    EXPECT_NEAR(b / a, 0.5f, 0.08f) << "half a step while slowQ is 8";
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

// [chr-4] The brain: flanks, a retreat to cover, the chief's slam and charge.

namespace {
    sim::GoblinSet Goblins(std::span<const voxel::GoblinHome> homes, const sim::GoblinRules& rules = {}) {
        return sim::MakeGoblins(homes, homes.front().feet, rules);
    }
}

TEST(GoblinBrain, ThreeGoblinsSpreadRoundTheTargetInsteadOfALine) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    const voxel::World& world = cave.simulation.World();
    // All three come from the east.
    const voxel::GoblinHome homes[3] = {{{6.0f, kGround, -1.0f}, false}, {{6.0f, kGround, 0.0f}, false}, {{6.0f, kGround, 1.0f}, false}};
    sim::GoblinSet set = Goblins(homes);
    const sim::GoblinTarget player{1, {0.0f, kGround, 0.0f}, true};
    std::vector<sim::GoblinHit> hits;
    for (uint32_t tick = 1; tick < 400; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits);
    std::vector<float> bearings;
    for (const sim::Goblin& g : set.goblins) {
        EXPECT_EQ(g.state, sim::GoblinState::Attack) << g.id;
        EXPECT_LE(glm::length(glm::vec2(g.feet.x, g.feet.z)), sim::GoblinRules{}.reach) << g.id;
        bearings.push_back(std::atan2(g.feet.z, g.feet.x));
    }
    // More than one side: one is west of the target, and no half circle holds all three.
    EXPECT_TRUE(std::any_of(set.goblins.begin(), set.goblins.end(), [](const sim::Goblin& g) { return g.feet.x < -0.3f; }));
    std::sort(bearings.begin(), bearings.end());
    float widestGap = bearings.front() + 6.2831853f - bearings.back();
    for (size_t i = 1; i < bearings.size(); ++i) widestGap = std::max(widestGap, bearings[i] - bearings[i - 1]);
    EXPECT_LT(widestGap, 3.1415926f);
    // Every one of them swings.
    for (uint16_t id = 1; id <= 3; ++id)
        EXPECT_TRUE(std::any_of(hits.begin(), hits.end(), [id](const sim::GoblinHit& h) { return h.goblin == id; })) << id;
}

TEST(GoblinBrain, AHurtGoblinRetreatsToCoverHealsAndComesBack) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    voxel::World& world = cave.simulation.World();
    // A wall south-west of the goblin: the point straight away from the player is in the open, the next point (45
    // degrees to the south) lies behind the wall.
    const glm::ivec3 w = world.WorldToVoxel(glm::dvec3(0.0, kGround, -4.5));
    world.FillBox(w, w + glm::ivec3(3, 24, 27), cave.simulation.WorldMaterialIds().stone);
    const sim::GoblinRules rules;
    const voxel::GoblinHome home{{0.0f, kGround, 0.0f}, false};
    sim::GoblinSet set = Goblins(std::span(&home, 1), rules);
    const sim::GoblinTarget player{1, {4.0f, kGround, 0.0f}, true};
    std::vector<sim::GoblinHit> hits;
    uint32_t tick = 1;
    for (; tick < 60; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits, rules);
    ASSERT_EQ(set.goblins[0].state, sim::GoblinState::Attack);
    EXPECT_FALSE(sim::DamageGoblin(set, 1, 32, 1, tick, rules));   // 18 of 50: under 40 %
    EXPECT_EQ(set.goblins[0].state, sim::GoblinState::Flee);
    EXPECT_EQ(set.retreats, 1u);
    const size_t hitsBefore = hits.size();
    float farthest = 0.0f;
    const uint32_t retreatStart = tick;
    for (; tick < retreatStart + rules.fleeTicks; ++tick) {
        sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits, rules);
        farthest = std::max(farthest, glm::length(set.goblins[0].feet - player.feet));
    }
    const sim::Goblin& g = set.goblins[0];
    EXPECT_EQ(hits.size(), hitsBefore);   // no swing while it retreats
    EXPECT_GT(farthest, 5.0f);
    ASSERT_TRUE(g.coverFound);
    EXPECT_LT(g.cover.x, 0.0f);   // behind the wall, not the open point straight away
    EXPECT_LT(g.cover.z, -3.0f);
    const glm::vec3 eye = player.feet + glm::vec3(0.0f, 1.5f, 0.0f);
    const glm::vec3 toCover = g.cover + glm::vec3(0.0f, 0.8f, 0.0f) - eye;
    const voxel::WorldRayHit blocked = world.Raycast(glm::dvec3(eye), glm::normalize(toCover), glm::length(toCover));
    EXPECT_TRUE(blocked.hit);
    EXPECT_GT(g.health, 18);   // it healed on the way
    // It comes back and fights; a second wound does not send it away again.
    for (; tick < retreatStart + rules.fleeTicks + 300; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits, rules);
    EXPECT_EQ(set.goblins[0].state, sim::GoblinState::Attack);
    EXPECT_GT(hits.size(), hitsBefore);
    EXPECT_FALSE(sim::DamageGoblin(set, 1, 5, 1, tick, rules));
    EXPECT_NE(set.goblins[0].state, sim::GoblinState::Flee);
    EXPECT_EQ(set.retreats, 1u);
}

TEST(GoblinBrain, TheChiefNeverRetreats) {
    const voxel::GoblinHome home{{0.0f, 0.0f, 0.0f}, true};
    sim::GoblinSet set = Goblins(std::span(&home, 1));
    EXPECT_FALSE(sim::DamageGoblin(set, 1, 110, 1, 5));
    EXPECT_EQ(set.goblins[0].health, 250);   // [foe-1]: 360 health
    EXPECT_EQ(set.goblins[0].state, sim::GoblinState::Chase);
    EXPECT_EQ(set.retreats, 0u);
}

TEST(GoblinBrain, TheChiefsSlamWindsUpThenHitsWithinItsRadiusOnly) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    const voxel::World& world = cave.simulation.World();
    const sim::GoblinRules rules;
    const voxel::GoblinHome home{{0.0f, kGround, 0.0f}, true};
    sim::GoblinSet set = Goblins(std::span(&home, 1), rules);
    // A in the slam's radius (and the nearest), B just outside it.
    const sim::GoblinTarget players[2] = {{1, {2.0f, kGround, 0.0f}, true}, {2, {0.0f, kGround, -4.3f}, true}};   // [foe-1]: the slam reaches 4 m
    std::vector<sim::GoblinHit> hits;
    std::vector<sim::GoblinSlam> slams;
    uint32_t tick = 1;
    for (; tick < 40 && slams.empty(); ++tick) sim::StepGoblins(set, world, players, tick, 1.0f / 60.0f, hits, rules, &slams);
    ASSERT_EQ(slams.size(), 1u);
    const uint32_t started = tick - 1;
    EXPECT_EQ(slams[0].landTick, started + rules.slamWindupTicks);
    EXPECT_EQ(set.goblins[0].action, sim::GoblinAction::SlamWindup);
    EXPECT_EQ(sim::ActionTicksLeft(set.goblins[0], started), rules.slamWindupTicks);
    const glm::vec3 feet = set.goblins[0].feet;
    // The wind-up: no hit and no step.
    for (; tick < slams[0].landTick; ++tick) sim::StepGoblins(set, world, players, tick, 1.0f / 60.0f, hits, rules, &slams);
    EXPECT_TRUE(hits.empty());
    EXPECT_EQ(set.goblins[0].feet, feet);
    // The landing: A alone, with the damage of its distance.
    sim::StepGoblins(set, world, players, tick, 1.0f / 60.0f, hits, rules, &slams);
    ASSERT_EQ(hits.size(), 1u);
    EXPECT_EQ(hits[0].player, 1);
    EXPECT_EQ(hits[0].kind, sim::GoblinAction::Slam);
    EXPECT_EQ(hits[0].amount, sim::GoblinSlamDamageAt(feet, players[0].feet, rules));
    EXPECT_GT(hits[0].amount, rules.slamRimDamage);
    EXPECT_LT(hits[0].amount, rules.slamDamage);
    EXPECT_EQ(set.goblins[0].action, sim::GoblinAction::Slam);
    EXPECT_EQ(slams.size(), 1u);   // the cooldown holds the next one
    // The damage rule: the centre, the rim, outside, too high.
    EXPECT_EQ(sim::GoblinSlamDamageAt(feet, feet, rules), rules.slamDamage);
    EXPECT_EQ(sim::GoblinSlamDamageAt(feet, feet + glm::vec3(rules.slamRadius - 0.01f, 0.0f, 0.0f), rules), rules.slamRimDamage);
    EXPECT_EQ(sim::GoblinSlamDamageAt(feet, feet + glm::vec3(0.0f, 0.0f, rules.slamRadius + 0.01f), rules), 0);
    EXPECT_EQ(sim::GoblinSlamDamageAt(feet, feet + glm::vec3(1.0f, rules.slamHalfHeight + 0.1f, 0.0f), rules), 0);
    // Its push: an Impulse y-cylinder on the landing tick alone, in q.
    const sim::Zone z = sim::GoblinSlamZone(slams[0], kVoxel, rules);
    EXPECT_EQ(z.kind, sim::ZoneKind::Impulse);
    EXPECT_EQ(z.shape.kind, voxel::kShapeCylinder);
    EXPECT_EQ(z.startTick, slams[0].landTick);
    EXPECT_EQ(z.duration, 1);
    EXPECT_EQ(z.shape.radiusQ, 512);   // 4.0 m at 0.125 m voxels ([foe-1]; 3.5 m before)
    EXPECT_EQ(z.shape.a, glm::ivec3(0, kGroundVoxels * 16, 0));
    EXPECT_EQ(z.teamMask, 0xFF);
}

TEST(GoblinBrain, TheChiefsChargeWindsUpThenHitsThePlayerInItsPathOnly) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    const voxel::World& world = cave.simulation.World();
    const sim::GoblinRules rules;
    const voxel::GoblinHome home{{0.0f, kGround, 0.0f}, true};
    sim::GoblinSet set = Goblins(std::span(&home, 1), rules);
    // A 9 m ahead (the nearest), B 12 m to the side.
    const sim::GoblinTarget players[2] = {{1, {0.0f, kGround, -9.0f}, true}, {2, {12.0f, kGround, 0.0f}, true}};
    std::vector<sim::GoblinHit> hits;
    uint32_t tick = 1;
    for (; tick < 40 && set.goblins[0].action == sim::GoblinAction::None; ++tick) sim::StepGoblins(set, world, players, tick, 1.0f / 60.0f, hits, rules);
    ASSERT_EQ(set.goblins[0].action, sim::GoblinAction::ChargeWindup);
    const uint32_t started = tick - 1;
    const glm::vec3 feet = set.goblins[0].feet;
    for (; tick < started + rules.chargeWindupTicks; ++tick) sim::StepGoblins(set, world, players, tick, 1.0f / 60.0f, hits, rules);
    EXPECT_TRUE(hits.empty());
    EXPECT_EQ(set.goblins[0].feet, feet);   // it crouches in place
    uint32_t hitTick = 0;
    for (; tick < started + rules.chargeWindupTicks + rules.chargeMaxTicks + 2; ++tick) {
        sim::StepGoblins(set, world, players, tick, 1.0f / 60.0f, hits, rules);
        if (hitTick == 0 && !hits.empty()) hitTick = tick;
    }
    ASSERT_FALSE(hits.empty());
    EXPECT_EQ(hits[0].player, 1);
    EXPECT_EQ(hits[0].kind, sim::GoblinAction::Charge);
    EXPECT_EQ(hits[0].amount, rules.chargeDamage);
    // 9 m less the hit radius at 10 m/s: about 48 ticks after the wind-up.
    EXPECT_LE(hitTick - (started + rules.chargeWindupTicks), 50u);
    EXPECT_EQ(std::count_if(hits.begin(), hits.end(), [](const sim::GoblinHit& h) { return h.kind == sim::GoblinAction::Charge; }), 1);
    EXPECT_TRUE(std::none_of(hits.begin(), hits.end(), [](const sim::GoblinHit& h) { return h.player == 2; }));
    EXPECT_EQ(set.charges, 1u);
    EXPECT_LT(glm::length(set.goblins[0].feet - players[0].feet), rules.chargeHitRadius + 0.2f);
}

TEST(GoblinBrain, AChiefKilledInItsWindUpEndsItsAction) {
    const voxel::GoblinHome home{{0.0f, 0.0f, 0.0f}, true};
    sim::GoblinSet set = Goblins(std::span(&home, 1));
    set.goblins[0].action = sim::GoblinAction::SlamWindup;
    set.goblins[0].actionEnd = 100;
    EXPECT_TRUE(sim::DamageGoblin(set, 1, 400, 1, 50));   // more than the chief's 360
    EXPECT_EQ(set.goblins[0].action, sim::GoblinAction::None);
    EXPECT_EQ(sim::ActionTicksLeft(set.goblins[0], 50), 0u);
}

TEST(GoblinBrain, BloodStagesFollowTheHealthFraction) {
    EXPECT_EQ(sim::GoblinBloodStage(50, 50), 0);
    EXPECT_EQ(sim::GoblinBloodStage(38, 50), 0);
    EXPECT_EQ(sim::GoblinBloodStage(37, 50), 1);
    EXPECT_EQ(sim::GoblinBloodStage(26, 50), 1);
    EXPECT_EQ(sim::GoblinBloodStage(25, 50), 2);
    EXPECT_EQ(sim::GoblinBloodStage(13, 50), 2);
    EXPECT_EQ(sim::GoblinBloodStage(12, 50), 3);
    EXPECT_EQ(sim::GoblinBloodStage(0, 120), 3);
    EXPECT_EQ(sim::GoblinBloodStage(5, 0), 0);
}

// A measurement, not a check (run with --gtest_also_run_disabled_tests): 48 goblins in 4 packs chase 4 players.
TEST(GoblinBrain, DISABLED_StepCostWithManyGoblins) {
    Cave cave;
    ASSERT_TRUE(cave.initialized);
    const voxel::World& world = cave.simulation.World();
    std::vector<voxel::GoblinHome> homes;
    for (int i = 0; i < 48; ++i) {
        const float a = static_cast<float>(i) * 0.1309f;   // 48 homes on a ring of 14 m
        homes.push_back({{std::cos(a) * 14.0f, kGround, std::sin(a) * 14.0f}, i % 12 == 11});
    }
    sim::GoblinSet set = sim::MakeGoblins(homes, glm::vec3(0.0f, kGround, 0.0f));
    const sim::GoblinTarget players[4] = {{1, {3.0f, kGround, 0.0f}, true}, {2, {-3.0f, kGround, 0.0f}, true},
                                          {3, {0.0f, kGround, 3.0f}, true}, {4, {0.0f, kGround, -3.0f}, true}};
    std::vector<sim::GoblinHit> hits;
    std::vector<sim::GoblinSlam> slams;
    double total = 0.0, worst = 0.0;
    constexpr uint32_t kTicks = 1200;
    for (uint32_t tick = 1; tick <= kTicks; ++tick) {
        const auto start = std::chrono::steady_clock::now();
        sim::StepGoblins(set, world, players, tick, 1.0f / 60.0f, hits, {}, &slams);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        total += ms;
        worst = std::max(worst, ms);
        if (tick % 120 == 0) sim::DamageGoblin(set, static_cast<uint16_t>(1 + (tick / 120) % 48), 30, 1, tick);   // a retreat now and then
    }
    std::printf("Goblins: 48 goblins, 4 players: step %.4f ms mean, %.3f ms max over %u ticks; %u sight rays, %u hits, %u slams, %u charges, "
                "%u retreats\n",
                total / kTicks, worst, kTicks, set.sightChecks, static_cast<unsigned>(hits.size()), set.slams, set.charges, set.retreats);
}
