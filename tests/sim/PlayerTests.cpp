// sim::StepPlayer: the one movement rule of a server, a predicting client and the offline game
// (docs/design/networking.md "Player movement", stage 4). Integer inputs, a fixed tick, a gate that
// does not wait for re-cooks.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numbers>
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
    constexpr int kGroundVoxels = 96;                 // flat ground: top at y = 12 m
    constexpr float kGround = kGroundVoxels * kVoxel;

    sim::SimulationConfig PlayerConfig() {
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

    std::shared_ptr<voxel::IWorldGenerator> FlatGround() {
        voxel::MaterialLibrary scratch;
        const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
        return voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone);
    }

    /// A simulation on flat ground with one player.
    struct Field {
        explicit Field(glm::vec3 spawn = {0.3f, kGround, 0.3f}, const sim::SimulationConfig& config = PlayerConfig()) : simulation(config) {
            initialized = simulation.Initialize(FlatGround());
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(spawn));
            state.position = spawn;
            character = simulation.Physics().CreateCharacter(sim::PlayerCharacterDesc(spawn, tuning));
        }

        /// A session's play area: the area and its walls (sim::SetPlayAreaWalls), as a server sets them.
        void Bound(glm::vec2 min, glm::vec2 max) {
            area.min = min;
            area.max = max;
            sim::SetPlayAreaWalls(simulation.Physics(), area, tuning);
        }

        void Cook() {
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(state.position)};
            simulation.Terrain().Update(focus, simulation.Config().colliderRadius);
            simulation.Terrain().Flush();
        }

        /// One tick in the server's order; cooking gets the time a real tick would give it.
        sim::PlayerStepResult Tick(const sim::PlayerInput& input) {
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(state.position)};
            simulation.UpdateStreaming(focus);
            const sim::PlayerStepResult r =
                sim::StepPlayer(simulation.Physics(), simulation.Terrain(), character, state, input, tuning, area, simulation.FixedTimeStep());
            simulation.StepPhysics();
            if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
            return r;
        }

        /// The same tick with the simulation's zones, looked up at the tick being stepped.
        sim::PlayerStepResult ZoneTick(const sim::PlayerInput& input, uint8_t teamBit = 1) {
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(state.position)};
            simulation.UpdateStreaming(focus);
            sim::PlayerZones zones{&simulation.Zones(), &simulation.World(), simulation.Tick(), teamBit};
            zones.climbs = &climbs;
            const sim::PlayerStepResult r = sim::StepPlayer(simulation.Physics(), simulation.Terrain(), character, state, input, tuning, area,
                                                            zones, simulation.FixedTimeStep());
            simulation.StepPhysics();
            if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
            return r;
        }

        sim::Simulation simulation;
        sim::PlayerTuning tuning;
        sim::PlayArea area;                       // unbounded: the offline game
        sim::PlayerState state;
        physics::CharacterId character;
        std::vector<sim::ClimbVolume> climbs;     // [mech-5] what ZoneTick may climb
        bool initialized = false;
    };

    sim::PlayerInput Walk(float yaw, bool run = false, uint8_t extra = 0) {
        sim::PlayerInput in;
        in.moveZ = 127;
        in.yaw = sim::QuantizeYaw(yaw);
        in.buttons = static_cast<uint8_t>((run ? sim::PlayerButton_Run : 0) | extra);
        return in;
    }

    /// A walk that turns, runs, strafes and jumps: the same on every call.
    sim::PlayerInput Script(int i) {
        sim::PlayerInput in;
        in.moveZ = static_cast<int8_t>(i % 90 < 70 ? 127 : -127);
        in.moveX = static_cast<int8_t>(i % 50 < 20 ? 127 : 0);
        in.yaw = static_cast<uint16_t>(i * 97);
        in.buttons = static_cast<uint8_t>((i % 120 < 60 ? sim::PlayerButton_Run : 0) | (i % 45 == 10 ? sim::PlayerButton_Jump : 0));
        return in;
    }
}

TEST(Player, InputsQuantiseRadiansAndAxes) {
    for (const float yaw : {0.0f, 0.6f, -1.5707963f, 3.1f, 6.2f, -12.0f}) {
        const float back = sim::YawRadians(sim::QuantizeYaw(yaw));
        const float diff = std::remainder(back - yaw, 2.0f * std::numbers::pi_v<float>);
        EXPECT_LT(std::abs(diff), 1.0e-4f) << yaw;
    }
    EXPECT_EQ(sim::QuantizeYaw(2.0f * std::numbers::pi_v<float>), 0u);
    EXPECT_EQ(sim::QuantizePitch(10.0f), 32767);
    EXPECT_EQ(sim::QuantizePitch(-10.0f), -32767);
    EXPECT_NEAR(sim::PitchRadians(sim::QuantizePitch(-1.2f)), -1.2f, 1.0e-4f);
    EXPECT_NEAR(sim::PitchRadians(-32768), -0.5f * std::numbers::pi_v<float>, 1.0e-6f);
    EXPECT_EQ(sim::QuantizeAxis(1.5f), 127);
    EXPECT_EQ(sim::QuantizeAxis(-1.0f), -127);
    EXPECT_EQ(sim::QuantizeAxis(std::nanf("")), 0);

    // The look vector is the camera's Forward(); the move vector its horizontal part, diagonals normalised.
    const float yaw = 0.6f, pitch = -0.3f;
    const glm::vec3 look = sim::LookDirection(sim::QuantizeYaw(yaw), sim::QuantizePitch(pitch));
    const glm::vec3 camera(-std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch));
    EXPECT_LT(glm::length(look - camera), 1.0e-4f);
    sim::PlayerInput in = Walk(yaw);
    EXPECT_NEAR(glm::length(sim::MoveDirection(in)), 1.0f, 1.0e-6f);
    EXPECT_LT(glm::length(sim::MoveDirection(in) - glm::vec3(-std::sin(yaw), 0.0f, -std::cos(yaw))), 1.0e-4f);
    in.moveX = -128;
    EXPECT_NEAR(glm::length(sim::MoveDirection(in)), 1.0f, 1.0e-6f);
    in.moveZ = 0;
    in.moveX = 64;
    EXPECT_NEAR(glm::length(sim::MoveDirection(in)), 64.0f / 127.0f, 1.0e-6f);

    std::string why;
    EXPECT_TRUE(sim::IsValid(sim::PlayerTuning{}, &why)) << why;
    sim::PlayerTuning bad;
    bad.runSpeed = std::nanf("");
    EXPECT_FALSE(sim::IsValid(bad));
    bad = {};
    bad.eyeHeight = 3.0f;
    EXPECT_FALSE(sim::IsValid(bad));
}

// Buttons are levels; edges come from the levels before. A repeated input never makes an edge, and
// the cooldown takes one cast in castCooldownTicks.
TEST(Player, EdgesComeFromLevelsAndTheCooldownTakesOneCast) {
    sim::PlayerState s;
    sim::PlayerTuning t;
    EXPECT_EQ(sim::PressButtons(s, sim::PlayerButton_Cast | sim::PlayerButton_Run), sim::PlayerButton_Cast | sim::PlayerButton_Run);
    EXPECT_EQ(sim::PressButtons(s, sim::PlayerButton_Cast | sim::PlayerButton_Run), 0);      // repeated: no edge
    EXPECT_EQ(sim::PressButtons(s, sim::PlayerButton_Run | sim::PlayerButton_Rope), sim::PlayerButton_Rope);   // [mech-5] bit 128
    EXPECT_EQ(s.lastButtons, sim::PlayerButton_Run | sim::PlayerButton_Rope);
    EXPECT_EQ(sim::PressButtons(s, sim::PlayerButton_Cast | sim::PlayerButton_Jump), sim::PlayerButton_Cast | sim::PlayerButton_Jump);

    EXPECT_TRUE(sim::TakeCast(s, sim::PlayerButton_Cast, t));
    EXPECT_EQ(s.cooldownTicks, t.castCooldownTicks);
    EXPECT_FALSE(sim::TakeCast(s, sim::PlayerButton_Cast, t));
    EXPECT_FALSE(sim::TakeCast(s, sim::PlayerButton_Jump, t));
}

TEST(Player, AFreeCameraSendsNeutralButtonsWithTheHeldLook) {
    // Film mode's free camera: the client keeps sending the look it had, with no move and no button.
    sim::PlayerInput last;
    last.tick = 900;
    last.moveX = -127;
    last.moveZ = 127;
    last.yaw = sim::QuantizeYaw(1.25f);
    last.pitch = sim::QuantizePitch(-0.4f);
    last.buttons = sim::PlayerButton_Run | sim::PlayerButton_Jump | sim::PlayerButton_Cast | sim::PlayerButton_Spell;
    last.spell = 5;
    const sim::PlayerInput held = sim::HeldLookInput(last);
    EXPECT_EQ(held.moveX, 0);
    EXPECT_EQ(held.moveZ, 0);
    EXPECT_EQ(held.buttons, 0);
    EXPECT_EQ(held.yaw, last.yaw);
    EXPECT_EQ(held.pitch, last.pitch);
    EXPECT_EQ(held.spell, last.spell);
    EXPECT_EQ(held.tick, 0u);   // the client stamps its own tick
    EXPECT_EQ(sim::MoveDirection(held), glm::vec3(0.0f));
    // Held for many ticks it is the same input, and it makes no edge after any input that came before it.
    EXPECT_EQ(sim::HeldLookInput(held), held);
    sim::PlayerState s;
    sim::PressButtons(s, last.buttons);
    EXPECT_EQ(sim::PressButtons(s, held.buttons), 0);
    EXPECT_EQ(sim::PressButtons(s, held.buttons), 0);
    EXPECT_EQ(s.lastButtons, 0);
}

