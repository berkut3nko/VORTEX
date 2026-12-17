// Casting by mana, gestures and projectiles (docs/design/magic.md "Casting: mana, gestures and projectiles"): the mana
// pool and its costs, the gap, the gesture classification and the server's gesture fit, the shapes drawn along a
// Line, and the effects that land when the projectile arrives.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <set>
#include <span>
#include <tuple>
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
    constexpr int kG = 96;                       // flat ground: voxels y < 96, its top at 12 m
    constexpr float kGround = kG * kVoxel;
    constexpr int32_t kTopQ = kG * 16;           // the ground's top face in q
    using VoxelKey = std::tuple<int, int, int>;

    sim::SimulationConfig YardConfig() {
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

    /// Flat ground at 0.125 m; spells cast and followed up as a server does, with no players.
    struct CastYard {
        CastYard() : simulation(YardConfig()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(kG, ids.grass, ids.stone));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
            table = sim::BuildSpellTable(kVoxel);
            ctx.walls = sim::WindowWalls(simulation.World());
        }

        sim::CastSpellResult Cast(sim::SpellId spell, uint8_t player, const glm::dvec3& eye, const glm::dvec3& target,
                                  const sim::SpellGesture& gesture = {}) {
            sim::SpellCast c;
            c.player = player;
            c.team = 1;
            c.spell = spell;
            c.eye = eye;
            c.dir = glm::vec3(glm::normalize(target - eye));
            c.gesture = gesture;
            return sim::CastSpell(simulation, table, c, ctx, {});
        }

        /// Runs the follow-ups of the ticks after the current one up to `last`, stepping the simulation's tick.
        void RunTo(uint32_t last) {
            while (simulation.Tick() < last) {
                simulation.StepPhysics();
                sim::RunScheduled(simulation, table, ctx, simulation.Tick(), {});
            }
        }

        voxel::World& World() { return simulation.World(); }
        const voxel::WorldMaterials& Ids() const { return simulation.WorldMaterialIds(); }

        std::set<VoxelKey> VoxelsOf(uint8_t id, const glm::ivec3& min, const glm::ivec3& max) {
            std::set<VoxelKey> out;
            for (int z = min.z; z < max.z; ++z)
                for (int y = min.y; y < max.y; ++y)
                    for (int x = min.x; x < max.x; ++x)
                        if (World().GetVoxel({x, y, z}) == id) out.emplace(x, y, z);
            return out;
        }

        sim::Simulation simulation;
        sim::SpellTable table;
        sim::CastContext ctx;
        bool initialized = false;
    };

    glm::ivec3 GroundQ(double x, double z) { return {static_cast<int32_t>(x * 128.0), kTopQ, static_cast<int32_t>(z * 128.0)}; }

    sim::SpellGesture LineOf(std::vector<glm::ivec3> points) {
        sim::SpellGesture g;
        g.kind = sim::GestureKind::Line;
        g.pointsQ = std::move(points);
        return g;
    }

    std::vector<sim::GestureAngles> Pitches(std::initializer_list<int> degrees, int yawDegrees = 0) {
        std::vector<sim::GestureAngles> out;
        for (const int d : degrees)
            out.push_back({static_cast<int16_t>(d * 32767 / 90), static_cast<uint16_t>(yawDegrees * 65536 / 360)});
        return out;
    }
}

// --- mana ---------------------------------------------------------------------------------------------------------

TEST(Mana, DelayThenRamp) {
    // [foe-1] (enemies.md "[foe-1]: the chief, the damage rule, the mana delay"): no gain for manaRegenDelayTicks after a cast, then a rate that
    // rises in a straight line to manaPerTick over manaRampTicks, then manaPerTick; at most the pool.
    const sim::SpellTable t = sim::BuildSpellTable(kVoxel);
    ASSERT_EQ(t.manaRegenDelayTicks, 60);
    ASSERT_EQ(t.manaRampTicks, 60);
    sim::CasterState fresh;
    EXPECT_EQ(sim::ManaAt(t, fresh, 0), 6000) << "a new caster is full";
    sim::CasterState c;
    c.mana = 0;
    c.manaTick = 100;
    EXPECT_EQ(sim::ManaAt(t, c, 100), 0);
    EXPECT_EQ(sim::ManaAt(t, c, 160), 0) << "nothing for the delay";
    // The closed form equals the tick-by-tick sum of the rate: r * i / R on ramp tick i (summed in units of 1/R), then r.
    uint64_t sixtieths = 0;
    for (uint32_t k = 1; k <= 600; ++k) {
        const uint32_t i = k > 60u ? k - 60u : 0u;
        sixtieths += i == 0 ? 0u : i <= 60u ? uint64_t{15} * i : 0u;
        const uint64_t ramp = sixtieths / 60u;   // sum of 15 * i / 60, the rounding taken once
        const uint64_t after = i > 60u ? uint64_t{15} * (i - 60u) : 0u;
        EXPECT_EQ(sim::ManaAt(t, c, 100 + k), std::min<uint64_t>(ramp + after, 6000)) << "k " << k;
    }
    EXPECT_EQ(sim::ManaAt(t, c, 161), 0) << "15 * 1 * 2 / 120 rounds down";
    EXPECT_EQ(sim::ManaAt(t, c, 220), 457) << "the ramp's 60 ticks give 7.6 mana";
    EXPECT_EQ(sim::ManaAt(t, c, 230), 607) << "then 15 units (1/4 mana) a tick";
    EXPECT_EQ(sim::ManaAt(t, c, 573), 5752);
    EXPECT_EQ(sim::ManaAt(t, c, 589), 5992);
    EXPECT_EQ(sim::ManaAt(t, c, 590), 6000) << "an empty pool refills in 8.2 s";
    EXPECT_EQ(sim::ManaAt(t, c, 100000), 6000);
    // The delay left (the HUD's dimmed refill).
    EXPECT_EQ(sim::ManaDelayLeft(t, c, 100), 60u);
    EXPECT_EQ(sim::ManaDelayLeft(t, c, 159), 1u);
    EXPECT_EQ(sim::ManaDelayLeft(t, c, 160), 0u);
    c.mana = 6000;
    EXPECT_EQ(sim::ManaDelayLeft(t, c, 100), 0u) << "a full pool waits for nothing";
    sim::RefillMana(t, c, 800);
    EXPECT_EQ(c.mana, 6000);
    EXPECT_EQ(c.manaTick, 800u);
}

