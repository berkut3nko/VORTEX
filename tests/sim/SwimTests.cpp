// The player in water (docs/design/swimming.md): the depths that start and end a swim, the dive, the climb out, a flooded
// tunnel, falls into water, the replay of one script, dry land as without the water read, and what water does to rays,
// burning and foes.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVoxel = 0.125f;
    constexpr int kGroundVoxels = 96;   // flat ground: top at y = 12 m
    constexpr float kGround = kGroundVoxels * kVoxel;
    constexpr float kPi = std::numbers::pi_v<float>;

    /// Flat ground with a pool: x -4..4 m, z -12..4 m, `depth` voxels deep, its water `drop` voxels under the ground.
    struct Pool {
        explicit Pool(int depth, int drop = 0, glm::vec3 spawn = {0.0f, kGround, 8.0f}) : simulation(Config()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone));
            if (!initialized) return;
            World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
            Fill({-32, kGroundVoxels - depth, -96}, {32, kGroundVoxels, 32}, 0);
            Fill({-32, kGroundVoxels - depth, -96}, {32, kGroundVoxels - drop, 32}, Ids().water);
            level = static_cast<float>(kGroundVoxels - drop) * kVoxel;
            Place(spawn);
        }

        static sim::SimulationConfig Config() {
            sim::SimulationConfig config;
            config.chunkCapacity = 1024;
            config.maxParticles = 0;
            config.jobThreads = 2;
            config.world.voxelSize = kVoxel;
            config.world.windowSize = {8, 6, 8};
            config.physics.maxBodies = 1024;
            config.physics.maxBodyPairs = 2048;
            config.physics.maxContactConstraints = 2048;
            config.physics.threads = 1;
            return config;
        }

        voxel::World& World() { return simulation.World(); }
        const voxel::WorldMaterials& Ids() { return simulation.WorldMaterialIds(); }
        void Fill(const glm::ivec3& lo, const glm::ivec3& hi, uint8_t id) { World().FillBox(lo, hi, id); }

        void Place(const glm::vec3& feet) {
            state = {};
            state.position = feet;
            character = simulation.Physics().CreateCharacter(sim::PlayerCharacterDesc(feet, tuning));
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(feet)};
            simulation.UpdateStreaming(focus);
            simulation.Terrain().Update(focus, simulation.Config().colliderRadius);
            simulation.Terrain().Flush();
        }

        sim::PlayerStepResult Tick(const sim::PlayerInput& input, bool water = true) {
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(state.position)};
            simulation.UpdateStreaming(focus);
            simulation.Terrain().Update(focus, simulation.Config().colliderRadius);
            simulation.Terrain().Flush();
            const sim::PlayerZones zones{&simulation.Zones(), water ? &World() : nullptr, simulation.Tick(), 1};
            const sim::PlayerStepResult r = sim::StepPlayer(simulation.Physics(), simulation.Terrain(), character, state, input, tuning, {}, zones,
                                                            simulation.FixedTimeStep());
            EXPECT_FALSE(r.held) << "no collider at the feet: the test would stand still";
            simulation.StepPhysics();
            return r;
        }
        void Run(const sim::PlayerInput& input, int ticks) {
            for (int i = 0; i < ticks; ++i) Tick(input);
        }

        bool Swims() const { return (state.flags & sim::PlayerFlag_Swimming) != 0; }
        float Under() const { return level - state.position.y; }   ///< metres of the feet under the level

        sim::Simulation simulation;
        sim::PlayerTuning tuning;
        sim::PlayerState state;
        physics::CharacterId character;
        float level = 0.0f;
        bool initialized = false;
    };

    /// Forward along `yaw` (0: toward -z) with the look at `pitch` radians.
    sim::PlayerInput Ahead(float yaw, float pitch = 0.0f, uint8_t buttons = 0) {
        sim::PlayerInput in;
        in.moveZ = 127;
        in.yaw = sim::QuantizeYaw(yaw);
        in.pitch = sim::QuantizePitch(pitch);
        in.buttons = buttons;
        return in;
    }
    sim::PlayerInput Idle(uint8_t buttons = 0) {
        sim::PlayerInput in;
        in.buttons = buttons;
        return in;
    }
    float Level(const glm::vec3& v) { return std::sqrt(v.x * v.x + v.z * v.z); }
}