TEST(Player, WalksRunsJumpsAndIsHeldWithoutACollider) {
    Field f;
    ASSERT_TRUE(f.initialized);
    // No collider cooked yet: held, nothing moves, but edges and the cooldown still count.
    sim::PlayerInput first = Walk(0.0f, false, sim::PlayerButton_Cast);
    const sim::PlayerStepResult held =
        sim::StepPlayer(f.simulation.Physics(), f.simulation.Terrain(), f.character, f.state, first, f.tuning, f.area, f.simulation.FixedTimeStep());
    EXPECT_TRUE(held.held);
    EXPECT_TRUE(held.cast);
    EXPECT_TRUE(f.state.flags & sim::PlayerFlag_Held);
    EXPECT_EQ(f.state.position, glm::vec3(0.3f, kGround, 0.3f));

    f.Cook();
    for (int i = 0; i < 10; ++i) f.Tick(sim::PlayerInput{});
    ASSERT_TRUE(f.state.OnGround());
    EXPECT_FALSE(f.state.flags & sim::PlayerFlag_Held);
    EXPECT_NEAR(f.state.position.y, kGround, 0.03f);

    // 60 ticks at walk speed along -z, then 60 at run speed along +x (yaw -pi/2).
    glm::vec3 start = f.state.position;
    for (int i = 0; i < 60; ++i) f.Tick(Walk(0.0f));
    EXPECT_NEAR(start.z - f.state.position.z, f.tuning.walkSpeed, 0.1f);
    start = f.state.position;
    for (int i = 0; i < 60; ++i) f.Tick(Walk(-0.5f * std::numbers::pi_v<float>, true));
    EXPECT_NEAR(f.state.position.x - start.x, f.tuning.runSpeed, 0.15f);
    EXPECT_NEAR(f.state.position.y, kGround, 0.03f);

    // A jump is an edge: holding the button does not jump again on landing.
    float highest = 0.0f;
    bool jumped = false;
    for (int i = 0; i < 120; ++i) {
        const sim::PlayerStepResult r = f.Tick(Walk(0.0f, false, sim::PlayerButton_Jump));
        jumped = jumped || r.jumped;
        highest = std::max(highest, f.state.position.y - kGround);
        if (i == 80) {
            EXPECT_TRUE(f.state.OnGround());
            EXPECT_NEAR(f.state.position.y, kGround, 0.03f);
        }
    }
    EXPECT_TRUE(jumped);
    EXPECT_NEAR(highest, f.tuning.jumpSpeed * f.tuning.jumpSpeed / (2.0f * 9.81f), 0.12f);
    EXPECT_TRUE(f.state.OnGround());
}

// The determinism a reconciliation needs: two simulations stepped with the same inputs (one with
// one worker, one with three, so colliders are cooked in another order) stay within a hair of each
// other over a walk across chunk borders with jumps; restoring one from the other every 30 ticks and
// replaying (what a correction does) keeps it there.
TEST(Player, SameInputsGiveTheSameWalkAndAReplayFromARestoredStateStaysClose) {
    sim::SimulationConfig one = PlayerConfig(), three = PlayerConfig();
    one.jobThreads = 1;
    three.jobThreads = 3;
    struct Side {
        explicit Side(const sim::SimulationConfig& c) : simulation(c) {}
        sim::Simulation simulation;
        sim::PlayerState state;
        physics::CharacterId character;
    };
    Side a(one), b(three);
    const sim::PlayerTuning tuning;
    for (Side* s : {&a, &b}) {
        ASSERT_TRUE(s->simulation.Initialize(FlatGround()));
        s->simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
        s->state.position = glm::vec3(0.3f, kGround, 0.3f);
        s->character = s->simulation.Physics().CreateCharacter(sim::PlayerCharacterDesc(s->state.position, tuning));
        const std::array<glm::dvec3, 1> focus = {glm::dvec3(s->state.position)};
        s->simulation.Terrain().Update(focus, 12.0f);
        s->simulation.Terrain().Flush();
    }
    auto tick = [&tuning](Side& s, const sim::PlayerInput& in) {
        const std::array<glm::dvec3, 1> focus = {glm::dvec3(s.state.position)};
        s.simulation.UpdateStreaming(focus);
        sim::StepPlayer(s.simulation.Physics(), s.simulation.Terrain(), s.character, s.state, in, tuning, sim::PlayArea{}, s.simulation.FixedTimeStep());
        s.simulation.StepPhysics();
        s.simulation.Terrain().Flush();
    };
    float worst = 0.0f;
    for (int i = 0; i < 600; ++i) {
        tick(a, Script(i));
        tick(b, Script(i));
        worst = std::max(worst, glm::length(a.state.position - b.state.position));
    }
    EXPECT_LT(worst, 1.0e-4f);
    EXPECT_FALSE(a.state.flags & sim::PlayerFlag_Held);
    EXPECT_GT(glm::length(glm::vec2(a.state.position.x, a.state.position.z)), 2.0f);   // it went somewhere

    // B is restored from A's state every 30 ticks, then both go on with the same inputs.
    float worstReplay = 0.0f;
    for (int i = 600; i < 1200; ++i) {
        if (i % 30 == 0) {
            b.state = a.state;
            sim::RestorePlayer(b.simulation.Physics(), b.character, b.state);
        }
        tick(a, Script(i));
        tick(b, Script(i));
        worstReplay = std::max(worstReplay, glm::length(a.state.position - b.state.position));
    }
    EXPECT_LT(worstReplay, 0.02f);
    std::printf("Two simulations: %.2e m apart at most, %.2e m with a restore every 30 ticks\n", worst, worstReplay);
}

// WP1: the play area (sim::PlayArea, a session's play bounds less the capsule's radius). The feet
// stop at its edge the way they stop at a wall: the outward wish is cut before Jolt moves the
// character, so nothing is pushed back afterwards; sliding along the edge goes on; walking back is
// never held. Offline (the default, unbounded) nothing changes.
TEST(Player, ThePlayAreaStopsTheFeetAtItsEdgeAndOfflineHasNone) {
    Field f;
    ASSERT_TRUE(f.initialized);
    f.Bound(glm::vec2(-2.0f), glm::vec2(2.0f));
    f.Cook();
    for (int i = 0; i < 10; ++i) f.Tick(sim::PlayerInput{});
    ASSERT_TRUE(f.state.OnGround());
    const float east = -0.5f * std::numbers::pi_v<float>;
    int pushed = 0;
    for (int i = 0; i < 120; ++i) {
        const sim::PlayerStepResult r = f.Tick(Walk(east, true));
        EXPECT_FALSE(r.held);
        pushed += r.pushedBack ? 1 : 0;
        EXPECT_LE(f.state.position.x, 2.0f + 1.0e-6f);
        EXPECT_TRUE(f.state.OnGround()) << i;
    }
    EXPECT_NEAR(f.state.position.x, 2.0f, 2.0e-3f);
    EXPECT_NEAR(f.state.position.y, kGround, 0.03f);
    EXPECT_LE(f.state.velocity.x, 1.0e-3f);
    // Along the edge (north-east: half the wish goes out, half along -z): the feet slide along it.
    const float z0 = f.state.position.z;
    for (int i = 0; i < 30; ++i) f.Tick(Walk(-0.25f * std::numbers::pi_v<float>, true));
    EXPECT_NEAR(f.state.position.x, 2.0f, 2.0e-3f);
    EXPECT_LT(f.state.position.z, z0 - 2.0f);
    // Back west: nothing holds it.
    for (int i = 0; i < 60; ++i) EXPECT_FALSE(f.Tick(Walk(-east, true)).held);
    EXPECT_LT(f.state.position.x, -1.9f);
    EXPECT_GE(f.state.position.x, -2.0f - 1.0e-6f);
    std::printf("Play area: %d steps pushed back\n", pushed);

    // Offline: the same run passes x = 2 m.
    Field offline;
    ASSERT_TRUE(offline.initialized);
    EXPECT_FALSE(offline.area.Bounded());
    offline.Cook();
    for (int i = 0; i < 10; ++i) offline.Tick(sim::PlayerInput{});
    for (int i = 0; i < 120; ++i) offline.Tick(Walk(east, true));
    EXPECT_GT(offline.state.position.x, 10.0f);
}

// Review of the WP1 plan: where the ground falls away outward at the edge (a 45 degree ramp, a 1 m
// step down right under the edge), pressing against the edge must neither sink the feet into the
// ground nor make them bob or lift off: the wish is cut and the walls stop the rest.
TEST(Player, AtThePlayAreasEdgeAFallingGroundNeitherSinksNorBobsTheFeet) {
    for (const bool ramp : {true, false}) {
        Field f;
        ASSERT_TRUE(f.initialized);
        f.Bound(glm::vec2(-2.0f), glm::vec2(2.0f));
        // Ground top (voxels) of column x: the ramp falls 45 degrees from x = 1 m to 4 m; the step
        // drops 1 m at x = 2 m, right under the edge of the area.
        auto top = [ramp](int x) { return ramp ? kGroundVoxels - std::clamp(x - 7, 0, 24) : (x >= 16 ? kGroundVoxels - 8 : kGroundVoxels); };
        for (int x = 8; x < 40; ++x)
            if (top(x) < kGroundVoxels) f.simulation.World().FillBox({x, top(x), -40}, {x + 1, kGroundVoxels, 40}, 0);
        f.Cook();
        for (int i = 0; i < 10; ++i) f.Tick(sim::PlayerInput{});
        ASSERT_TRUE(f.state.OnGround());
        float worstBelow = 0.0f, worstBob = 0.0f, worstStep = 0.0f, previousY = f.state.position.y;
        int pressing = 0, airborne = 0, pushed = 0;
        for (int i = 0; i < 150; ++i) {
            const sim::PlayerStepResult r = f.Tick(Walk(-0.5f * std::numbers::pi_v<float>, false));
            EXPECT_FALSE(r.held);
            pushed += r.pushedBack ? 1 : 0;
            const glm::vec3 p = f.state.position;
            EXPECT_LE(p.x, 2.0f + 1.0e-6f);
            worstStep = std::max(worstStep, std::abs(p.y - previousY));
            // The lowest ground under the capsule's footprint: the feet never go below it by a voxel.
            const int lo = static_cast<int>(std::floor((p.x - f.tuning.radius) / kVoxel));
            const int hi = static_cast<int>(std::floor((p.x + f.tuning.radius) / kVoxel));
            int ground = kGroundVoxels;
            for (int x = lo; x <= hi; ++x) ground = std::min(ground, top(x));
            worstBelow = std::max(worstBelow, static_cast<float>(ground) * kVoxel - p.y);
            if (p.x > 2.0f - 0.01f) {
                // The first ticks at the edge finish the step down the voxel stairs under it.
                if (pressing > 2) worstBob = std::max(worstBob, std::abs(p.y - previousY));
                airborne += f.state.OnGround() ? 0 : 1;
                ++pressing;
            }
            previousY = p.y;
        }
        std::printf("%s: %d ticks pressing at the edge, %d airborne, %d pushed back, bob %.4f m (any tick %.4f m), feet %.4f m below "
                    "the lowest ground under them at worst, end (%.3f, %.3f)\n",
                    ramp ? "Ramp" : "Step", pressing, airborne, pushed, static_cast<double>(worstBob), static_cast<double>(worstStep),
                    static_cast<double>(worstBelow), static_cast<double>(f.state.position.x), static_cast<double>(f.state.position.y));
        EXPECT_GT(pressing, 60);
        EXPECT_LT(worstBelow, kVoxel);
        EXPECT_LT(worstBob, 0.01f);
        EXPECT_LE(worstStep, kVoxel);
        if (ramp) EXPECT_EQ(airborne, 0);
        // Along the edge (south, -z): the feet move on, the edge still holds them.
        const float z0 = f.state.position.z;
        for (int i = 0; i < 60; ++i) {
            f.Tick(Walk(-0.25f * std::numbers::pi_v<float>, false));
            EXPECT_LE(f.state.position.x, 2.0f + 1.0e-6f);
        }
        std::printf("%s: along the edge %.3f m in 60 ticks\n", ramp ? "Ramp" : "Step", static_cast<double>(z0 - f.state.position.z));
        EXPECT_LT(f.state.position.z, z0 - 1.5f);
        // And back: nothing holds it.
        for (int i = 0; i < 60; ++i) EXPECT_FALSE(f.Tick(Walk(0.5f * std::numbers::pi_v<float>, false)).held);
        EXPECT_LT(f.state.position.x, 0.0f);
    }
}