TEST(Mana, AFullFireballFromAnEmptyPoolEvery138Ticks) {
    // [foe-1] A held Fireball costs 12 mana (its charge curve's top): from an empty pool one every 2.3 s (the delay,
    // the ramp's 457 by tick 120, then 263 more at 15 a tick); a tap's 4 mana comes back in the ramp, in 1.73 s.
    const sim::SpellTable t = sim::BuildSpellTable(kVoxel);
    const uint32_t full = sim::SpellManaCostAt(t, sim::kFireball, {}, sim::CastPermille(t, sim::kFireball, t.chargeFullTicks));
    EXPECT_EQ(full, 720u);
    sim::CasterState c;
    c.mana = 0;
    c.manaTick = 0;
    uint32_t tick = 0;
    while (sim::ManaAt(t, c, tick) < full) ++tick;
    EXPECT_EQ(tick, 138u);
    tick = 0;
    while (sim::ManaAt(t, c, tick) < t.spells[sim::kFireball].manaCost) ++tick;
    EXPECT_EQ(tick, 104u);
}

TEST(Mana, CostsFollowTheTable) {
    const sim::SpellTable t = sim::BuildSpellTable(kVoxel);
    const sim::SpellGesture tap;
    EXPECT_EQ(sim::SpellManaCost(t, sim::kShatterSpike, tap), 900u) << "Pierce 15";
    EXPECT_EQ(sim::SpellManaCost(t, sim::kUpdraft, tap), 1200u);
    EXPECT_EQ(sim::SpellManaCost(t, sim::kPunch, tap), 900u);
    EXPECT_EQ(sim::SpellManaCost(t, sim::kDash, tap), 1200u);
    EXPECT_EQ(sim::SpellManaCost(t, sim::kBarricadeWave, tap), 1950u) << "a tapped wall costs as a drawn 4.5 m";
    // A drawn shape: 10 + 5 per metre of its length (a 4.5 m wall 32.5, an 8 m one 50), within 1.5-16 m for a wall
    // (10 m before the owner's week plan of 2026-12-07).
    EXPECT_EQ(sim::SpellManaCost(t, sim::kBarricadeWave, LineOf({GroundQ(0, 0), GroundQ(2, 0), GroundQ(4, 0), GroundQ(4.5, 0)})), 1950u);
    EXPECT_EQ(sim::SpellManaCost(t, sim::kBarricadeWave, LineOf({GroundQ(0, 0), GroundQ(2, 0), GroundQ(4, 0), GroundQ(6, 0), GroundQ(8, 0)})),
              3000u);
    EXPECT_EQ(sim::SpellManaCost(t, sim::kBarricadeWave, LineOf({GroundQ(0, 0), GroundQ(1, 0)})), 1050u) << "extended to 1.5 m";
    std::vector<glm::ivec3> twelve;
    for (int i = 0; i <= 6; ++i) twelve.push_back(GroundQ(2.0 * i, 0));
    EXPECT_EQ(sim::DrawnLengthQ(t, sim::kBarricadeWave, LineOf(twelve)), 1536u) << "not cut at 10 m any more";
    EXPECT_EQ(sim::SpellManaCost(t, sim::kBarricadeWave, LineOf(twelve)), 4200u);
    std::vector<glm::ivec3> twenty;
    for (int i = 0; i <= 10; ++i) twenty.push_back(GroundQ(2.0 * i, 0));
    EXPECT_EQ(sim::DrawnLengthQ(t, sim::kBarricadeWave, LineOf(twenty)), 2048u) << "cut at 16 m";
    EXPECT_EQ(sim::SpellManaCost(t, sim::kBarricadeWave, LineOf(twenty)), 5400u) << "90 of the pool's 100";
    EXPECT_EQ(sim::SpellManaCost(t, sim::kFlashFreeze, LineOf(twelve)), 600u + 300u * 12u) << "an ice strip up to 12 m";
    sim::SpellGesture rise = LineOf({GroundQ(0, 0), GroundQ(4, 0)});
    rise.kind = sim::GestureKind::Rise;
    EXPECT_EQ(sim::SpellManaCost(t, sim::kBarricadeWave, rise), 1950u) << "only a Line draws";
    EXPECT_EQ(sim::SpellManaCost(t, sim::kPunch, LineOf({GroundQ(0, 0), GroundQ(4, 0)})), 900u) << "Punch's Line is a tap";
}