TEST(Swim, AnIdleSwimmerFloatsWithTheEyeOverTheWaterAndNeverFlickers) {
    Pool p(40, 0, {0.0f, kGround - 1.0f, -4.0f});
    ASSERT_TRUE(p.initialized);
    p.Run(Idle(), 180);
    EXPECT_TRUE(p.Swims());
    EXPECT_FALSE(p.state.OnGround());
    EXPECT_NEAR(p.Under(), sim::kSwimFloatDepth, 0.03);
    EXPECT_GT(p.state.position.y + p.tuning.eyeHeight, p.level + 0.2f) << "the eye is in the air";
    float low = p.state.position.y, high = low;
    for (int i = 0; i < 240; ++i) {
        p.Tick(Idle());
        ASSERT_TRUE(p.Swims()) << i;
        low = std::min(low, p.state.position.y);
        high = std::max(high, p.state.position.y);
    }
    EXPECT_LT(high - low, 0.005f) << "it lies still";
    // Jump in open water with no bank ahead holds the float line: no hop out of the water.
    for (int i = 0; i < 120; ++i) {
        p.Tick(Idle(sim::PlayerButton_Jump));
        ASSERT_TRUE(p.Swims()) << i;
        ASSERT_GT(p.Under(), 1.2f) << i;
    }
}

TEST(Swim, AnIdlePlayerRisesFromTheBed) {
    Pool p(48, 0, {0.0f, kGround - 6.0f, -4.0f});
    ASSERT_TRUE(p.initialized);
    p.Run(Idle(), 120);
    EXPECT_TRUE(p.Swims());
    EXPECT_NEAR(p.state.velocity.y, 0.3f, 0.01f);
    // Jump held is the fast way up.
    int ticks = 0;
    while (p.Under() > 1.4f && ticks < 600) {
        p.Tick(Idle(sim::PlayerButton_Jump));
        ++ticks;
    }
    EXPECT_LT(ticks, 200) << "about 4 m at 1.8 m/s";
}

TEST(Swim, WalkingInAndOutOverAShoreChangesTheStateOnceEachWay) {
    Pool p(40, 0, {0.0f, kGround, 8.0f});
    ASSERT_TRUE(p.initialized);
    // A shore: the bed falls 1 voxel for each 2 voxels along -z from z = 4 m.
    for (int i = 0; i < 40; ++i) p.Fill({-32, kGroundVoxels - 40, 30 - 2 * i}, {32, kGroundVoxels - i - 1, 32 - 2 * i}, p.Ids().stone);
    p.Place({0.0f, kGround, 6.0f});
    int changes = 0;
    bool swims = false;
    float lastSpeed = 100.0f, slowest = 100.0f;
    for (int i = 0; i < 420; ++i) {
        p.Tick(Ahead(0.0f));
        changes += p.Swims() != swims ? 1 : 0;
        swims = p.Swims();
        if (p.state.OnGround() && !swims && p.Under() > 0.5f) {
            const float speed = Level(p.state.velocity);
            EXPECT_LE(speed, lastSpeed + 0.8f) << "a wader slows with the depth";
            lastSpeed = speed;
            slowest = std::min(slowest, speed);
        }
    }
    EXPECT_TRUE(swims);
    EXPECT_EQ(changes, 1);
    EXPECT_LT(slowest, 3.2f);
    for (int i = 0; i < 720 && p.state.position.z < 8.0f; ++i) {
        p.Tick(Ahead(kPi));
        changes += p.Swims() != swims ? 1 : 0;
        swims = p.Swims();
    }
    EXPECT_FALSE(swims);
    EXPECT_EQ(changes, 2) << "no flicker at the shore";
    EXPECT_GT(p.state.position.z, 4.5f) << "it walked out";
    EXPECT_TRUE(p.state.OnGround());
}