// Review of WP1: a face steeper than maxSlopeDegrees that falls outward across the edge (a crater
// wall a cast leaves). Jolt slid the feet down and out by more than the 1 cm StepPlayer took back,
// so it undid the whole move: the same position and velocity, so the next tick slid the same way and
// was undone again - the player hovered there for good (141 ticks in a row on the 4:1 face). Now the
// walls of the play area stop the capsule: the feet go down the face against the edge, never below
// the ground, never frozen in the air.
TEST(Player, AtThePlayAreasEdgeASteepFaceNeitherHoldsNorSinksTheFeet) {
    for (const int drop : {2, 4}) {   // voxels down per voxel: about 63 and 76 degrees
        Field f;
        ASSERT_TRUE(f.initialized);
        f.Bound(glm::vec2(-2.0f), glm::vec2(2.0f));
        // Ground top (voxels) of column x: the face falls from x = 1.5 m, 6 m down to a floor.
        auto top = [drop](int x) { return kGroundVoxels - std::min(48, drop * std::max(0, x - 11)); };
        for (int x = 12; x < 48; ++x) f.simulation.World().FillBox({x, top(x), -40}, {x + 1, kGroundVoxels, 40}, 0);
        f.Cook();
        for (int i = 0; i < 10; ++i) f.Tick(sim::PlayerInput{});
        ASSERT_TRUE(f.state.OnGround());
        float worstBelow = 0.0f;
        // Frozen in the air: off the ground, and the feet did not move this tick.
        int pushed = 0, frozenInARow = 0, worstInARow = 0;
        auto tick = [&](const sim::PlayerInput& in) {
            const glm::vec3 before = f.state.position;
            const sim::PlayerStepResult r = f.Tick(in);
            EXPECT_FALSE(r.held);
            pushed += r.pushedBack ? 1 : 0;
            const bool frozen = !f.state.OnGround() && f.state.position == before;
            frozenInARow = frozen ? frozenInARow + 1 : 0;
            worstInARow = std::max(worstInARow, frozenInARow);
            const glm::vec3 p = f.state.position;
            EXPECT_LE(p.x, 2.0f + 1.0e-6f);
            const int lo = static_cast<int>(std::floor((p.x - f.tuning.radius) / kVoxel));
            const int hi = static_cast<int>(std::floor((p.x + f.tuning.radius) / kVoxel));
            int ground = kGroundVoxels;
            for (int x = lo; x <= hi; ++x) ground = std::min(ground, top(x));
            worstBelow = std::max(worstBelow, static_cast<float>(ground) * kVoxel - p.y);
        };
        // Run east into the edge, over the top of the face.
        for (int i = 0; i < 60; ++i) tick(Walk(-0.5f * std::numbers::pi_v<float>, true));
        // Let go: the feet come to rest against the edge, on the face, not above it.
        for (int i = 0; i < 120; ++i) tick(sim::PlayerInput{});
        const glm::vec3 rest = f.state.position;
        int highest = 0;
        for (int x = static_cast<int>(std::floor((rest.x - f.tuning.radius) / kVoxel));
             x <= static_cast<int>(std::floor((rest.x + f.tuning.radius) / kVoxel)); ++x)
            highest = std::max(highest, top(x));
        const float above = rest.y - static_cast<float>(highest) * kVoxel;
        std::printf("Face %d:1: rests at (%.3f, %.3f), %.3f m above the highest ground under it, velocity y %.3f, on the ground %d, "
                    "%d pushed back, frozen in the air %d ticks in a row at worst, feet %.4f m below the lowest ground under them at worst\n",
                    drop, static_cast<double>(rest.x), static_cast<double>(rest.y), static_cast<double>(above),
                    static_cast<double>(f.state.velocity.y), f.state.OnGround() ? 1 : 0, pushed, worstInARow, static_cast<double>(worstBelow));
        EXPECT_LT(worstInARow, 2);
        EXPECT_LT(above, 0.05f);
        EXPECT_LT(std::abs(f.state.velocity.y), 0.5f);
        EXPECT_LT(worstBelow, kVoxel);
        // Walk back in: a 2:1 face is a staircase the character climbs (0.25 m risers under its
        // 0.35 m step); a 4:1 face is a pit wall it does not.
        for (int i = 0; i < 120; ++i) tick(Walk(0.5f * std::numbers::pi_v<float>, true));
        std::printf("Face %d:1: walking back ends at (%.3f, %.3f)\n", drop, static_cast<double>(f.state.position.x),
                    static_cast<double>(f.state.position.y));
        EXPECT_LT(worstInARow, 2);
        EXPECT_LT(worstBelow, kVoxel);
        if (drop == 2) EXPECT_LT(f.state.position.x, 0.0f);
    }
}

// sim::PlayAreaOf: the play bounds less the radius, and its reach (PlayerReach) a chunk inside the
// server's window at every session voxel size, where the gate finds colliders.
TEST(Player, PlayAreaOfARegionKeepsTheReachInsideTheWindow) {
    for (const float voxelSize : {0.1f, 0.125f, 0.15f}) {
        sim::RegionDesc region;
        region.templateId = sim::RegionTemplateId::Empty;
        region.playMinChunk = {-4, -5};
        region.playMaxChunk = {3, 2};
        region.heightRange = {0.0f, 32.0f};
        region.generator = sim::RegionGenerator::Flat;
        region.flatGroundVoxels = 64;
        region.terrain.voxelSize = voxelSize;
        {
            voxel::MaterialLibrary scratch;
            region.terrain.materials = voxel::RegisterDefaultWorldMaterials(scratch);
        }
        // The game builds a session at 0.125 m only; the play area's rule is the same at every size.
        if (voxelSize == voxel::kDefaultVoxelSize) ASSERT_TRUE(sim::IsValid(region));
        const sim::PlayerTuning tuning;
        const sim::PlayArea area = sim::PlayAreaOf(region, tuning);
        const float chunk = 32.0f * voxelSize;
        EXPECT_TRUE(area.Bounded());
        EXPECT_FLOAT_EQ(area.min.x, -4.0f * chunk + 0.3f);
        EXPECT_FLOAT_EQ(area.min.y, -5.0f * chunk + 0.3f);
        EXPECT_FLOAT_EQ(area.max.x, 3.0f * chunk - 0.3f);
        EXPECT_FLOAT_EQ(area.max.y, 2.0f * chunk - 0.3f);

        sim::SimulationConfig config = PlayerConfig();
        config.chunkCapacity = sim::RegionChunkCapacity(region);
        config.world = sim::RegionWorldConfig(region, config.world);
        sim::Simulation simulation(config);
        ASSERT_TRUE(simulation.Initialize(sim::MakeRegionGenerator(region, region.terrain.materials)));
        simulation.World().LoadBlocking(sim::RegionWindowFocus(region));
        ASSERT_TRUE(sim::WindowIsRegions(simulation.World(), region));
        const glm::vec3 windowMin = glm::vec3(sim::RegionWindowMinChunk(region)) * chunk;
        const glm::vec3 windowMax = windowMin + glm::vec3(sim::RegionWindowSize(region)) * chunk;
        const float y = 64.0f * voxelSize;
        for (const glm::vec2 corner : {area.min, area.max, glm::vec2(area.min.x, area.max.y), glm::vec2(area.max.x, area.min.y)}) {
            const glm::vec3 feet(corner.x, y, corner.y);
            const math::AABB reach = sim::PlayerReach(feet, tuning);
            EXPECT_GE(reach.min.x, windowMin.x + chunk) << voxelSize;
            EXPECT_GE(reach.min.z, windowMin.z + chunk) << voxelSize;
            EXPECT_LE(reach.max.x, windowMax.x - chunk) << voxelSize;
            EXPECT_LE(reach.max.z, windowMax.z - chunk) << voxelSize;
            simulation.Terrain().FlushBox(reach);
            EXPECT_TRUE(simulation.Terrain().HasCollider(sim::PlayerBounds(feet, tuning))) << voxelSize << " at " << corner.x << ", " << corner.y;
        }
    }
}