// The cost is charged at T_run after every other check: a refused cast costs nothing, a script pays nothing, and a
// cast over the caster's mana is refused NoMana and changes nothing.
TEST(Mana, ChargedAtRunAfterEveryOtherCheck) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    const glm::dvec3 eye(-3.0, kGround + 1.6, 0.0625);
    const uint32_t t0 = yard.simulation.Tick();
    const sim::CastSpellResult lift = yard.Cast(sim::kUpdraft, 1, eye, glm::dvec3(0.0625, kGround, 0.0625));
    ASSERT_EQ(lift.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(lift.manaCost, 1200);
    EXPECT_EQ(sim::ManaAt(yard.table, yard.ctx.casters[1], t0), 4800);

    const sim::CastSpellResult missed = yard.Cast(sim::kUpdraft, 1, eye, eye + glm::dvec3(0.0, 1.0, 0.0));
    EXPECT_EQ(missed.refusal, sim::SpellRefusal::Missed);
    EXPECT_EQ(sim::ManaAt(yard.table, yard.ctx.casters[1], t0), 4800) << "a refusal costs nothing";

    const sim::CastSpellResult script = yard.Cast(sim::kUpdraft, 0, eye, glm::dvec3(4.0625, kGround, 4.0625));
    EXPECT_EQ(script.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(script.manaCost, 0) << "a script is no player";

    yard.ctx.casters[2].mana = 1000;
    yard.ctx.casters[2].manaTick = t0;
    const size_t zones = yard.simulation.Zones().All().size();
    const sim::CastSpellResult poor = yard.Cast(sim::kUpdraft, 2, eye, glm::dvec3(2.0625, kGround, 2.0625));
    EXPECT_EQ(poor.refusal, sim::SpellRefusal::NoMana);
    EXPECT_EQ(yard.simulation.Zones().All().size(), zones) << "no zone of a refused cast";
    EXPECT_EQ(yard.ctx.casters[2].mana, 1000);
    // [foe-1] The delay (60 ticks) and 40 ticks of the ramp: 15 * 40 * 41 / 120 = 205 back.
    yard.RunTo(t0 + 100);
    EXPECT_EQ(yard.Cast(sim::kUpdraft, 2, eye, glm::dvec3(2.0625, kGround, 2.0625)).refusal, sim::SpellRefusal::None)
        << "100 ticks later the pool holds 1205";
    EXPECT_EQ(yard.ctx.casters[2].mana, 5);
}

// --- gestures ------------------------------------------------------------------------------------------------------

TEST(Gesture, ClassifiesTapRiseFallAndLine) {
    const uint32_t m = 128;
    const std::vector<glm::ivec3> none;
    const std::vector<glm::ivec3> shortPath = {GroundQ(0, 0), GroundQ(0.5, 0)};
    const std::vector<glm::ivec3> longPath = {GroundQ(0, 0), GroundQ(1.5, 0), GroundQ(3, 0)};
    // Tap: held under 12 ticks, whatever was drawn; or short with little pitch change.
    EXPECT_EQ(sim::ClassifyGesture(longPath, Pitches({0, 40}), 11, m), sim::GestureKind::Tap);
    EXPECT_EQ(sim::ClassifyGesture(shortPath, Pitches({0, 11}), 30, m), sim::GestureKind::Tap);
    EXPECT_EQ(sim::ClassifyGesture(none, {}, 30, m), sim::GestureKind::Tap);
    // Rise and Fall: 12 degrees or more of pitch, more pitch sweep than yaw sweep (a short path too).
    EXPECT_EQ(sim::ClassifyGesture(shortPath, Pitches({0, 6, 13}), 30, m), sim::GestureKind::Rise);
    EXPECT_EQ(sim::ClassifyGesture(longPath, Pitches({10, -5}), 30, m), sim::GestureKind::Fall);
    // A large turn sideways beats the pitch: a Line.
    std::vector<sim::GestureAngles> turn = Pitches({0, 13});
    turn[1].yaw = static_cast<uint16_t>(40 * 65536 / 360);
    EXPECT_EQ(sim::ClassifyGesture(longPath, turn, 30, m), sim::GestureKind::Line);
    // The yaw sweep unwraps across 0: 350 to 10 degrees is 20 degrees, not 340.
    std::vector<sim::GestureAngles> wrap = Pitches({0, 15});
    wrap[0].yaw = static_cast<uint16_t>(350 * 65536 / 360);
    wrap[1].yaw = static_cast<uint16_t>(10 * 65536 / 360);
    EXPECT_EQ(sim::ClassifyGesture(longPath, wrap, 30, m), sim::GestureKind::Line);
    wrap[1].pitch = static_cast<int16_t>(25 * 32767 / 90);
    EXPECT_EQ(sim::ClassifyGesture(longPath, wrap, 30, m), sim::GestureKind::Rise);
    // Line: anything else 1 m or longer; a short one with a sideways pitch-free sweep stays a tap.
    EXPECT_EQ(sim::ClassifyGesture(longPath, Pitches({0, 2}), 30, m), sim::GestureKind::Line);
    EXPECT_EQ(sim::ClassifyGesture(shortPath, Pitches({0, 2}), 30, m), sim::GestureKind::Tap);
    // 12 degrees is the threshold exactly.
    std::vector<sim::GestureAngles> twelve(2);
    twelve[1].pitch = sim::kGesturePitchUnits;
    EXPECT_EQ(sim::ClassifyGesture(shortPath, twelve, 30, m), sim::GestureKind::Rise);
    twelve[1].pitch = sim::kGesturePitchUnits - 1;
    EXPECT_EQ(sim::ClassifyGesture(shortPath, twelve, 30, m), sim::GestureKind::Tap);
    // AUTO's forms.
    EXPECT_EQ(sim::AutoFormOf(sim::GestureKind::Tap), sim::Form::Pierce);
    EXPECT_EQ(sim::AutoFormOf(sim::GestureKind::Rise), sim::Form::Plume);
    EXPECT_EQ(sim::AutoFormOf(sim::GestureKind::Fall), sim::Form::Flow);
    EXPECT_EQ(sim::AutoFormOf(sim::GestureKind::Line), sim::Form::Burst);
    sim::SpellGesture forced;
    forced.kind = sim::GestureKind::Line;
    forced.form = static_cast<uint8_t>(sim::Form::Plume);
    EXPECT_EQ(sim::FormOfGesture(forced), sim::Form::Plume);
}

// The server fits a gesture's points instead of refusing them (gesture-free, magic.md "Casting: mana, gestures and
// projectiles"): the first kMaxGesturePoints, each pulled in to gestureReachQ of the eye, the path cut at gesturePathQ,
// a form that is not the spell's made the spell's; steps and points in the air are kept. All in integers.
TEST(Gesture, ServerFitsThePoints) {
    const sim::SpellTable t = sim::BuildSpellTable(kVoxel);
    const glm::ivec3 eye = GroundQ(0, 0) + glm::ivec3(0, 207, 0);
    const auto fit = [&](sim::SpellGesture g, sim::SpellId spell = sim::kBarricadeWave) {
        sim::FitGesture(t, spell, eye, g);
        return g;
    };
    const sim::SpellGesture plain = LineOf({GroundQ(1, 0), GroundQ(3, 0), GroundQ(5, 0)});
    EXPECT_EQ(fit(plain).pointsQ, plain.pointsQ) << "a gesture inside every limit is kept as it is";
    EXPECT_TRUE(fit(sim::SpellGesture{}).pointsQ.empty()) << "no points: a plain tap";
    const sim::SpellGesture wide = LineOf({GroundQ(1, 0), GroundQ(4, 0)});
    EXPECT_EQ(fit(wide).pointsQ, wide.pointsQ) << "a 3 m step is kept";
    const glm::ivec3 up(0, 16 * 9, 0);
    const sim::SpellGesture air = LineOf({GroundQ(1, 0), GroundQ(2, 0) + up + up});
    EXPECT_EQ(fit(air).pointsQ, air.pointsQ) << "a point in the air is kept";
    // Beyond reach: pulled in along its line from the eye, to 31 m at most.
    const sim::SpellGesture far = fit(LineOf({GroundQ(40, 0)}));
    ASSERT_EQ(far.pointsQ.size(), 1u);
    const glm::i64vec3 d = glm::i64vec3(far.pointsQ[0]) - glm::i64vec3(eye);
    EXPECT_LE(d.x * d.x + d.y * d.y + d.z * d.z, int64_t{t.gestureReachQ} * t.gestureReachQ);
    EXPECT_GT(d.x, int64_t{t.gestureReachQ} - 64) << "on the line from the eye, at the reach";
    // 17 points: the first 16.
    std::vector<glm::ivec3> seventeen;
    for (int i = 0; i < 17; ++i) seventeen.push_back(GroundQ(0.5 * i, 0));
    const sim::SpellGesture sixteen = fit(LineOf(seventeen));
    ASSERT_EQ(sixteen.pointsQ.size(), sim::kMaxGesturePoints);
    EXPECT_EQ(sixteen.pointsQ.back(), seventeen[15]);
    // A path over 24 m: cut at 24 m.
    std::vector<glm::ivec3> zig;
    for (int i = 0; i <= 10; ++i) zig.push_back(GroundQ(-10.0 + 2.0 * i, (i % 2) != 0 ? 3.0 : -3.0));
    const sim::SpellGesture cut = fit(LineOf(zig));
    EXPECT_LE(sim::GesturePathQ(cut.pointsQ), t.gesturePathQ);
    EXPECT_GT(sim::GesturePathQ(cut.pointsQ), t.gesturePathQ - 8);
    EXPECT_EQ(cut.pointsQ.front(), zig.front());
    // A Line is Burst in AUTO: for Updraft (Plume) it is made the spell's form.
    EXPECT_EQ(sim::FormOfGesture(fit(plain, sim::kUpdraft)), sim::Form::Plume);
    EXPECT_EQ(sim::FormOfGesture(fit(plain)), sim::FormOf(sim::kBarricadeWave));
    // Bytes out of range (a hand-made packet): a plain tap.
    sim::SpellGesture bad = plain;
    bad.kind = static_cast<sim::GestureKind>(200);
    EXPECT_TRUE(fit(bad).pointsQ.empty());
    EXPECT_EQ(fit(bad).kind, sim::GestureKind::Tap);
}

// A gesture whose form is not the spell's casts the spell at the release point; no gesture is refused, and a refused
// cast still costs nothing.
TEST(Gesture, AnyFormCastsTheSpell) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    const glm::dvec3 eye(-3.0, kGround + 1.6, 0.0625);
    const sim::SpellGesture line = LineOf({GroundQ(0, -1), GroundQ(0, 1)});
    EXPECT_EQ(yard.Cast(sim::kUpdraft, 1, eye, glm::dvec3(0.0, kGround, 0.0), line).refusal, sim::SpellRefusal::None)
        << "a Line (Burst in AUTO) casts Updraft at the release point";
    sim::SpellGesture far = LineOf({GroundQ(4, -1), GroundQ(4, 2)});
    EXPECT_EQ(yard.Cast(sim::kBarricadeWave, 1, eye, glm::dvec3(4.0, kGround, 0.0), far).refusal, sim::SpellRefusal::None)
        << "3 m between two points";
    yard.ctx.casters[2].mana = 100;
    yard.ctx.casters[2].manaTick = yard.simulation.Tick();
    EXPECT_EQ(yard.Cast(sim::kBarricadeWave, 2, eye, glm::dvec3(8.0, kGround, 0.0), LineOf({GroundQ(8, -1), GroundQ(8, 2)})).refusal,
              sim::SpellRefusal::NoMana) << "no mana still refuses";
    EXPECT_EQ(yard.ctx.casters[2].mana, 100);
}