TEST(Swim, SpeedsAtTheSurfaceAndUnderWater) {
    const float walk = sim::PlayerTuning{}.walkSpeed * 0.65f, run = sim::PlayerTuning{}.runSpeed * 0.5f;
    for (const float depth : {1.3f, 3.0f})
        for (const bool running : {false, true}) {
            Pool p(48, 0, {0.0f, kGround - depth, 2.0f});
            ASSERT_TRUE(p.initialized);
            const sim::PlayerInput in = Ahead(0.0f, 0.0f, running ? sim::PlayerButton_Run : 0);
            p.Run(in, 60);
            EXPECT_NEAR(Level(p.state.velocity), running ? run : walk, 0.02f) << depth;
            EXPECT_NEAR(p.Under(), depth, 0.06f) << "a level look keeps the depth";
            // It glides on when the keys are up, and stops.
            p.Tick(Idle());
            EXPECT_GT(Level(p.state.velocity), 1.9f);
            p.Run(Idle(), 40);
            EXPECT_LT(Level(p.state.velocity), 0.01f);
        }
}

TEST(Swim, ALookDownDivesAndALookUpSurfaces) {
    Pool p(48, 0, {0.0f, kGround - 1.3f, 2.0f});
    ASSERT_TRUE(p.initialized);
    p.Run(Ahead(0.0f, -0.4f), 60);
    EXPECT_NEAR(p.Under(), 1.3f, 0.05f) << "23 degrees down stays at the surface";
    p.Run(Ahead(0.0f, -1.2f), 90);
    EXPECT_GT(p.Under(), 3.5f);
    EXPECT_TRUE(p.Swims());
    p.Run(Ahead(kPi, 1.0f), 240);
    EXPECT_NEAR(p.Under(), sim::kSwimFloatDepth, 0.1f);
}

TEST(Swim, ItClimbsOntoALedgeUpToNineVoxelsOverTheWater) {
    for (int drop = 0; drop <= 11; ++drop) {
        Pool p(40, drop, {0.0f, kGround - static_cast<float>(drop) * kVoxel - 1.3f, 2.0f});
        ASSERT_TRUE(p.initialized);
        p.Run(Idle(), 60);
        ASSERT_TRUE(p.Swims());
        int out = -1;
        for (int i = 0; i < 180 && out < 0; ++i) {
            p.Tick(Ahead(kPi, 0.0f, sim::PlayerButton_Jump));
            if (p.state.OnGround() && p.state.position.y > kGround - 0.02f) out = i;
        }
        std::printf("Climb out: ledge %.3f m over the water: %s (%d ticks)\n", static_cast<double>(drop) * 0.125, out >= 0 ? "out" : "stays in", out);
        if (drop <= 9) {
            EXPECT_GE(out, 0) << drop;
            EXPECT_FALSE(p.Swims());
        } else {
            EXPECT_LT(out, 0) << drop;
            EXPECT_TRUE(p.Swims()) << drop;
        }
    }
}

TEST(Swim, NoClimbWithoutTheKeyOrUnderALowRoof) {
    Pool p(40, 4, {0.0f, kGround - 0.5f - 1.3f, 2.0f});
    ASSERT_TRUE(p.initialized);
    p.Run(Ahead(kPi), 180);
    EXPECT_TRUE(p.Swims()) << "a swimmer at a wall stays in the water";
    EXPECT_NEAR(p.Under(), sim::kSwimFloatDepth, 0.1f);
    // A roof 1.5 m over the bank: no place to stand.
    p.Fill({-32, kGroundVoxels + 12, 32}, {32, kGroundVoxels + 16, 64}, p.Ids().stone);
    p.Run(Ahead(kPi, 0.0f, sim::PlayerButton_Jump), 180);
    EXPECT_TRUE(p.Swims());
}