TEST(Player, PlayBoundsOfARegionAreItsChunkBounds) {
    // [wp-5]: what the client draws is the play bounds themselves; the feet area is 0.3 m inside.
    for (const float voxelSize : {0.1f, 0.125f, 0.15f}) {
        sim::RegionDesc region;
        region.templateId = sim::RegionTemplateId::Empty;
        region.playMinChunk = {-4, -5};
        region.playMaxChunk = {3, 2};
        region.heightRange = {0.0f, 32.0f};
        region.generator = sim::RegionGenerator::Flat;
        region.flatGroundVoxels = 64;
        region.terrain.voxelSize = voxelSize;
        {
            voxel::MaterialLibrary scratch;
            region.terrain.materials = voxel::RegisterDefaultWorldMaterials(scratch);
        }
        // The game builds a session at 0.125 m only; the play area's rule is the same at every size.
        if (voxelSize == voxel::kDefaultVoxelSize) ASSERT_TRUE(sim::IsValid(region));
        const sim::PlayArea b = sim::PlayBoundsOf(region);
        const float chunk = 32.0f * voxelSize;
        EXPECT_TRUE(b.Bounded());
        EXPECT_FLOAT_EQ(b.min.x, -4.0f * chunk);
        EXPECT_FLOAT_EQ(b.min.y, -5.0f * chunk);
        EXPECT_FLOAT_EQ(b.max.x, 3.0f * chunk);
        EXPECT_FLOAT_EQ(b.max.y, 2.0f * chunk);
        EXPECT_NEAR(sim::PlayAreaOf(region, sim::PlayerTuning{}).min.x, b.min.x + 0.3f, 1.0e-5f);
        EXPECT_NEAR(sim::PlayAreaOf(region, sim::PlayerTuning{}).max.y, b.max.y - 0.3f, 1.0e-5f);
    }
}

TEST(Player, DistanceToThePlayAreaEdge) {
    // [wp-5]: the HUD hint's distance (presentation only).
    sim::PlayArea a;
    a.min = {-10.0f, -20.0f};
    a.max = {10.0f, 20.0f};
    EXPECT_FLOAT_EQ(sim::DistanceToPlayAreaEdge(a, {0.0f, 0.0f}), 10.0f);
    EXPECT_FLOAT_EQ(sim::DistanceToPlayAreaEdge(a, {9.0f, 0.0f}), 1.0f);
    EXPECT_FLOAT_EQ(sim::DistanceToPlayAreaEdge(a, {0.0f, 19.5f}), 0.5f);
    EXPECT_FLOAT_EQ(sim::DistanceToPlayAreaEdge(a, {-9.75f, 19.0f}), 0.25f);
    EXPECT_FLOAT_EQ(sim::DistanceToPlayAreaEdge(a, {11.0f, 0.0f}), -1.0f);
    EXPECT_FLOAT_EQ(sim::DistanceToPlayAreaEdge(a, {0.0f, -25.0f}), -5.0f);
    EXPECT_TRUE(std::isinf(sim::DistanceToPlayAreaEdge(sim::PlayArea{}, {0.0f, 0.0f})));
}

// Zones, push and the dash (docs/design/magic.md "PlayerState, StepPlayer and the physics call"):
// integers from feet quantised to q, at the tick being stepped.
namespace {
    constexpr double kQPerMetre = 16.0 / kVoxel;

    glm::ivec3 MetresToQ(const glm::vec3& m) {
        return {static_cast<int>(std::llround(m.x * kQPerMetre)), static_cast<int>(std::llround(m.y * kQPerMetre)),
                static_cast<int>(std::llround(m.z * kQPerMetre))};
    }

    sim::Zone SphereImpulse(uint16_t id, const glm::ivec3& centreQ, uint16_t radiusQ, int16_t out, int16_t up, uint32_t start) {
        sim::Zone z;
        z.zoneId = id;
        z.kind = sim::ZoneKind::Impulse;
        z.shape.kind = voxel::kShapeSphere;
        z.shape.a = centreQ;
        z.shape.radiusQ = radiusQ;
        z.startTick = start;
        z.strength[0] = out;
        z.strength[1] = up;
        return z;
    }

    /// The push one ApplyZones gives a player standing at `feet` (metres) at `tick`.
    std::array<int16_t, 3> PushAt(const sim::ZoneSet& set, const glm::vec3& feet, uint32_t tick, uint8_t teamBit = 1) {
        sim::PlayerState s;
        s.position = feet;
        sim::ApplyZones(s, sim::PlayerZones{&set, nullptr, tick, teamBit}, sim::PlayerTuning{});
        return {s.push[0], s.push[1], s.push[2]};
    }

    void Settle(Field& f) {
        f.Cook();
        for (int i = 0; i < 10; ++i) f.Tick(sim::PlayerInput{});
    }
}

TEST(Player, PushDecaysToZeroInBoundedTicks) {
    Field f;
    ASSERT_TRUE(f.initialized);
    Settle(f);
    ASSERT_TRUE(f.state.OnGround());
    f.state.push[0] = 1500;
    const float x0 = f.state.position.x;
    int ticks = 0;
    while (f.state.push[0] != 0 && ticks < 100) {
        f.Tick(sim::PlayerInput{});   // no zones: the push still decays
        ++ticks;
    }
    EXPECT_LE(ticks, 34) << "1500 / 45 rounded up";
    const float moved = f.state.position.x - x0;
    EXPECT_GT(moved, 1.5f);
    EXPECT_LT(moved, 4.5f);   // (15 m/s)^2 / (2 * 27 m/s^2) = 4.2 m
    EXPECT_EQ(f.state.push[1], 0);
    EXPECT_EQ(f.state.push[2], 0);
}

TEST(Player, ZonesAreEvaluatedInZoneOrderFromQuantisedFeet) {
    sim::ZoneSet set;
    // Inserted in reverse id order; both start at tick 50.
    ASSERT_TRUE(set.Insert(SphereImpulse(7, {1408, 1600, 1280}, 256, 900, 0, 50)));
    ASSERT_TRUE(set.Insert(SphereImpulse(4, {1280, 1536, 1280}, 256, 600, 200, 50)));
    ASSERT_EQ(set.All()[0].zoneId, 4);
    // Feet (10.3, 12, 10.2) m = (1318, 1536, 1306) q. By hand, in id order:
    // zone 4: d = (38, 0, 26), len 46, f = 600 * 210 / 256 = 492: x 38 * 492 / 46 = 406, z 26 * 492 / 46 = 278, up 200 * 210 / 256 = 164.
    // zone 7: d = (-90, -64, 26), len 113, f = 900 * 143 / 256 = 502: x -90 * 502 / 113 = -399, z 26 * 502 / 113 = 115.
    const std::array<int16_t, 3> push = PushAt(set, {10.3f, 12.0f, 10.2f}, 50);
    EXPECT_EQ(push, (std::array<int16_t, 3>{7, 164, 393}));
    // Feet 0.1 mm away quantise to the same q: the same push.
    EXPECT_EQ(PushAt(set, {10.3001f, 12.0f, 10.2001f}, 50), push);
}

TEST(Player, ZoneEdgeAndCentreAreContinuous) {
    sim::ZoneSet set;
    const glm::ivec3 c(1280, 1536, 1280);
    const int R = 256;   // 2 m: the dead radius is 32 q
    ASSERT_TRUE(set.Insert(SphereImpulse(1, c, static_cast<uint16_t>(R), 600, 0, 10)));
    const auto feetAt = [&c](int k) {
        return glm::vec3(static_cast<float>((c.x + k) / kQPerMetre), static_cast<float>(c.y / kQPerMetre), static_cast<float>(c.z / kQPerMetre));
    };
    std::array<int16_t, 3> last = PushAt(set, feetAt(-48), 10);
    int worst = 0;
    for (int k = -47; k <= 48; ++k) {
        const std::array<int16_t, 3> p = PushAt(set, feetAt(k), 10);
        worst = std::max(worst, std::abs(p[0] - last[0]) + std::abs(p[2] - last[2]));
        last = p;
    }
    EXPECT_LE(worst, 30) << "across the dead radius, 1 q steps";
    EXPECT_EQ(PushAt(set, feetAt(0), 10)[0], 0) << "nothing at the centre";
    EXPECT_GT(PushAt(set, feetAt(1), 10)[0], 0);
    EXPECT_LT(PushAt(set, feetAt(-1), 10)[0], 0);
    // At the rim it falls to 0.
    EXPECT_LE(std::abs(PushAt(set, feetAt(R - 1), 10)[0]), 10);
    EXPECT_EQ(PushAt(set, feetAt(R), 10)[0], 0);
    for (int k = R - 20; k < R; ++k) EXPECT_LE(std::abs(PushAt(set, feetAt(k + 1), 10)[0] - PushAt(set, feetAt(k), 10)[0]), 30);
}

TEST(Player, ImpulseActsOnlyOnItsStartTickAndOnlyOnItsTeams) {
    sim::ZoneSet set;
    sim::Zone z = SphereImpulse(1, {1280, 1536, 1280}, 256, 900, 300, 20);
    z.teamMask = 0b10;
    ASSERT_TRUE(set.Insert(z));
    const glm::vec3 feet(10.5f, 12.0f, 10.0f);
    EXPECT_EQ(PushAt(set, feet, 20, 1u << 0), (std::array<int16_t, 3>{0, 0, 0})) << "team 0 untouched";
    const std::array<int16_t, 3> hit = PushAt(set, feet, 20, 1u << 1);
    EXPECT_GT(hit[0], 0);
    EXPECT_GT(hit[1], 0);
    EXPECT_EQ(hit[2], 0);
    EXPECT_EQ(PushAt(set, feet, 21, 1u << 1), (std::array<int16_t, 3>{0, 0, 0})) << "the tick after its start adds nothing";
    EXPECT_EQ(PushAt(set, feet, 19, 1u << 1), (std::array<int16_t, 3>{0, 0, 0}));
}

TEST(Player, AShovePushesAlongItsAxis) {
    // A capsule from (10, 12.5, 10) to (13, 12.5, 10) m, r 1 m; the feet (11, 12, 10.4) m are 0.5 m below
    // and 0.4 m beside its axis. Nearest axis point (1408, 1600, 1280), d = (0, -64, 51), len 81.
    sim::Zone z;
    z.zoneId = 1;
    z.shape.kind = voxel::kShapeCapsule;
    z.shape.a = MetresToQ({10.0f, 12.5f, 10.0f});
    z.shape.b = MetresToQ({13.0f, 12.5f, 10.0f});
    z.shape.radiusQ = 128;
    z.startTick = 5;
    z.strength[0] = 1200;
    z.strength[1] = 300;
    const glm::vec3 feet(11.0f, 12.0f, 10.4f);

    z.kind = sim::ZoneKind::Shove;
    sim::ZoneSet shove;
    ASSERT_TRUE(shove.Insert(z));
    // Along the axis: 1200 * 47 / 128 = 440, up 300 * 47 / 128 = 110, nothing across it.
    EXPECT_EQ(PushAt(shove, feet, 5), (std::array<int16_t, 3>{440, 110, 0}));

    // The same capsule as an Impulse pushes away from its axis instead (the shove of a dash).
    z.kind = sim::ZoneKind::Impulse;
    sim::ZoneSet impulse;
    ASSERT_TRUE(impulse.Insert(z));
    const std::array<int16_t, 3> aside = PushAt(impulse, feet, 5);
    EXPECT_EQ(aside[0], 0);
    EXPECT_GT(aside[2], 0);
    EXPECT_EQ(aside[1], 110);

    // A player stepped through the Shove moves along +x.
    Field f({11.0f, kGround, 10.4f});
    ASSERT_TRUE(f.initialized);
    Settle(f);
    z.kind = sim::ZoneKind::Shove;
    z.shape.a = MetresToQ({10.0f, kGround + 0.5f, 10.0f});
    z.shape.b = MetresToQ({13.0f, kGround + 0.5f, 10.0f});
    z.startTick = f.simulation.Tick();
    ASSERT_TRUE(f.simulation.Zones().Insert(z));
    const glm::vec3 start = f.state.position;
    for (int i = 0; i < 30; ++i) f.ZoneTick(sim::PlayerInput{});
    EXPECT_GT(f.state.position.x - start.x, 0.5f);
    EXPECT_NEAR(f.state.position.z, start.z, 1.0e-3f);
}