// Strokes the old checks refused (the playtest of 2026-12-10: "bad gesture" 90 % of the time on stairs up a house) make
// a wall that follows the stroke: on the ground where there is ground under it, else hanging under the stroke (its
// top on the stroke). The 16 m length and the 1.5 m height still cap it.
TEST(Gesture, AnyStrokeMakesAWall) {
    struct Case {
        const char* name;
        std::vector<glm::ivec3> points;
        bool house;
    };
    const glm::ivec3 up(0, 128, 0);
    const auto wallQ = [](double x, double h) { return glm::ivec3(static_cast<int32_t>(x * 128.0), kTopQ + static_cast<int32_t>(h * 128.0), 0); };
    std::vector<Case> cases;
    // Stairs drawn along the ground to a house 5 m tall, then up its face and onto its roof.
    cases.push_back({"stairs up a house wall",
                     {GroundQ(0, 0), GroundQ(1.5, 0), wallQ(2.5, 0.8), wallQ(3.3, 1.8), wallQ(3.9, 3.0), wallQ(3.9, 4.2), wallQ(4.5, 5.1)},
                     true});
    std::vector<glm::ivec3> zigzag;
    for (int i = 0; i <= 8; ++i) zigzag.push_back(GroundQ(-2.0 + 0.75 * i, (i % 2) != 0 ? 1.5 : -1.5));
    cases.push_back({"a zigzag", zigzag, false});
    cases.push_back({"a short scribble", {GroundQ(1, 0), GroundQ(1.2, 0.1), GroundQ(1.1, 0.25), GroundQ(1.3, 0.2)}, false});
    cases.push_back({"a stroke in the air", {GroundQ(0, 0) + up * 3, GroundQ(2, 0) + up * 3, GroundQ(4, 0) + up * 3}, false});
    for (const Case& c : cases) {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        if (c.house) yard.World().FillBox({32, kG, -16}, {64, kG + 40, 16}, yard.Ids().stone);   // x 4 to 8 m, 5 m tall
        const glm::dvec3 eye(-4.0, kGround + 1.6, 0.0625);
        const uint32_t t0 = yard.simulation.Tick();
        const sim::CastSpellResult r = yard.Cast(sim::kBarricadeWave, 1, eye, glm::dvec3(glm::dvec3(c.points.back()) / 128.0), LineOf(c.points));
        ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << c.name << ": " << sim::ToString(r.refusal);
        EXPECT_GT(r.stats.planned, 0u) << c.name;
        EXPECT_LE(r.stats.drawnLengthQ, yard.table.spells[sim::kBarricadeWave].drawMaxQ) << c.name;
        yard.RunTo(t0 + 120);
        const uint8_t knit = yard.Ids().knitIron;
        const std::set<VoxelKey> wall = yard.VoxelsOf(knit, {-48, kG - 8, -40}, {80, kG + 64, 40});
        EXPECT_EQ(wall.size(), r.stats.planned) << c.name;
        // Every knit voxel is within the 1.5 m height and the half width of the stroke's line.
        int top = 0;
        for (const auto& [x, y, z] : wall) top = std::max(top, y);
        if (c.house) {
            EXPECT_GE(top, kG + 32) << c.name << ": the wall climbs the face with the stroke";
            EXPECT_TRUE(wall.contains({16, kG + 6, 0}) || wall.contains({16, kG + 7, 0})) << c.name << ": on the ground before the house";
        }
        if (c.points.front().y > kTopQ + 256) {
            EXPECT_GE(top, kG + 22) << c.name << ": its top on the stroke";
            EXPECT_LE(top, kG + 24) << c.name;
        }
        std::printf("%s: %u knit voxels, top %d voxels over the ground\n", c.name, r.stats.planned, top - kG + 1);
    }
}