TEST(Swim, AFloodedTunnelIsSwumFromEndToEndWithNoAir) {
    for (const int height : {14, 15, 16, 24}) {
        // Two basins and a tunnel between them, z -6 to 0 m, its bed on the pool's bed, 0.75 m wide.
        Pool p(48, 0, {0.0f, kGround - 1.3f, 2.5f});
        ASSERT_TRUE(p.initialized);
        p.Fill({-32, kGroundVoxels - 48, -48}, {32, kGroundVoxels + 8, 0}, p.Ids().stone);
        p.Fill({-3, kGroundVoxels - 48, -48}, {3, kGroundVoxels - 48 + height, 0}, p.Ids().water);
        p.Place({0.0f, kGround - 1.3f, 2.5f});
        p.Run(Ahead(0.0f, -1.5f), 260);   // down to the bed
        int ticks = 0;
        for (; ticks < 900 && p.state.position.z > -7.0f; ++ticks) p.Tick(Ahead(0.0f, -0.1f, sim::PlayerButton_Run));
        std::printf("Tunnel: %.3f m high: %s (%d ticks)\n", static_cast<double>(height) * 0.125, p.state.position.z <= -7.0f ? "through" : "blocked", ticks);
        EXPECT_EQ(p.state.position.z <= -7.0f, height >= 15) << height;
        if (height < 15) continue;
        p.Run(Idle(sim::PlayerButton_Jump), 300);
        EXPECT_NEAR(p.Under(), sim::kSwimFloatDepth, 0.1f) << "it comes up in the other basin";
    }
}

TEST(Swim, ATunnelWithAnAirGapKeepsTheSwimmerOffTheRoof) {
    // 2.5 m high, water 2 m deep: 0.5 m of air over the water.
    Pool p(48, 0, {0.0f, kGround - 1.3f, 2.5f});
    ASSERT_TRUE(p.initialized);
    p.Fill({-32, kGroundVoxels - 16, -96}, {32, kGroundVoxels, 0}, p.Ids().water);
    p.Fill({-32, kGroundVoxels + 4, -96}, {32, kGroundVoxels + 8, 0}, p.Ids().stone);
    p.Fill({-32, kGroundVoxels - 48, -96}, {32, kGroundVoxels - 16, 0}, p.Ids().stone);
    for (int i = 0; i < 200; ++i) {
        p.Tick(Ahead(0.0f));
        ASSERT_TRUE(p.Swims()) << i;
    }
    EXPECT_LT(p.state.position.z, -3.0f);
}

TEST(Swim, WaterTakesTheFallDamageByDepth) {
    const auto land = [](int depth) {
        Pool p(std::max(depth, 1), depth == 0 ? 1 : 0, {0.0f, kGround + 10.0f, -4.0f});
        EXPECT_TRUE(p.initialized);
        float before = 0.0f;
        for (int i = 0; i < 600 && !p.state.OnGround() && !p.Swims(); ++i) {
            before = p.state.velocity.y;
            p.Tick(Idle());
        }
        for (int i = 0; i < 120 && p.Swims() && !p.state.OnGround(); ++i) {
            before = p.state.velocity.y;
            p.Tick(Idle());
        }
        return p.state.OnGround() ? std::abs(before) : 0.0f;
    };
    float last = 100.0f;
    for (const int depth : {0, 4, 8, 12, 16, 24}) {
        const float speed = land(depth);
        std::printf("Fall: 10 m into %.2f m of water: lands at %.1f m/s, damage %d\n", static_cast<double>(depth) * 0.125, static_cast<double>(speed),
                    static_cast<int>(sim::FallDamage(sim::FightRules{}, -speed)));
        EXPECT_LE(speed, last + 0.01f);
        last = speed;
    }
    EXPECT_GT(sim::FallDamage(sim::FightRules{}, -land(0)), 0);
    EXPECT_EQ(sim::FallDamage(sim::FightRules{}, -land(12)), 0);
}

TEST(Swim, ADryCraterUnderALakeIsLeftUpward) {
    Pool p(40, 0, {0.0f, kGround - 5.0f, -4.0f});
    ASSERT_TRUE(p.initialized);
    // A pocket of air in the bed, 1.25 m deep: the feet are dry, the eye is in the water.
    p.Fill({-8, kGroundVoxels - 50, -40}, {8, kGroundVoxels - 40, -24}, 0);
    p.Place({0.0f, kGround - 6.25f, -4.0f});
    const sim::PlayerWater water = sim::PlayerWaterAt(&p.World(), p.state.position);
    EXPECT_EQ(water.depthQ, 0);
    EXPECT_TRUE(water.eye);
    p.Run(Idle(sim::PlayerButton_Jump), 400);
    EXPECT_NEAR(p.Under(), sim::kSwimFloatDepth, 0.1f);
}