TEST(Player, LiftCarriesAPlayerToTheTopAndHovers) {
    Field f;
    ASSERT_TRUE(f.initialized);
    Settle(f);
    ASSERT_TRUE(f.state.OnGround());
    const glm::vec3 start = f.state.position;
    // An Updraft column: r 1 m, 6 m tall from the hit voxel (the top voxel of the ground, so the
    // standing feet, a hair under the surface, are inside it), 9 m/s, 90 ticks.
    sim::Zone z;
    z.zoneId = 3;
    z.kind = sim::ZoneKind::Lift;
    z.shape.kind = voxel::kShapeCylinder;
    z.shape.a = MetresToQ({start.x, kGround - kVoxel + 3.0f, start.z});
    z.shape.radiusQ = 128;
    z.shape.halfHeightQ = 384;
    z.startTick = f.simulation.Tick();
    z.duration = 90;
    z.strength[0] = 900;
    ASSERT_TRUE(f.simulation.Zones().Insert(z));
    bool lifted = false;
    for (int i = 0; i < 90; ++i) {
        f.ZoneTick(sim::PlayerInput{});
        lifted = lifted || (f.state.status & sim::PlayerStatus_Lifted) != 0;
    }
    EXPECT_TRUE(lifted);
    EXPECT_TRUE(f.state.status & sim::PlayerStatus_Lifted);
    const float height = f.state.position.y - start.y;
    EXPECT_GT(height, 5.0f);
    EXPECT_LT(height, 6.2f);
    // The zone has ended: the player falls and lands, and Lifted is cleared on the ground.
    for (int i = 0; i < 150; ++i) f.ZoneTick(sim::PlayerInput{});
    EXPECT_TRUE(f.state.OnGround());
    EXPECT_NEAR(f.state.position.y, kGround, 0.03f);
    EXPECT_FALSE(f.state.status & sim::PlayerStatus_Lifted);
}

namespace {
    /// A climb volume over the feet: 1 m square around (x, z), from 1 m under the ground to `top` metres over it.
    sim::ClimbVolume ClimbOver(glm::vec3 feet, float top) {
        const int q = static_cast<int>(16.0f / kVoxel);
        sim::ClimbVolume v;
        v.minQ = glm::ivec3(std::lround((feet.x - 0.5f) * q), std::lround((kGround - 1.0f) * q), std::lround((feet.z - 0.5f) * q));
        v.maxQ = glm::ivec3(std::lround((feet.x + 0.5f) * q), std::lround((kGround + top) * q), std::lround((feet.z + 0.5f) * q));
        return v;
    }
    sim::PlayerInput ClimbInput(int8_t moveZ, uint8_t buttons = 0) {
        sim::PlayerInput in;
        in.moveZ = moveZ;
        in.buttons = buttons;
        return in;
    }
}

// [mech-5] mechanisms.md "Climbing: [mech-5] as built": forward in a climb volume grabs and climbs at 2 m/s with no
// horizontal move, nothing hangs still, the top holds, back climbs down at 3 m/s and the ground lets go.
TEST(Player, ForwardInAClimbVolumeClimbsHangsAndClimbsDown) {
    Field f;
    ASSERT_TRUE(f.initialized);
    Settle(f);
    ASSERT_TRUE(f.state.OnGround());
    const glm::vec3 start = f.state.position;
    f.climbs.push_back(ClimbOver(start, 4.0f));
    const int second = static_cast<int>(std::lround(1.0f / f.simulation.FixedTimeStep()));
    for (int i = 0; i < second; ++i) f.ZoneTick(ClimbInput(127));
    EXPECT_TRUE(f.state.flags & sim::PlayerFlag_Climbing);
    EXPECT_NEAR(f.state.position.y - start.y, 2.0f, 0.1f) << "2 m/s up";
    EXPECT_NEAR(f.state.position.x, start.x, 1e-3f) << "no horizontal move on the rope";
    EXPECT_NEAR(f.state.position.z, start.z, 1e-3f);
    const float hang = f.state.position.y;
    for (int i = 0; i < 30; ++i) f.ZoneTick(ClimbInput(0));
    EXPECT_TRUE(f.state.flags & sim::PlayerFlag_Climbing);
    EXPECT_NEAR(f.state.position.y, hang, 0.005f) << "nothing held: it hangs still";
    for (int i = 0; i < 3 * second; ++i) f.ZoneTick(ClimbInput(127));
    EXPECT_TRUE(f.state.flags & sim::PlayerFlag_Climbing);
    EXPECT_LE(f.state.position.y, kGround + 4.0f + 0.05f) << "the top of the volume holds the feet";
    EXPECT_GE(f.state.position.y, kGround + 4.0f - 0.05f);
    for (int i = 0; i < 2 * second; ++i) f.ZoneTick(ClimbInput(-127));
    EXPECT_TRUE(f.state.OnGround());
    EXPECT_FALSE(f.state.flags & sim::PlayerFlag_Climbing) << "back on the ground lets go";
    EXPECT_NEAR(f.state.position.y, kGround, 0.03f);
}

TEST(Player, AJumpLetsGoOfTheRopeAndALeftVolumeDropsTheClimber) {
    Field f;
    ASSERT_TRUE(f.initialized);
    Settle(f);
    const glm::vec3 start = f.state.position;
    f.climbs.push_back(ClimbOver(start, 4.0f));
    for (int i = 0; i < 60; ++i) f.ZoneTick(ClimbInput(127));
    ASSERT_TRUE(f.state.flags & sim::PlayerFlag_Climbing);
    const float high = f.state.position.y;
    f.ZoneTick(ClimbInput(127, sim::PlayerButton_Jump));
    f.ZoneTick(ClimbInput(0));
    EXPECT_FALSE(f.state.flags & sim::PlayerFlag_Climbing);
    EXPECT_GT(f.state.velocity.y, 0.0f) << "a kick up";
    for (int i = 0; i < 20; ++i) f.ZoneTick(ClimbInput(0));
    EXPECT_GT(std::hypot(f.state.position.x - start.x, f.state.position.z - start.z), 0.3f) << "pushed away from the look";
    for (int i = 0; i < 120; ++i) f.ZoneTick(ClimbInput(0));
    EXPECT_TRUE(f.state.OnGround());
    // Grab again, then the volume ends (a cut rope's cut tick): the climber falls.
    for (int i = 0; i < 60; ++i) f.ZoneTick(ClimbInput(0));
    f.state.position = start;
    f.simulation.Physics().SetCharacterState(f.character, start, glm::vec3(0.0f));
    for (int i = 0; i < 60; ++i) f.ZoneTick(ClimbInput(127));
    ASSERT_TRUE(f.state.flags & sim::PlayerFlag_Climbing);
    EXPECT_GT(f.state.position.y, kGround + 1.0f);
    f.climbs[0].endTick = f.simulation.Tick();
    f.ZoneTick(ClimbInput(127));
    EXPECT_FALSE(f.state.flags & sim::PlayerFlag_Climbing);
    for (int i = 0; i < 120; ++i) f.ZoneTick(ClimbInput(127));
    EXPECT_TRUE(f.state.OnGround());
    EXPECT_LT(high, kGround + 4.1f);
}

TEST(Player, AClimbReplayedGivesTheSameStates) {
    std::vector<glm::vec3> runs[2];
    for (auto& run : runs) {
        Field f;
        ASSERT_TRUE(f.initialized);
        Settle(f);
        f.climbs.push_back(ClimbOver(f.state.position, 3.0f));
        for (int i = 0; i < 200; ++i) {
            const int8_t z = static_cast<int8_t>(i % 70 < 40 ? 127 : (i % 70 < 55 ? 0 : -127));
            f.ZoneTick(ClimbInput(z, i == 150 ? sim::PlayerButton_Jump : 0));
            run.push_back(f.state.position);
        }
    }
    ASSERT_EQ(runs[0].size(), runs[1].size());
    for (size_t i = 0; i < runs[0].size(); ++i) EXPECT_EQ(runs[0][i], runs[1][i]) << i;
}