// A Line draws Barricade Wave as a knit wall 1.5 m high and 0.5 m thick on the ground under the polyline; each segment
// rises when the line reaches it (20 m/s after the projectile's flight, never before the ghost's 18 ticks).
TEST(Gesture, ADrawnWallStandsAlongTheLine) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    const glm::dvec3 eye(-4.0, kGround + 1.6, 0.0625);
    // An L: 4 m along +x at z = 2, then 2 m along +z.
    const sim::SpellGesture g = LineOf({GroundQ(-1, 2), GroundQ(1, 2), GroundQ(3, 2), GroundQ(3, 4)});
    const uint32_t t0 = yard.simulation.Tick();
    const sim::CastSpellResult r = yard.Cast(sim::kBarricadeWave, 1, eye, glm::dvec3(3.0, kGround, 4.0), g);
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(r.stats.drawnLengthQ, 768u);
    EXPECT_EQ(r.manaCost, 600 + 300 * 6);
    EXPECT_EQ(r.drawnPointsQ, g.pointsQ);
    EXPECT_EQ(r.hitQ, g.pointsQ.front()) << "the projectile flies to the first point";
    EXPECT_GT(r.flightTicks, 0);
    EXPECT_TRUE(r.groups.empty()) << "nothing lands at T_run";
    const uint8_t knit = yard.Ids().knitIron;
    const glm::ivec3 lo(-16, kG, 8), hi(32, kG + 16, 40);
    yard.RunTo(t0 + 17);
    EXPECT_TRUE(yard.VoxelsOf(knit, lo, hi).empty()) << "the ghost's lead";
    yard.RunTo(t0 + 80);
    const std::set<VoxelKey> wall = yard.VoxelsOf(knit, lo, hi);
    EXPECT_EQ(wall.size(), r.stats.planned);
    // Along x: z from 14 to 17 (0.5 m thick round z = 16), y from 96 to 107 (1.5 m), x from -8 to 24.
    for (int x = -8; x < 24; ++x)
        for (int z = 14; z < 18; ++z)
            for (int y = kG; y < kG + 12; ++y) EXPECT_TRUE(wall.contains({x, y, z})) << x << " " << y << " " << z;
    EXPECT_FALSE(wall.contains({0, kG + 12, 16})) << "1.5 m high";
    EXPECT_FALSE(wall.contains({0, kG, 18})) << "0.5 m thick";
    EXPECT_FALSE(wall.contains({0, kG, 13}));
    // Along z: x from 22 to 25 round x = 24.
    for (int z = 18; z < 32; ++z) EXPECT_TRUE(wall.contains({23, kG + 5, z})) << z;
    EXPECT_FALSE(wall.contains({23, kG + 5, 34}));
}

// The drawn segments land in line order: the far end of a 16 m wall (the longest) rises after its near end. The whole
// wall stays inside one tick's cast work budget.
TEST(Gesture, DrawnSegmentsLandInLineOrder) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    const glm::dvec3 eye(-4.0, kGround + 1.6, -2.0);
    std::vector<glm::ivec3> points;
    for (int i = 0; i <= 10; ++i) points.push_back(GroundQ(-2.0 + 2.0 * i, 0));   // 20 m drawn: cut at 16 m
    const uint32_t t0 = yard.simulation.Tick();
    const sim::CastSpellResult r = yard.Cast(sim::kBarricadeWave, 1, eye, glm::dvec3(0.0, kGround, 0.0), LineOf(points));
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(r.stats.drawnLengthQ, 2048u);
    EXPECT_EQ(r.manaCost, 5400u);
    ASSERT_EQ(r.drawnPointsQ.size(), 9u);
    EXPECT_EQ(r.drawnPointsQ.back(), GroundQ(14, 0));
    EXPECT_LT(sim::CastWorkOf(r).Total(), sim::kCastWorkPerTick) << "the longest wall fits one tick's budget";
    const uint8_t knit = yard.Ids().knitIron;
    uint32_t nearTick = 0, farTick = 0;
    for (uint32_t t = t0 + 1; t <= t0 + 120 && farTick == 0; ++t) {
        yard.RunTo(t);
        if (nearTick == 0 && yard.World().GetVoxel({-8, kG + 2, 0}) == knit) nearTick = t;
        if (farTick == 0 && yard.World().GetVoxel({108, kG + 2, 0}) == knit) farTick = t;
    }
    ASSERT_NE(nearTick, 0u);
    ASSERT_NE(farTick, 0u);
    EXPECT_EQ(nearTick, t0 + 18) << "the first segment waits for the ghost's lead";
    EXPECT_EQ(farTick, t0 + r.flightTicks + 42) << "the last segment starts 14 m along the line: 42 ticks at 20 m/s";
    EXPECT_NE(yard.World().GetVoxel({118, kG + 2, 0}), knit) << "nothing past 16 m";
    std::printf("Wall 16 m: %u knit voxels, cast work %llu (search %llu, ops %llu)\n", r.stats.planned,
                static_cast<unsigned long long>(sim::CastWorkOf(r).Total()), static_cast<unsigned long long>(sim::CastWorkOf(r).search),
                static_cast<unsigned long long>(sim::CastWorkOf(r).ops));
}

// A Line draws Flash Freeze as an ice strip on the ground under the polyline, its Root and Chill in a capsule along it.
TEST(Gesture, FlashFreezeDrawsAnIceStrip) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    const glm::dvec3 eye(-4.0, kGround + 1.6, 0.0625);
    const sim::SpellGesture g = LineOf({GroundQ(0, -3), GroundQ(0, -1), GroundQ(0, 1), GroundQ(0, 3)});
    const uint32_t t0 = yard.simulation.Tick();
    const sim::CastSpellResult r = yard.Cast(sim::kFlashFreeze, 1, eye, glm::dvec3(0.0, kGround, 3.0), g);
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
    ASSERT_EQ(r.zonesStarted.size(), 2u);
    EXPECT_EQ(r.zonesStarted[0].kind, sim::ZoneKind::Root);
    EXPECT_EQ(r.zonesStarted[0].shape.kind, voxel::kShapeCapsule);
    EXPECT_EQ(r.zonesStarted[0].shape.a, g.pointsQ.front());
    EXPECT_EQ(r.zonesStarted[0].shape.b, g.pointsQ.back());
    EXPECT_EQ(r.zonesStarted[0].startTick, std::max<uint32_t>(t0 + r.flightTicks, t0 + yard.table.zoneLeadTicks));
    yard.RunTo(t0 + 80);
    const std::set<VoxelKey> ice = yard.VoxelsOf(yard.Ids().ice, {-16, kG - 2, -32}, {16, kG + 4, 32});
    EXPECT_EQ(ice.size(), r.stats.planned);
    // 2 m wide (16 voxels) and 6 m long, one voxel on the ground.
    EXPECT_EQ(ice.size(), 16u * 49u);
    for (const auto& [x, y, z] : ice) {
        EXPECT_EQ(y, kG);
        EXPECT_GE(x, -8);
        EXPECT_LT(x, 8);
    }
}