TEST(Swim, ARoofOfIceHoldsTheSwimmerUnderIt) {
    Pool p(40, 0, {0.0f, kGround - 3.0f, -4.0f});
    ASSERT_TRUE(p.initialized);
    p.Fill({-32, kGroundVoxels - 2, -96}, {32, kGroundVoxels, 32}, p.Ids().stone);
    p.Run(Idle(sim::PlayerButton_Jump), 200);
    EXPECT_TRUE(p.Swims());
    EXPECT_LT(p.state.position.y + p.tuning.height, p.level - 0.2f);
    const sim::PlayerState under = p.state;
    p.Run(Ahead(0.0f), 60);
    EXPECT_NEAR(Level(p.state.velocity), p.tuning.walkSpeed * 0.65f, 0.1f) << "it swims on along the roof";
    EXPECT_LT(p.state.position.z, under.position.z - 1.5f);
    // A client's reconcile at the roof gives the same swim.
    const sim::PlayerState end = p.state;
    p.state = under;
    sim::RestorePlayer(p.simulation.Physics(), p.character, p.state);
    p.Run(Ahead(0.0f), 60);
    EXPECT_LT(glm::length(p.state.position - end.position), 1.0e-3f);
}

TEST(Swim, ADashIsHalfAsFarAndARootFloats) {
    Pool p(40, 0, {0.0f, kGround - 1.3f, 2.0f});
    ASSERT_TRUE(p.initialized);
    p.Run(Idle(), 30);
    sim::PlayerInput in = Idle(sim::PlayerButton_Spell);
    in.spell = sim::kDash;
    const float from = p.state.position.z;
    p.Tick(in);
    EXPECT_GT(p.state.dashLeft, 0);
    while (p.state.dashLeft > 0) p.Tick(Idle());
    EXPECT_NEAR(from - p.state.position.z, 4.0f, 0.5f);
    const float end = p.state.position.z;
    p.Run(Idle(), 90);
    EXPECT_LT(end - p.state.position.z, 1.2f) << "its carry, and no glide at the dash's speed";
    // A root stops the glide of a fast swimmer at once, and keeps it at the surface.
    p.Run(Ahead(0.0f, 0.0f, sim::PlayerButton_Run), 30);
    EXPECT_GT(Level(p.state.velocity), 3.0f);
    p.state.rootLeft = 60;
    const glm::vec3 at = p.state.position;
    p.Run(Ahead(0.0f, 0.0f, sim::PlayerButton_Jump), 50);
    EXPECT_LT(glm::length(p.state.position - at), 0.05f);
}

namespace {
    /// Swims, dives, strafes, jumps at the bank and leaves the water, the same on every call.
    sim::PlayerInput Script(int i) {
        sim::PlayerInput in;
        in.moveZ = static_cast<int8_t>(i % 130 < 100 ? 127 : -60);
        in.moveX = static_cast<int8_t>(i % 70 < 25 ? 90 : 0);
        in.yaw = static_cast<uint16_t>(i * 173);
        in.pitch = sim::QuantizePitch(i % 240 < 90 ? -1.0f : i % 240 < 150 ? 0.7f : 0.0f);
        in.buttons = static_cast<uint8_t>((i % 160 < 60 ? sim::PlayerButton_Run : 0) | (i % 100 < 45 ? sim::PlayerButton_Jump : 0));
        return in;
    }
}

TEST(Swim, OneScriptGivesTheSameStatesTwiceAndFromAnyRestoredTick) {
    Pool a(24, 3, {0.0f, kGround, 9.0f}), b(24, 3, {0.0f, kGround, 9.0f});
    ASSERT_TRUE(a.initialized && b.initialized);
    std::vector<sim::PlayerState> states;
    int swum = 0, walked = 0;
    for (int i = 0; i < 900; ++i) {
        a.Tick(Script(i));
        b.Tick(Script(i));
        ASSERT_EQ(a.state, b.state) << i;
        states.push_back(a.state);
        swum += a.Swims() ? 1 : 0;
        walked += a.state.OnGround() && !a.Swims() ? 1 : 0;
    }
    EXPECT_GT(swum, 200);
    EXPECT_GT(walked, 50);
    // A client's reconcile: back to a tick, the same inputs again.
    for (const int from : {100, 333, 640}) {
        b.state = states[static_cast<size_t>(from)];
        sim::RestorePlayer(b.simulation.Physics(), b.character, b.state);
        for (int i = from + 1; i < from + 60; ++i) {
            b.Tick(Script(i));
            ASSERT_LT(glm::length(b.state.position - states[static_cast<size_t>(i)].position), 1.0e-3f) << from << " " << i;
            ASSERT_EQ(b.state.flags, states[static_cast<size_t>(i)].flags) << from << " " << i;
        }
    }
}