TEST(Player, KnockbackStopsAtThePlayArea) {
    Field f({1.7f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    f.Bound(glm::vec2(-2.0f), glm::vec2(2.0f));
    Settle(f);
    ASSERT_TRUE(f.state.OnGround());
    // An outward (+x) Impulse 0.7 m behind the player: 900 * (256 - 90) / 256 = 583 cm/s.
    ASSERT_TRUE(f.simulation.Zones().Insert(SphereImpulse(1, MetresToQ({1.0f, kGround, 0.3f}), 256, 900, 0, f.simulation.Tick())));
    bool cut = false;
    for (int i = 0; i < 60; ++i) {
        const int16_t before = f.state.push[0];
        f.ZoneTick(sim::PlayerInput{});
        EXPECT_LE(f.state.position.x, 2.0f + 1.0e-6f) << i;
        if (i == 0) EXPECT_GT(f.state.push[0], 500);
        // A push that reaches 0 from above the ground decay was cut at the edge.
        if (before > f.tuning.pushDecayGround && f.state.push[0] == 0) cut = true;
    }
    EXPECT_TRUE(cut);
    EXPECT_EQ(f.state.push[0], 0);
    EXPECT_NEAR(f.state.position.x, 2.0f, 2.0e-3f);
}

TEST(Player, ADashOnFlatGroundCoversEightMetresIn18Ticks) {
    Field f({-4.0f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    Settle(f);
    ASSERT_TRUE(f.state.OnGround());

    sim::PlayerState rooted = f.state;
    rooted.rootLeft = 3;
    EXPECT_FALSE(sim::StartDash(rooted, {1.0f, 0.0f, 0.0f}));
    EXPECT_EQ(rooted.dashLeft, 0);
    sim::PlayerState straightUp = f.state;
    EXPECT_FALSE(sim::StartDash(straightUp, {0.0f, 1.0f, 0.0f})) << "no horizontal direction";

    ASSERT_TRUE(sim::StartDash(f.state, {2.0f, -0.7f, 0.0f}));   // the pitch is ignored
    EXPECT_EQ(f.state.dashLeft, sim::kDashTicks);
    EXPECT_EQ(f.state.dashDir[0], 127);
    EXPECT_EQ(f.state.dashDir[1], 0);
    const glm::vec3 start = f.state.position;
    for (int i = 0; i < sim::kDashTicks; ++i) {
        EXPECT_GT(f.state.dashLeft, 0) << i;
        f.ZoneTick(sim::PlayerInput{});
    }
    EXPECT_EQ(f.state.dashLeft, 0);
    EXPECT_NEAR(f.state.position.x - start.x, 8.0f, 0.5f);
    EXPECT_NEAR(f.state.position.z, start.z, 1.0e-3f);
    EXPECT_NEAR(f.state.position.y, kGround, 0.03f);
    // The carry: 4 m/s along the dash, decaying as a knockback does.
    EXPECT_EQ(f.state.push[0], sim::kDashEndPushCmS);
    EXPECT_EQ(f.state.push[2], 0);
    for (int i = 0; i < 20; ++i) f.ZoneTick(sim::PlayerInput{});
    EXPECT_EQ(f.state.push[0], 0);
}

TEST(Player, ADashStopsAtAWallAndKeepsItsCarry) {
    Field f({-1.0f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    // A stone wall with its face at x = 3 m, 3 m tall, 6 m wide.
    f.simulation.World().FillBox({24, kGroundVoxels, -24}, {28, kGroundVoxels + 24, 24}, f.simulation.WorldMaterialIds().stone);
    Settle(f);
    ASSERT_TRUE(f.state.OnGround());
    ASSERT_TRUE(sim::StartDash(f.state, {1.0f, 0.0f, 0.0f}));
    int ticks = 0;
    while (f.state.dashLeft > 0 && ticks < 30) {
        f.ZoneTick(sim::PlayerInput{});
        ++ticks;
    }
    EXPECT_LT(ticks, sim::kDashTicks) << "the wall ended the dash";
    EXPECT_LT(f.state.position.x, 3.0f - f.tuning.radius + 0.02f);
    EXPECT_GT(f.state.position.x, 3.0f - f.tuning.radius - 0.1f);
    EXPECT_EQ(f.state.push[0], sim::kDashEndPushCmS) << "the carry is kept";
    // It presses on the wall and decays; nothing passes the wall.
    for (int i = 0; i < 15; ++i) {
        f.ZoneTick(sim::PlayerInput{});
        EXPECT_LT(f.state.position.x, 3.0f - f.tuning.radius + 0.02f);
    }
    EXPECT_EQ(f.state.push[0], 0);
}

// The replay rule: a dash and a zone stepped again from a restored state, each step with its own tick,
// give the same states bit for bit.
TEST(Player, ADashAndAZoneReplayedGiveTheSameStates) {
    Field f({-4.0f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    Settle(f);
    const std::array<glm::dvec3, 2> focus = {glm::dvec3(-4.0, kGround, 0.3), glm::dvec3(4.0, kGround, 0.3)};
    f.simulation.Terrain().Update(focus, 12.0f);
    f.simulation.Terrain().Flush();

    const uint32_t base = 1000;
    // A shove beside the path, on the 9th tick of the dash.
    ASSERT_TRUE(f.simulation.Zones().Insert(SphereImpulse(9, MetresToQ({-0.5f, kGround, -0.5f}), 256, 700, 150, base + 8)));
    const auto step = [&f](uint32_t tick) {
        f.simulation.Terrain().FlushBox(sim::PlayerReach(f.state.position, f.tuning));
        const sim::PlayerZones zones{&f.simulation.Zones(), &f.simulation.World(), tick, 1};
        sim::StepPlayer(f.simulation.Physics(), f.simulation.Terrain(), f.character, f.state, sim::PlayerInput{}, f.tuning, f.area, zones,
                        f.simulation.FixedTimeStep());
        f.simulation.StepPhysics();
    };
    ASSERT_TRUE(sim::StartDash(f.state, {1.0f, 0.0f, 0.0f}));
    std::vector<sim::PlayerState> recorded(30);
    for (uint32_t k = 0; k < 30; ++k) {
        step(base + k);
        recorded[k] = f.state;
    }
    EXPECT_NE(recorded[8].push[2], 0) << "the zone acted";
    EXPECT_EQ(recorded[17].dashLeft, 0);

    f.state = recorded[3];
    sim::RestorePlayer(f.simulation.Physics(), f.character, f.state);
    for (uint32_t k = 4; k < 30; ++k) {
        step(base + k);
        EXPECT_EQ(f.state, recorded[k]) << "replayed tick " << k;
    }
}

TEST(Player, CastCooldownFollowsTheSlow) {
    sim::PlayerTuning t;
    sim::PlayerState s;
    EXPECT_EQ(sim::CastCooldownFor(s, t), t.castCooldownTicks);
    s.slowQ = 6;
    EXPECT_EQ(sim::CastCooldownFor(s, t), t.castCooldownTicks * 19 / 16);
    EXPECT_TRUE(sim::TakeCast(s, sim::PlayerButton_Cast, t));
    EXPECT_EQ(s.cooldownTicks, t.castCooldownTicks * 19 / 16);
    t.castCooldownTicks = 250;
    s.slowQ = 255;
    EXPECT_EQ(sim::CastCooldownFor(s, t), 255);
}

// magic.md "Casting: mana, gestures and projectiles": a Spell edge takes no cast cooldown (the gap and mana are the
// server's cast check) and leaves the blast's alone; a step with both edges takes the Cast and drops the Spell.
TEST(Player, SpellEdgeLeavesTheCastCooldownAlone) {
    Field f;
    ASSERT_TRUE(f.initialized);
    Settle(f);
    sim::PlayerInput spell;
    spell.buttons = sim::PlayerButton_Spell;
    spell.spell = sim::kUpdraft;
    const sim::PlayerInput none;
    for (int tick = 0; tick < 20; ++tick) {
        const bool press = tick == 10 || tick == 12;
        const sim::PlayerStepResult r = f.Tick(press ? spell : none);
        EXPECT_FALSE(r.cast) << tick;
        if (tick == 10 || tick == 12) {
            EXPECT_TRUE(r.spell) << "every Spell edge is taken: " << tick;
            EXPECT_EQ(f.state.cooldownTicks, 0) << "the blast's cooldown is not started";
        } else {
            EXPECT_FALSE(r.spell) << tick;
        }
        EXPECT_FALSE(r.spellMove) << "Updraft has no own move";
    }
    // Both edges on one tick: the Cast is taken, the Spell is not.
    for (int i = 0; i < 20; ++i) f.Tick(none);
    sim::PlayerInput both = spell;
    both.buttons = static_cast<uint8_t>(sim::PlayerButton_Spell | sim::PlayerButton_Cast);
    const sim::PlayerStepResult r = f.Tick(both);
    EXPECT_TRUE(r.cast);
    EXPECT_FALSE(r.spell);
    // The blast's cooldown runs and a Spell edge is still taken.
    f.Tick(none);
    EXPECT_GT(f.state.cooldownTicks, 0);
    EXPECT_TRUE(f.Tick(spell).spell);
}

// [mag-2]: a Dash's Spell edge starts the dash inside StepPlayer at the input's tick, along the input's look, unless
// the stepping side does not allow it (dead, the gap, no mana) or the state refuses it (rooted).
TEST(Player, ADashSpellEdgeStartsTheDashInsideTheStep) {
    Field f({-4.0f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    Settle(f);
    sim::PlayerInput dash;
    dash.buttons = sim::PlayerButton_Spell;
    dash.spell = sim::kDash;
    dash.yaw = sim::QuantizeYaw(-1.5707963f);     // looking along +x
    const glm::vec3 start = f.state.position;
    sim::PlayerStepResult r = f.ZoneTick(dash);
    EXPECT_TRUE(r.spell);
    EXPECT_TRUE(r.spellMove);
    EXPECT_EQ(f.state.dashLeft, sim::kDashTicks - 1) << "the dash moved on the edge's own tick";
    EXPECT_EQ(f.state.dashDir[0], 127);
    EXPECT_GT(f.state.position.x - start.x, 0.3f);
    for (int i = 0; i < 30; ++i) f.ZoneTick(sim::PlayerInput{});
    EXPECT_NEAR(f.state.position.x - start.x, 8.0f, 0.8f);

    // Not allowed by the stepping side: the edge is taken, nothing moves and no cooldown starts.
    for (int i = 0; i < 30; ++i) f.ZoneTick(sim::PlayerInput{});
    const std::array<glm::dvec3, 1> focus = {glm::dvec3(f.state.position)};
    f.simulation.UpdateStreaming(focus);
    sim::PlayerZones refused{&f.simulation.Zones(), &f.simulation.World(), f.simulation.Tick(), 1};
    refused.spellMoveAllowed = false;
    r = sim::StepPlayer(f.simulation.Physics(), f.simulation.Terrain(), f.character, f.state, dash, f.tuning, f.area, refused,
                        f.simulation.FixedTimeStep());
    f.simulation.StepPhysics();
    EXPECT_TRUE(r.spell);
    EXPECT_FALSE(r.spellMove);
    EXPECT_EQ(f.state.dashLeft, 0);
    EXPECT_EQ(f.state.cooldownTicks, 0);

    // Rooted: the state refuses it.
    for (int i = 0; i < 30; ++i) f.ZoneTick(sim::PlayerInput{});
    f.state.rootLeft = 5;
    r = f.ZoneTick(dash);
    EXPECT_TRUE(r.spell);
    EXPECT_FALSE(r.spellMove);
    EXPECT_EQ(f.state.dashLeft, 0);
    EXPECT_FALSE(sim::StartSpellMove(f.state, sim::kPunch, {1.0f, 0.0f, 0.0f})) << "Punch has no own move";
}

// magic.md spell 9: Meteor Leap's Spell edge launches the caster at 12 m/s along the look with its pitch clamped to
// 15-80 degrees; the caster flies the arc with no wish and no push decay, lands where sim::LeapAimToward aimed it and
// stops there. A rooted caster does not leap.
TEST(Player, AMeteorLeapLaunchesAlongTheLookAndLandsAtItsTarget) {
    int16_t push[3];
    ASSERT_TRUE(sim::LeapPushOf({1.0f, 1.0f, 0.0f}, push));
    EXPECT_EQ(push[0], 849);
    EXPECT_EQ(push[1], 849);
    EXPECT_EQ(push[2], 0);
    ASSERT_TRUE(sim::LeapPushOf({1.0f, -1.0f, 0.0f}, push));
    EXPECT_EQ(push[1], 311) << "the pitch is at least 15 degrees up";
    ASSERT_TRUE(sim::LeapPushOf({0.01f, 1.0f, 0.0f}, push));
    EXPECT_EQ(push[1], 1182) << "and at most 80";
    EXPECT_FALSE(sim::LeapPushOf({0.0f, 1.0f, 0.0f}, push)) << "no horizontal direction";

    Field f({-4.0f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    Settle(f);
    const glm::dvec3 target(5.0, kGround, -1.2);
    sim::PlayerInput leap;
    leap.buttons = sim::PlayerButton_Spell;
    leap.spell = sim::kMeteorLeap;
    sim::AimAngles(sim::LeapAimToward(f.state.position, target), leap.yaw, leap.pitch);

    sim::PlayerState rooted = f.state;
    rooted.rootLeft = 3;
    EXPECT_FALSE(sim::StartLeap(rooted, sim::LookDirection(leap.yaw, leap.pitch)));
    EXPECT_EQ(rooted.status & sim::PlayerStatus_Leaping, 0);

    // Held forward: the wish is ignored while it flies.
    leap.moveZ = 127;
    sim::PlayerStepResult r = f.ZoneTick(leap);
    EXPECT_TRUE(r.spellMove);
    EXPECT_NE(f.state.status & sim::PlayerStatus_Leaping, 0);
    EXPECT_NE(f.state.status & sim::PlayerStatus_Lifted, 0);
    EXPECT_FALSE(f.state.OnGround());
    sim::PlayerInput forward = leap;
    forward.buttons = sim::PlayerButton_Spell;   // held: no new edge
    int ticks = 1;
    while ((f.state.status & sim::PlayerStatus_Leaping) != 0 && ticks < 300) {
        f.ZoneTick(forward);
        ++ticks;
    }
    EXPECT_LT(ticks, 300);
    EXPECT_TRUE(f.state.OnGround());
    EXPECT_EQ(f.state.push[0], 0);
    EXPECT_EQ(f.state.push[2], 0);
    EXPECT_EQ(f.state.status & sim::PlayerStatus_Lifted, 0);
    EXPECT_NEAR(f.state.position.x, target.x, 0.6);
    EXPECT_NEAR(f.state.position.z, target.z, 0.6);
    std::printf("leap: %d ticks, landed at (%.2f, %.2f)\n", ticks, f.state.position.x, f.state.position.z);
}

// The replay rule for a leap and a Pin on its way: stepped again from a restored state, each step with its own tick,
// the states are the same bit for bit.
TEST(Player, AMeteorLeapReplayedGivesTheSameStates) {
    Field f({-4.0f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    Settle(f);
    const std::array<glm::dvec3, 2> focus = {glm::dvec3(-4.0, kGround, 0.3), glm::dvec3(8.0, kGround, 0.3)};
    f.simulation.Terrain().Update(focus, 14.0f);
    f.simulation.Terrain().Flush();

    const uint32_t base = 2000;
    // A Pin ring where the leap comes down, live from tick 40 on.
    sim::Zone pin;
    pin.zoneId = 4;
    pin.kind = sim::ZoneKind::Pin;
    pin.shape.kind = voxel::kShapeCylinder;
    pin.shape.a = MetresToQ({6.0f, kGround + 1.0f, 0.3f});
    pin.shape.radiusQ = 3 * 128;
    pin.shape.halfHeightQ = 128;
    pin.startTick = base + 40;
    pin.duration = 60;
    pin.strength[1] = 30;
    ASSERT_TRUE(f.simulation.Zones().Insert(pin));
    sim::PlayerInput leap;
    leap.buttons = sim::PlayerButton_Spell;
    leap.spell = sim::kMeteorLeap;
    sim::AimAngles(sim::LeapAimToward(f.state.position, {6.0, kGround, 0.3}), leap.yaw, leap.pitch);
    sim::PlayerInput hold = leap;
    hold.spell = 0;
    const auto step = [&f](uint32_t tick, const sim::PlayerInput& in) {
        f.simulation.Terrain().FlushBox(sim::PlayerReach(f.state.position, f.tuning));
        const sim::PlayerZones zones{&f.simulation.Zones(), &f.simulation.World(), tick, 1};
        sim::StepPlayer(f.simulation.Physics(), f.simulation.Terrain(), f.character, f.state, in, f.tuning, f.area, zones,
                        f.simulation.FixedTimeStep());
        f.simulation.StepPhysics();
    };
    const uint32_t steps = 160;
    std::vector<sim::PlayerState> recorded(steps);
    for (uint32_t k = 0; k < steps; ++k) {
        step(base + k, k == 0 ? leap : hold);
        recorded[k] = f.state;
    }
    EXPECT_NE(recorded[0].status & sim::PlayerStatus_Leaping, 0);
    EXPECT_EQ(recorded[steps - 1].status & sim::PlayerStatus_Leaping, 0) << "it landed";
    EXPECT_GT(recorded[steps - 1].ccGuardLeft + recorded[steps - 1].pinLeft, 0) << "the ring pinned it where it landed";
    EXPECT_GT(recorded[steps - 1].position.x, 4.5f);

    f.state = recorded[5];
    sim::RestorePlayer(f.simulation.Physics(), f.character, f.state);
    for (uint32_t k = 6; k < steps; ++k) {
        step(base + k, hold);
        EXPECT_EQ(f.state, recorded[k]) << "replayed tick " << k;
        if (f.state != recorded[k]) break;
    }
}

// magic.md "Charged casts": while the Charge button is held the player walks at 60 % of the walk speed and cannot run;
// the step counts the hold and hands it to the Spell edge (PlayerStepResult::charge), then starts again at 0.
TEST(Player, ChargingWalksSlowlyAndHandsTheHoldToTheSpellEdge) {
    Field f({-6.0f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    Settle(f);
    const auto Speed = [&f](const sim::PlayerInput& in) {
        for (int i = 0; i < 20; ++i) f.Tick(in);   // up to speed
        const glm::vec3 from = f.state.position;
        for (int i = 0; i < 30; ++i) f.Tick(in);
        const glm::vec3 d = f.state.position - from;
        return glm::length(glm::vec2(d.x, d.z)) / (30.0f * f.simulation.FixedTimeStep());
    };
    const float walk = Speed(Walk(-1.5707963f));
    for (int i = 0; i < 20; ++i) f.Tick(sim::PlayerInput{});
    const float charging = Speed(Walk(-1.5707963f, true, sim::PlayerButton_Charge));
    std::printf("walk %.2f m/s, charging (run held) %.2f m/s\n", walk, charging);
    EXPECT_NEAR(walk, f.tuning.walkSpeed, 0.1f);
    EXPECT_NEAR(charging, f.tuning.walkSpeed * sim::kChargeWalkPermille / 1000.0f, 0.1f) << "no sprint while charging";
    EXPECT_EQ(f.state.spellCharge, 50) << "the hold's ticks";
    EXPECT_NE(f.state.status & sim::PlayerStatus_Charging, 0);

    sim::PlayerInput release = Walk(-1.5707963f);
    release.buttons = sim::PlayerButton_Spell;
    release.spell = sim::kRebarLance;
    const sim::PlayerStepResult r = f.Tick(release);
    ASSERT_TRUE(r.spell);
    EXPECT_EQ(r.charge, 50);
    EXPECT_EQ(f.state.spellCharge, 0);
    EXPECT_EQ(f.state.status & sim::PlayerStatus_Charging, 0);
    f.Tick(sim::PlayerInput{});
    const sim::PlayerStepResult tap = [&] {
        sim::PlayerInput press = release;
        press.buttons = static_cast<uint8_t>(sim::PlayerButton_Spell | sim::PlayerButton_Charge);
        return f.Tick(press);
    }();
    ASSERT_TRUE(tap.spell);
    EXPECT_EQ(tap.charge, 0) << "an edge with no hold before it is a tap";
    for (int i = 0; i < 300; ++i) f.Tick(Walk(1.5707963f, false, sim::PlayerButton_Charge));
    EXPECT_EQ(f.state.spellCharge, 255) << "the count stops at 255 (the charge's cap is 120)";
}

// A charged walk replayed from a restored state gives the same states bit for bit (no correction).
TEST(Player, AChargedWalkReplayedGivesTheSameStates) {
    Field f({-4.0f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    Settle(f);
    const auto input = [](uint32_t k) {
        sim::PlayerInput in = Walk(static_cast<float>(k) * 0.02f, k % 40 < 30, k % 60 < 45 ? sim::PlayerButton_Charge : 0);
        if (k % 60 == 45) in.buttons = sim::PlayerButton_Spell;
        in.spell = sim::kRebarLance;
        return in;
    };
    const auto step = [&f](const sim::PlayerInput& in) {
        f.simulation.Terrain().FlushBox(sim::PlayerReach(f.state.position, f.tuning));
        sim::StepPlayer(f.simulation.Physics(), f.simulation.Terrain(), f.character, f.state, in, f.tuning, f.area, f.simulation.FixedTimeStep());
        f.simulation.StepPhysics();
    };
    std::vector<sim::PlayerState> recorded(150);
    for (uint32_t k = 0; k < 150; ++k) {
        step(input(k));
        recorded[k] = f.state;
    }
    for (const uint32_t from : {10u, 44u, 70u}) {
        f.state = recorded[from];
        sim::RestorePlayer(f.simulation.Physics(), f.character, f.state);
        for (uint32_t k = from + 1; k < std::min<uint32_t>(from + 40, 150); ++k) {
            step(input(k));
            EXPECT_EQ(f.state, recorded[k]) << "replayed tick " << k << " from " << from;
        }
        // Back to the recorded end for the next replay.
        f.state = recorded[149];
        sim::RestorePlayer(f.simulation.Physics(), f.character, f.state);
    }
}

// A restore rebuilds the character's contacts from the position alone, while a step starts from the contacts its last
// move left. Sliding along the walls of a pen, where the contacts decide the step, a replay from a restore still gives
// the original step bit for bit.
TEST(Player, AReplayFromARestoreAlongAWallGivesTheSameStates) {
    Field f({0.3f, kGround, 0.3f});
    ASSERT_TRUE(f.initialized);
    // A pen of stone walls 2 m from the start on every side.
    const uint8_t stone = f.simulation.WorldMaterialIds().stone;
    for (int y = kGroundVoxels; y < kGroundVoxels + 24; ++y)
        for (int a = -64; a < 64; ++a)
            for (int b = 16; b < 20; ++b) {
                f.simulation.World().SetVoxel({a, y, b}, stone);
                f.simulation.World().SetVoxel({a, y, -b - 1}, stone);
                f.simulation.World().SetVoxel({b, y, a}, stone);
                f.simulation.World().SetVoxel({-b - 1, y, a}, stone);
            }
    Settle(f);
    const auto input = [](uint32_t k) { return Walk(2.6f + 0.004f * static_cast<float>(k), k % 50 < 25); };
    const auto step = [&f](const sim::PlayerInput& in) {
        f.simulation.Terrain().FlushBox(sim::PlayerReach(f.state.position, f.tuning));
        sim::StepPlayer(f.simulation.Physics(), f.simulation.Terrain(), f.character, f.state, in, f.tuning, f.area, f.simulation.FixedTimeStep());
        f.simulation.StepPhysics();
    };
    std::vector<sim::PlayerState> recorded(160);
    for (uint32_t k = 0; k < 160; ++k) {
        step(input(k));
        recorded[k] = f.state;
    }
    float reach = 0.0f;
    for (const sim::PlayerState& s : recorded) reach = std::max(reach, std::max(std::abs(s.position.x), std::abs(s.position.z)));
    EXPECT_GT(reach, 1.4f) << "it reached a wall";
    EXPECT_LT(reach, 2.0f) << "and stayed in front of it";
    int differ = 0;
    for (uint32_t from = 20; from + 1 < 160; from += 7) {
        // Restore from a far state first, so the character's last contacts are not the restored position's.
        f.state = recorded[from + 1 < 80 ? 159 : 0];
        sim::RestorePlayer(f.simulation.Physics(), f.character, f.state);
        step(input(0));
        f.state = recorded[from];
        sim::RestorePlayer(f.simulation.Physics(), f.character, f.state);
        step(input(from + 1));
        differ += f.state == recorded[from + 1] ? 0 : 1;
        EXPECT_EQ(f.state, recorded[from + 1]) << "replayed from " << from;
    }
    EXPECT_EQ(differ, 0);
}

namespace {
    /// Puts the player at `feet` with `velocity` on both sides (the state and the character), as a correction does.
    void Place(Field& f, glm::vec3 feet, glm::vec3 velocity) {
        f.state.position = feet;
        f.state.velocity = velocity;
        f.simulation.Physics().SetCharacterState(f.character, feet, velocity);
    }
}

// Player rule revision 9 (the live server's falls through the terrain, 2026-12-09): a fall is capped at kMaxFallCmS, so
// one tick moves the feet at most about 0.92 m, under a quarter of a 4 m chunk.
TEST(Player, AFallIsCappedAtTheMaximumFallSpeed) {
    Field f;
    ASSERT_TRUE(f.initialized);
    f.Cook();
    for (int i = 0; i < 10; ++i) f.Tick(sim::PlayerInput{});
    ASSERT_TRUE(f.state.OnGround());
    Place(f, glm::vec3(0.3f, kGround + 8.0f, 0.3f), glm::vec3(0.0f, -200.0f, 0.0f));
    const sim::PlayerStepResult r = f.Tick(sim::PlayerInput{});
    EXPECT_FALSE(r.held);
    const float maxFall = static_cast<float>(sim::kMaxFallCmS) / 100.0f;
    EXPECT_GE(f.state.velocity.y, -maxFall - 0.001f);
    EXPECT_GE(f.state.position.y, kGround - 0.05f) << "the feet never pass through the ground";
    for (int i = 0; i < 60; ++i) {
        f.Tick(sim::PlayerInput{});
        EXPECT_GE(f.state.velocity.y, -maxFall - 0.001f);
    }
    EXPECT_TRUE(f.state.OnGround());
    EXPECT_NEAR(f.state.position.y, kGround, 0.05f);
}

// Player rule revision 9: the gate covers where this step can carry the player, not only where it stands. A player moving
// toward a chunk with no collider is held before it enters it (a fall through unbuilt terrain on the live server).
TEST(Player, TheGateHoldsAPlayerWhoseStepReachesAChunkWithNoCollider) {
    Field f;
    ASSERT_TRUE(f.initialized);
    f.Cook();   // colliders within colliderRadius (12 m) of the feet
    for (int i = 0; i < 10; ++i) f.Tick(sim::PlayerInput{});
    ASSERT_TRUE(f.state.OnGround());
    const glm::vec3 feet = f.state.position;
    ASSERT_TRUE(f.simulation.Terrain().HasCollider(sim::PlayerBounds(feet, f.tuning)));
    // 1200 m/s along +x: one tick reaches 20 m, past the cooked chunks.
    const glm::vec3 far = feet + glm::vec3(20.0f, 0.0f, 0.0f);
    ASSERT_FALSE(f.simulation.Terrain().HasCollider(sim::PlayerBounds(far, f.tuning))) << "the test needs an unbuilt chunk there";
    Place(f, feet, glm::vec3(1200.0f, 0.0f, 0.0f));
    const sim::PlayerStepResult r =
        sim::StepPlayer(f.simulation.Physics(), f.simulation.Terrain(), f.character, f.state, sim::PlayerInput{}, f.tuning, f.area,
                        f.simulation.FixedTimeStep());
    EXPECT_TRUE(r.held);
    EXPECT_EQ(f.state.position, feet) << "held: the player did not move";
}

// Player rule revision 9: over a full-height window the feet stay at most kSkyLimitOverCeilingMetres over the build ceiling
// (the live server's chained Meteor Leaps reached about 5000 m); offline (no full height) there is no such limit.
TEST(Player, TheSkyOverAFullHeightWindowStopsTheFeet) {
    sim::SimulationConfig config = PlayerConfig();
    config.world.fullHeight = true;
    config.world.heightRange = glm::vec2(0.0f, 32.0f);
    Field f(glm::vec3(0.3f, kGround, 0.3f), config);
    ASSERT_TRUE(f.initialized);
    ASSERT_TRUE(f.simulation.World().FullHeight());
    const float ceiling = static_cast<float>(f.simulation.World().BuildCeiling());
    const float top = ceiling + sim::kSkyLimitOverCeilingMetres;
    f.Cook();
    for (int i = 0; i < 10; ++i) f.ZoneTick(sim::PlayerInput{});
    ASSERT_TRUE(f.state.OnGround());
    Place(f, glm::vec3(0.3f, top - 0.5f, 0.3f), glm::vec3(0.0f, 60.0f, 0.0f));   // one tick at 60 m/s crosses the limit
    float highest = 0.0f;
    for (int i = 0; i < 30; ++i) {
        const sim::PlayerStepResult r = f.ZoneTick(sim::PlayerInput{});
        EXPECT_FALSE(r.held);
        highest = std::max(highest, f.state.position.y);
        if (i == 0) EXPECT_LE(f.state.velocity.y, 0.0f) << "the limit takes the upward speed";
    }
    EXPECT_LE(highest, top + 0.001f);
    EXPECT_LT(f.state.position.y, top) << "the player falls back";
}

// A session server moves a player into another sim zone by a new character in that zone's physics (net's zone move), while the player's client keeps its one character. On stairs, in the middle of a climb,
// the two must go on the same way: a correction there is seen by the player.
TEST(Player, ANewCharacterMidClimbGoesOnAsTheOldOne) {
    voxel::MaterialLibrary scratch;
    const uint8_t stone = voxel::RegisterDefaultWorldMaterials(scratch).stone;
    auto stairs = [stone](Field& f) {
        // Risers of 2 voxels (0.25 m), treads of 4 (0.5 m), up along +x from x = 2 m.
        for (int s = 0; s < 10; ++s)
            f.simulation.World().FillBox(glm::ivec3(16 + 4 * s, kGroundVoxels, -24), glm::ivec3(120, kGroundVoxels + 2 * s + 1, 24), stone);
        f.Cook();
    };
    const sim::PlayerInput up = Walk(-1.5707963f, true);   // facing +x, running
    float worst = 0.0f;
    int worstTick = 0;
    for (int move = 8; move < 60; move += 3) {
        Field a, b, c;   // c: the other zone, the same ground in another physics world
        ASSERT_TRUE(a.initialized && b.initialized && c.initialized);
        stairs(a);
        stairs(b);
        stairs(c);
        Field* moved = &b;
        for (int i = 0; i < 90; ++i) {
            if (i == move) {
                // As the server's zone move does: a new character in the other world, with the old one's state.
                const std::vector<uint8_t> saved = b.simulation.Physics().SaveCharacterState(b.character);
                b.simulation.Physics().DestroyCharacter(b.character);
                c.simulation.Physics().DestroyCharacter(c.character);
                c.state = b.state;
                c.character = c.simulation.Physics().CreateCharacter(sim::PlayerCharacterDesc(c.state.position, c.tuning));
                sim::RestorePlayer(c.simulation.Physics(), c.character, c.state);
                ASSERT_TRUE(c.simulation.Physics().TakeCharacterState(c.character, saved));
                moved = &c;
            }
            a.Tick(up);
            moved->Tick(up);
            const float d = glm::length(a.state.position - moved->state.position);
            if (d > worst) {
                worst = d;
                worstTick = move;
            }
        }
        EXPECT_GT(a.state.position.y, kGround + 1.0f) << "it climbed";
    }
    std::printf("Zone move mid-climb: worst %.3f m (moved at tick %d)\n", worst, worstTick);
    EXPECT_LT(worst, 0.02f);
}