// A Line points Punch's shove along the stroke's last segment; the fist stays at the release point's aim.
TEST(Gesture, PunchShovesAlongTheLastSegment) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    const glm::dvec3 eye(0.0625, kGround + 1.6, 0.0625);
    const sim::SpellGesture g = LineOf({GroundQ(2, -1), GroundQ(2, 0), GroundQ(2, 1)});   // drawn along +z
    const sim::CastSpellResult r = yard.Cast(sim::kPunch, 1, eye, glm::dvec3(2.0, kGround, 1.0), g);
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(r.flightTicks, 0) << "the caster is the projectile";
    ASSERT_FALSE(r.zonesStarted.empty());
    const sim::Zone& shove = r.zonesStarted[0];
    ASSERT_EQ(shove.kind, sim::ZoneKind::Shove);
    const glm::ivec3 axis = shove.shape.b - shove.shape.a;
    EXPECT_EQ(axis.x, 0);
    EXPECT_EQ(axis.y, 0);
    EXPECT_GT(axis.z, 0);
    EXPECT_EQ(r.manaCost, 900);
}

// --- projectiles ---------------------------------------------------------------------------------------------------

// Every effect of a spell lands when its projectile arrives: flight = ceil(dist * 60 / speed) ticks (Burst 80 m/s,
// Pierce 240 m/s), the ops at T_run + flight, the zones at max(that, T_run + the lead).
TEST(Projectile, EffectsLandOnArrival) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    // Flash Freeze 20 m away along the ground: the eye 1.6 m up; the hit about 20.06 m away: 16 ticks at 80 m/s.
    const glm::dvec3 eye(-10.0, kGround + 1.6, 0.0625);
    const uint32_t t0 = yard.simulation.Tick();
    const sim::CastSpellResult r = yard.Cast(sim::kFlashFreeze, 1, eye, glm::dvec3(10.0, kGround, 0.0625));
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(r.flightTicks, sim::FlightTicks(yard.table, glm::ivec3(glm::round(eye * 128.0)), r.hitQ, 80));
    EXPECT_GE(r.flightTicks, 15);
    EXPECT_LE(r.flightTicks, 16);
    EXPECT_EQ(r.zoneTick, t0 + std::max<uint32_t>(r.flightTicks, yard.table.zoneLeadTicks));
    for (const sim::Zone& z : r.zonesStarted) EXPECT_EQ(z.startTick, t0 + std::max<uint32_t>(r.flightTicks, yard.table.zoneLeadTicks));
    EXPECT_TRUE(r.groups.empty()) << "nothing lands at T_run";
    const uint8_t ice = yard.Ids().ice;
    const glm::ivec3 lo(48, kG - 2, -40), hi(112, kG + 4, 40);
    yard.RunTo(t0 + r.flightTicks - 1);
    EXPECT_TRUE(yard.VoxelsOf(ice, lo, hi).empty()) << "in flight";
    yard.RunTo(t0 + r.flightTicks);
    EXPECT_EQ(yard.VoxelsOf(ice, lo, hi).size(), r.stats.planned) << "landed on arrival";

    // Shatter Spike at a wall 12 m away: 3 ticks at 240 m/s; the bore and the rime land together.
    for (int y = kG; y < kG + 24; ++y)
        for (int z = -8; z < 8; ++z)
            for (int x = 96; x < 104; ++x) yard.World().SetVoxel({x, y, z}, yard.Ids().stone);
    const glm::dvec3 eye2(0.0625, kGround + 1.0, 0.0625);
    const uint32_t t1 = yard.simulation.Tick();
    const sim::CastSpellResult spike = yard.Cast(sim::kShatterSpike, 1, eye2, eye2 + glm::dvec3(1.0, 0.0, 0.0));
    ASSERT_EQ(spike.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(spike.flightTicks, 3);
    EXPECT_EQ(spike.zoneTick, t1 + 24) << "the lead is longer than the flight";
    const glm::ivec3 face(96, kG + 8, 0);
    EXPECT_EQ(yard.World().GetVoxel(face), yard.Ids().stone);
    yard.RunTo(t1 + 2);
    EXPECT_EQ(yard.World().GetVoxel(face), yard.Ids().stone) << "in flight";
    yard.RunTo(t1 + 3);
    EXPECT_NE(yard.World().GetVoxel(face), yard.Ids().stone) << "bored or rimed on arrival";

    // Punch and Dash fly nothing.
    const sim::CastSpellResult punch = yard.Cast(sim::kPunch, 1, eye2, eye2 + glm::dvec3(0.0, 0.0, 1.0));
    EXPECT_EQ(punch.flightTicks, 0);
}

// --- enemies stop spells (magic.md "Enemies stop spells") ----------------------------------------------------------

namespace {
    /// A cast of player 1 (team 1) with `targets` and `stoppers`; `party` is the caster's party.
    sim::CastSpellResult CastAmong(CastYard& yard, sim::SpellId spell, const glm::dvec3& eye, const glm::dvec3& target,
                                   std::span<const sim::SpellTarget> targets, std::span<const sim::SpellStopper> stoppers = {},
                                   uint8_t party = 0) {
        sim::SpellCast c;
        c.player = 1;
        c.team = 1;
        c.party = party;
        c.spell = spell;
        c.eye = eye;
        c.dir = glm::vec3(glm::normalize(target - eye));
        c.stoppers = stoppers;
        return sim::CastSpell(yard.simulation, yard.table, c, yard.ctx, targets);
    }

    double HitX(const sim::CastSpellResult& r) { return static_cast<double>(r.hitQ.x) / 128.0; }