TEST(Swim, DryLandIsTheSameWithAndWithoutTheWaterRead) {
    Pool a(1, 1, {0.0f, kGround, 8.0f}), b(1, 1, {0.0f, kGround, 8.0f});
    ASSERT_TRUE(a.initialized && b.initialized);
    for (int i = 0; i < 900; ++i) {
        a.Tick(Script(i));
        b.Tick(Script(i), false);
        ASSERT_EQ(a.state, b.state) << i;
        ASSERT_FALSE(a.Swims());
    }
}

TEST(Swim, AFordOfThreeVoxelsDoesNotSlowTheWalk) {
    Pool p(3, 0, {0.0f, kGround - 0.375f, 2.0f});
    ASSERT_TRUE(p.initialized);
    p.Run(Ahead(0.0f), 60);
    EXPECT_NEAR(Level(p.state.velocity), p.tuning.walkSpeed, 0.01f);
}

TEST(Swim, ARayFromUnderWaterGoesThroughTheWater) {
    Pool p(40, 0);
    ASSERT_TRUE(p.initialized);
    const glm::dvec3 eye(0.03, kGround - 2.5, -4.03);
    const voxel::WorldRayHit down = p.World().Raycast(eye, {0.0f, -1.0f, 0.0f}, 20.0f);
    ASSERT_TRUE(down.hit);
    EXPECT_NEAR(down.distance, 2.5f, 0.01f) << "the bed";
    EXPECT_FALSE(sim::IsWater(p.World(), static_cast<uint8_t>(down.material)));
    EXPECT_FALSE(p.World().Raycast(eye, {0.0f, 1.0f, 0.0f}, 20.0f).hit) << "out of the surface into the sky";
    // Up through the surface to a block over the water.
    p.Fill({-4, kGroundVoxels + 16, -36}, {4, kGroundVoxels + 20, -28}, p.Ids().stone);
    const voxel::WorldRayHit up = p.World().Raycast(eye, {0.0f, 1.0f, 0.0f}, 20.0f);
    ASSERT_TRUE(up.hit);
    EXPECT_NEAR(up.distance, 4.5f, 0.01f);
    // From the air the surface still ends it.
    const voxel::WorldRayHit from = p.World().Raycast(eye + glm::dvec3(0.0, 3.5, 0.0), {0.0f, -1.0f, 0.0f}, 20.0f);
    ASSERT_TRUE(from.hit);
    EXPECT_TRUE(sim::IsWater(p.World(), static_cast<uint8_t>(from.material)));
    EXPECT_NEAR(from.distance, 1.0f, 0.01f);
}