    /// A stone wall 1 m thick from x = 12 m, 3 m high.
    void BuildWall(CastYard& yard) {
        for (int y = kG; y < kG + 24; ++y)
            for (int z = -16; z < 16; ++z)
                for (int x = 96; x < 104; ++x) yard.World().SetVoxel({x, y, z}, yard.Ids().stone);
    }
}

// A Burst projectile stops at the first enemy on its line; a team mate or a party member never stops it.
TEST(EnemyStop, ABurstStopsAtTheFirstEnemyAndPassesFriends) {
    const glm::dvec3 eye(-10.0, kGround + 1.6, 0.0625);
    const glm::dvec3 aim(10.0, kGround, 0.0625);
    {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        const sim::CastSpellResult free = CastAmong(yard, sim::kFlashFreeze, eye, aim, {});
        ASSERT_EQ(free.refusal, sim::SpellRefusal::None);
        EXPECT_GT(HitX(free), 9.0) << "no enemy: the ground at the aim";
        EXPECT_EQ(free.stats.stoppedPlayer, 0);
    }
    {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        const sim::SpellTarget targets[] = {{3, 2, glm::vec3(4.0f, kGround, 0.0625f)}, {2, 2, glm::vec3(0.0f, kGround, 0.0625f)}};
        const sim::CastSpellResult r = CastAmong(yard, sim::kFlashFreeze, eye, aim, targets);
        ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
        EXPECT_EQ(r.stats.stoppedPlayer, 2) << "the nearer enemy";
        EXPECT_LT(HitX(r), 0.5);
        EXPECT_GT(HitX(r), -1.0);
        EXPECT_GE(r.hitQ.y, kTopQ) << "the stop point is on the ground under the hit";
    }
    {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        const sim::SpellTarget mate[] = {{2, 1, glm::vec3(0.0f, kGround, 0.0625f)}};
        const sim::CastSpellResult r = CastAmong(yard, sim::kFlashFreeze, eye, aim, mate);
        EXPECT_EQ(r.stats.stoppedPlayer, 0) << "a team mate";
        EXPECT_GT(HitX(r), 9.0);
    }
    {
        // A player of no team (a sandbox session, the offline game's scripts) never stops a spell.
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        const sim::SpellTarget loner[] = {{2, sim::kNoTeam, glm::vec3(0.0f, kGround, 0.0625f)}};
        const sim::CastSpellResult r = CastAmong(yard, sim::kFlashFreeze, eye, aim, loner);
        EXPECT_EQ(r.stats.stoppedPlayer, 0) << "a player of no team";
        EXPECT_GT(HitX(r), 9.0);
    }
    {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        const sim::SpellTarget member[] = {{2, 2, glm::vec3(0.0f, kGround, 0.0625f), 1}};
        const sim::CastSpellResult r = CastAmong(yard, sim::kFlashFreeze, eye, aim, member, {}, 1);
        EXPECT_EQ(r.stats.stoppedPlayer, 0) << "a party member of another team";
        EXPECT_GT(HitX(r), 9.0);
    }
    {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        const sim::SpellStopper goblin[] = {{7, glm::vec3(0.0f, kGround, 0.0625f)}};
        const sim::CastSpellResult r = CastAmong(yard, sim::kFlashFreeze, eye, aim, {}, goblin);
        EXPECT_EQ(r.stats.stoppedGoblin, 7) << "a goblin stops it as an enemy does";
        EXPECT_LT(HitX(r), 0.5);
    }
}

// The Fireball is a Pierce that acts at a point: the first enemy on its line stops it (no bore passes on), and its blast
// and splash land there; a goblin stops it as an enemy does.
TEST(EnemyStop, TheFireballStopsAtTheFirstEnemy) {
    const glm::dvec3 eye(0.0625, kGround + 0.9, 0.0625);   // under a goblin's 1.1 m
    {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        BuildWall(yard);
        const sim::SpellTarget targets[] = {{2, 2, glm::vec3(4.0f, kGround, 0.0625f)}, {3, 2, glm::vec3(8.0f, kGround, 0.0625f)}};
        const sim::CastSpellResult r = CastAmong(yard, sim::kFireball, eye, eye + glm::dvec3(1.0, 0.0, 0.0), targets);
        ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
        EXPECT_EQ(r.stats.stoppedPlayer, 2) << "the nearer enemy";
        EXPECT_EQ(r.stats.pierced, 0u) << "no bore";
        EXPECT_LT(HitX(r), 4.5);
    }
    {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        BuildWall(yard);
        const sim::SpellStopper goblin[] = {{5, glm::vec3(6.0f, kGround, 0.0625f)}};
        const sim::CastSpellResult r = CastAmong(yard, sim::kFireball, eye, eye + glm::dvec3(1.0, 0.0, 0.0), {}, goblin);
        ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
        EXPECT_EQ(r.stats.stoppedGoblin, 5);
        EXPECT_LT(HitX(r), 6.5);
    }
    for (const bool led : {false, true}) {   // a foe on its way across: the ball meets it only where both are at one tick
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        BuildWall(yard);
        const float flight = (6.0f - 0.35f - 0.0625f) / (50.0f / 60.0f);
        sim::SpellStopper goblin[] = {{5, glm::vec3(6.0f, kGround, 0.0625f)}};
        goblin[0].velocity = glm::vec3(0.0f, 0.0f, 0.3f);
        if (led) goblin[0].feet.z -= 0.3f * flight;
        const sim::CastSpellResult r = CastAmong(yard, sim::kFireball, eye, eye + glm::dvec3(1.0, 0.0, 0.0), {}, goblin);
        ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
        EXPECT_EQ(r.stats.stoppedGoblin, led ? 5 : 0);
        if (led) EXPECT_NEAR(HitX(r), 5.7, 0.3);
        else EXPECT_GT(HitX(r), 11.5);
    }
    {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        BuildWall(yard);
        const sim::CastSpellResult r = CastAmong(yard, sim::kFireball, eye, eye + glm::dvec3(1.0, 0.0, 0.0), {});
        ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
        EXPECT_GT(HitX(r), 11.5) << "no enemy: the wall";
    }
}

// A Plume projectile (Wildfire) stops at an enemy in front of the wall it was aimed at.
TEST(EnemyStop, APlumeStopsAtAnEnemyBeforeTheWall) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    BuildWall(yard);
    const glm::dvec3 eye(0.0625, kGround + 1.6, 0.0625);
    const sim::SpellTarget enemy[] = {{2, 2, glm::vec3(6.0f, kGround, 0.0625f)}};
    const sim::CastSpellResult r = CastAmong(yard, sim::kWildfire, eye, eye + glm::dvec3(1.0, 0.0, 0.0), enemy);
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(r.stats.stoppedPlayer, 2);
    EXPECT_LT(HitX(r), 6.5);
}