TEST(Swim, GoblinsStopAtTheBankAndWalkOutOfTheWater) {
    Pool p(16, 0);
    ASSERT_TRUE(p.initialized);
    // The bed falls 1 voxel for each 2 along -z.
    for (int i = 0; i < 16; ++i) p.Fill({-32, kGroundVoxels - 16, 30 - 2 * i}, {32, kGroundVoxels - i - 1, 32 - 2 * i}, p.Ids().stone);
    const voxel::GoblinHome home{{0.0f, kGround, 7.0f}, false};
    sim::GoblinSet set = sim::MakeGoblins(std::span<const voxel::GoblinHome>(&home, 1), home.feet, {});
    const sim::GoblinTarget player{1, {0.0f, kGround - 1.3f, -4.0f}, true};
    std::vector<sim::GoblinHit> hits;
    uint32_t tick = 1;
    float lowest = 100.0f;
    for (; tick < 600; ++tick) {
        sim::StepGoblins(set, p.World(), std::span(&player, 1), tick, 1.0f / 60.0f, hits);
        lowest = std::min(lowest, set.goblins[0].feet.y);
    }
    EXPECT_LT(set.goblins[0].feet.z, 5.0f) << "it chased to the bank";
    EXPECT_GT(lowest, kGround - 1.05f) << "and no deeper than its chest";
    EXPECT_TRUE(hits.empty());
    // Shoved to the bed it comes out to a player on the bank.
    set = sim::MakeGoblins(std::span<const voxel::GoblinHome>(&home, 1), home.feet, {});
    set.goblins[0].feet = {0.0f, kGround - 2.0f, -2.0f};
    const sim::GoblinTarget ashore{1, {0.0f, kGround, 7.0f}, true};
    for (tick = 1; tick < 900; ++tick) sim::StepGoblins(set, p.World(), std::span(&ashore, 1), tick, 1.0f / 60.0f, hits);
    EXPECT_GT(set.goblins[0].feet.z, 4.0f);
    EXPECT_FALSE(hits.empty());
}

TEST(Swim, WaterPutsOutABurningPlayer) {
    Pool p(40, 0, {0.0f, kGround - 1.3f, -4.0f});
    ASSERT_TRUE(p.initialized);
    const sim::SpellTable table;
    sim::CastContext ctx;
    ctx.burning[1] = sim::Burning{p.simulation.Tick() + 600, 2, 2, sim::kFireball};
    ctx.burning[2] = ctx.burning[1];
    const std::array<sim::SpellTarget, 2> targets = {sim::SpellTarget{.player = 1, .team = 1, .feet = p.state.position},
                                                     sim::SpellTarget{.player = 2, .team = 1, .feet = {0.0f, kGround, 8.0f}}};
    for (uint32_t i = 0; i < 2 * table.hazardTicks; ++i) {
        sim::RunScheduled(p.simulation, table, ctx, p.simulation.Tick(), targets);
        p.simulation.StepPhysics();
        p.Tick(Idle());
    }
    EXPECT_FALSE(ctx.burning.contains(1));
    EXPECT_TRUE(ctx.burning.contains(2)) << "the one on the bank burns on";
}

// --- Breath (swimming.md "Breath") ------------------------------------------------------------------------------------

TEST(Breath, ItRunsDownIn20SecondsAndThenHurtsTwiceASecond) {
    sim::Breath b;
    EXPECT_EQ(b.Share(), 255);
    for (int tick = 1; tick <= 1200; ++tick) {
        ASSERT_EQ(sim::StepBreath(b, true), 0) << tick;
        ASSERT_EQ(b.left == 0, tick == 1200) << tick;
        ASSERT_EQ(b.Share() == 0, tick == 1200) << "the bar is empty only when the breath is";
    }
    int health = 100, ticks = 0, first = 0;
    while (health > 0 && ticks < 2000) {
        ++ticks;
        const int damage = sim::StepBreath(b, true);
        if (damage > 0 && first == 0) first = ticks;
        health -= damage;
    }
    EXPECT_EQ(first, 30);
    EXPECT_EQ(ticks, 600) << "10 health a second: 30 s under water from a full breath to the end";
}

TEST(Breath, AirFillsItIn3SecondsAndStopsTheDamageAtOnce) {
    sim::Breath b;
    for (int i = 0; i < 1200 + 29; ++i) ASSERT_EQ(sim::StepBreath(b, true), 0);
    EXPECT_EQ(sim::StepBreath(b, false), 0) << "one tick before the first hit";
    EXPECT_GT(b.left, 0);
    for (int tick = 2; tick <= 180; ++tick) {
        EXPECT_LT(b.left, sim::kBreathRules.full) << tick;
        sim::StepBreath(b, false);
    }
    EXPECT_EQ(b, sim::Breath{});
    sim::StepBreath(b, false);
    EXPECT_EQ(b, sim::Breath{}) << "never over full";
}