// A Flow arc (Pitchfall) stops at an enemy standing where it would land.
TEST(EnemyStop, AFlowArcStopsAtAnEnemyOnItsPath) {
    const glm::dvec3 eye(0.0625, kGround + 1.6, 0.0625);
    const glm::dvec3 aim(8.0, kGround, 0.0625);
    double landed = 0.0;
    {
        CastYard yard;
        ASSERT_TRUE(yard.initialized);
        const sim::CastSpellResult free = CastAmong(yard, sim::kPitchfall, eye, aim, {});
        ASSERT_EQ(free.refusal, sim::SpellRefusal::None);
        landed = HitX(free);
        ASSERT_GT(landed, 2.0);
    }
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    const sim::SpellTarget enemy[] = {{2, 2, glm::vec3(static_cast<float>(landed - 0.5), kGround, 0.0625f)}};
    const sim::CastSpellResult r = CastAmong(yard, sim::kPitchfall, eye, aim, enemy);
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(r.stats.stoppedPlayer, 2);
    EXPECT_LT(HitX(r), landed);
}

// A Pierce bore (Rebar Lance) passes through every enemy on its line, hits each once, and still bores the wall.
TEST(EnemyStop, APierceHitsEveryEnemyOnItsLineOnce) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    BuildWall(yard);
    const glm::dvec3 eye(0.0625, kGround + 0.9, 0.0625);   // under a goblin's 1.1 m
    const sim::SpellTarget targets[] = {{2, 2, glm::vec3(4.0f, kGround, 0.0625f)},
                                        {3, 2, glm::vec3(8.0f, kGround, 0.0625f)},
                                        {4, 1, glm::vec3(6.0f, kGround, 0.0625f)}};   // a team mate
    const sim::SpellStopper goblin[] = {{5, glm::vec3(10.0f, kGround, 0.0625f)}};
    const sim::CastSpellResult r = CastAmong(yard, sim::kRebarLance, eye, eye + glm::dvec3(1.0, 0.0, 0.0), targets, goblin);
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
    EXPECT_EQ(r.stats.pierced, 3u) << "two enemies and the goblin";
    EXPECT_EQ(r.stats.stoppedPlayer, 0) << "a Pierce is not stopped";
    // The players' hits land with the bore at the flight's end; the goblins' go at once through the goblin path.
    std::vector<sim::SpellDamage> damage = r.damage;
    const uint32_t last = yard.simulation.Tick() + r.flightTicks + 2;
    while (yard.simulation.Tick() < last) {
        yard.simulation.StepPhysics();
        const sim::ScheduledResult s = sim::RunScheduled(yard.simulation, yard.table, yard.ctx, yard.simulation.Tick(), targets);
        damage.insert(damage.end(), s.damage.begin(), s.damage.end());
    }
    int p2 = 0, p3 = 0, p4 = 0, g5 = 0;
    for (const sim::SpellDamage& d : damage) {
        if (d.spell != sim::kRebarLance) continue;
        p2 += d.player == 2 ? 1 : 0;
        p3 += d.player == 3 ? 1 : 0;
        p4 += d.player == 4 ? 1 : 0;
        g5 += d.goblin == 5 ? 1 : 0;
    }
    EXPECT_EQ(p2, 1);
    EXPECT_EQ(p3, 1);
    EXPECT_EQ(p4, 0) << "a team mate is never hit";
    EXPECT_EQ(g5, 1);
    EXPECT_GT(HitX(r), 11.5) << "the bore reaches the wall";
}

// A Rise whose start is in the air (the old checks refused it) makes Rising Spire's stairs from the start's own height.
TEST(Gesture, ARiseInTheAirStillMakesStairs) {
    CastYard yard;
    ASSERT_TRUE(yard.initialized);
    const glm::dvec3 eye(-3.0, kGround + 1.6, 0.0625);
    const glm::ivec3 up(0, 128, 0);
    sim::SpellGesture rise = LineOf({GroundQ(1, 0) + up * 2, GroundQ(2, 0) + up * 3, GroundQ(3, 0) + up * 4});
    rise.kind = sim::GestureKind::Rise;
    rise.form = static_cast<uint8_t>(sim::Form::Plume);
    const uint32_t t0 = yard.simulation.Tick();
    const sim::CastSpellResult r = yard.Cast(sim::kRisingSpire, 1, eye, glm::dvec3(1.0, kGround + 2.0, 0.0), rise);
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
    EXPECT_EQ(r.stats.riseShape, static_cast<uint8_t>(sim::RiseKind::Stairs));
    EXPECT_GT(r.stats.planned, 0u);
    yard.RunTo(t0 + 120);
    const std::set<VoxelKey> stairs = yard.VoxelsOf(yard.Ids().knitIron, {-16, kG, -16}, {64, kG + 64, 16});
    EXPECT_EQ(stairs.size(), r.stats.planned);
    int low = kG + 64;
    for (const auto& [x, y, z] : stairs) low = std::min(low, y);
    EXPECT_GE(low, kG + 12) << "the first step hangs near the start's height (2 m up), not on the ground";
}

// A hand-made point far outside the world (int32 extremes) cannot overflow the fit: it is pulled in to the reach.
TEST(Gesture, AFarPointIsPulledInWithoutOverflow) {
    const sim::SpellTable t = sim::BuildSpellTable(kVoxel);
    const glm::ivec3 eye = GroundQ(0, 0) + glm::ivec3(0, 207, 0);
    constexpr int32_t kMax = std::numeric_limits<int32_t>::max(), kMin = std::numeric_limits<int32_t>::min();
    sim::SpellGesture g = LineOf({GroundQ(1, 0), glm::ivec3(kMax, kMax, kMax), glm::ivec3(kMin, kMax, kMin)});
    sim::FitGesture(t, sim::kBarricadeWave, eye, g);
    for (const glm::ivec3& p : g.pointsQ) {
        const glm::i64vec3 d = glm::i64vec3(p) - glm::i64vec3(eye);
        EXPECT_LE(d.x * d.x + d.y * d.y + d.z * d.z, int64_t{t.gestureReachQ} * t.gestureReachQ);
    }
    EXPECT_LE(sim::GesturePathQ(g.pointsQ), t.gesturePathQ);
}