TEST(Breath, OnlyTheVoxelAtTheEyeCounts) {
    Pool p(40, 0, {0.0f, kGround, 8.0f});
    ASSERT_TRUE(p.initialized);
    const float eye = p.tuning.eyeHeight;
    EXPECT_FALSE(sim::HeadUnderWater(p.World(), {0.0f, kGround, 8.0f}, eye));
    EXPECT_FALSE(sim::HeadUnderWater(p.World(), {0.0f, p.level - static_cast<float>(sim::kSwimFloatDepth), -4.0f}, eye)) << "at the float line";
    EXPECT_TRUE(sim::HeadUnderWater(p.World(), {0.0f, p.level - eye - 0.01f, -4.0f}, eye));
    EXPECT_FALSE(sim::HeadUnderWater(p.World(), {0.0f, p.level - eye + 0.01f, -4.0f}, eye));
    // Conjured or flooded water round the head of a player on dry ground, then lava: it burns, it does not drown.
    const glm::ivec3 head = p.World().WorldToVoxel(glm::dvec3(0.0, kGround + eye, 8.0));
    p.Fill(head - 2, head + 3, p.Ids().water);
    EXPECT_TRUE(sim::HeadUnderWater(p.World(), {0.0f, kGround, 8.0f}, eye));
    p.Fill(head - 2, head + 3, p.Ids().lava);
    EXPECT_FALSE(sim::HeadUnderWater(p.World(), {0.0f, kGround, 8.0f}, eye));
}

TEST(Breath, ASwimmerAtTheSurfaceNeverLosesAny) {
    Pool p(40, 0, {0.0f, kGround - 1.0f, 2.0f});
    ASSERT_TRUE(p.initialized);
    p.Run(Idle(), 120);
    sim::Breath b;
    for (int i = 0; i < 240; ++i) {
        p.Tick(Ahead(0.0f, 0.0f, sim::PlayerButton_Run));
        sim::StepBreath(b, sim::HeadUnderWater(p.World(), p.state.position, p.tuning.eyeHeight));
        ASSERT_EQ(b, sim::Breath{}) << i;
    }
}

// The cost of the water read and of a swimmer's step, in one binary: the same walk without a world, over land, and a swim.
TEST(Swim, CostOfTheStep) {
    const auto cost = [](Pool& p, bool water, const std::function<sim::PlayerInput(int)>& script, const glm::vec3& at) {
        double best = 1.0e9;
        for (int round = 0; round < 8; ++round) {
            p.state = {};
            p.state.position = at;
            sim::RestorePlayer(p.simulation.Physics(), p.character, p.state);
            const sim::PlayerZones zones{&p.simulation.Zones(), water ? &p.World() : nullptr, p.simulation.Tick(), 1};
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 400; ++i)
                sim::StepPlayer(p.simulation.Physics(), p.simulation.Terrain(), p.character, p.state, script(i), p.tuning, {}, zones, 1.0f / 60.0f);
            best = std::min(best, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count() / 400.0);
        }
        return best;
    };
    Pool land(1, 1, {0.0f, kGround, 2.0f}), water(40, 0, {0.0f, kGround - 1.3f, 0.0f});
    ASSERT_TRUE(land.initialized && water.initialized);
    const auto circle = [](int i) { return Ahead(static_cast<float>(i) * 0.03f); };
    const auto dive = [](int i) { return Ahead(static_cast<float>(i) * 0.03f, i % 200 < 100 ? -0.8f : 0.8f); };
    const auto bank = [](int) { return Ahead(0.5f * std::numbers::pi_v<float>, 0.0f, sim::PlayerButton_Jump); };
    const double without = cost(land, false, circle, {0.0f, kGround, 2.0f}), with = cost(land, true, circle, {0.0f, kGround, 2.0f});
    const double surface = cost(water, true, circle, {0.0f, kGround - 1.3f, 0.0f}), under = cost(water, true, dive, {0.0f, kGround - 2.5f, 0.0f});
    const double climb = cost(water, true, bank, {0.0f, kGround - 1.3f, 0.0f});
    std::printf("Swim cost: step on land %.2f us without the water read, %.2f us with it; at the surface %.2f us, under water %.2f us, at a bank %.2f us\n",
                without, with, surface, under, climb);
    EXPECT_LT(surface, 200.0);
}
