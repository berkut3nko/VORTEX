// Molten Pour's stream (docs/design/magic.md "Molten Pour's pour (decided 2026-12-08)", "The stream"): while the
// Charge level holds Molten Pour, a pulse is due every streamPeriodTicks; each pulse costs streamMana, leaves the hands
// and pours streamVolume voxels; too little mana makes the stream dry until the hold ends.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr double kEye = 1.62;
    constexpr float kVs = 0.125f;
    constexpr int G = 96;   // flat ground: voxels y < 96, its top at 12 m
    constexpr double kGround = G * 0.125;

    sim::SimulationConfig StreamConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVs;
        config.world.windowSize = {8, 6, 8};
        config.physics.maxBodies = 1024;
        config.physics.maxBodyPairs = 2048;
        config.physics.maxContactConstraints = 2048;
        config.physics.threads = 1;
        return config;
    }

    struct StreamYard {
        StreamYard() : simulation(StreamConfig()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(G, ids.grass, ids.stone));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
            table = sim::BuildSpellTable(kVs);
            ctx.walls = sim::WindowWalls(simulation.World());
        }

        /// One pulse from a player standing at the origin, looking along `dir`.
        sim::CastSpellResult Pulse(const glm::vec3& dir, sim::SpellId spell = sim::kMoltenPour) {
            sim::SpellCast c;
            c.player = 1;
            c.team = 1;
            c.spell = spell;
            c.inputTick = simulation.Tick();
            c.eye = glm::dvec3(0.0625, kGround + kEye, 0.0625);
            c.dir = glm::normalize(dir);
            c.stream = true;
            return sim::CastSpell(simulation, table, c, ctx, {});
        }

        void Step() {
            sim::RunScheduled(simulation, table, ctx, simulation.Tick(), {});
            simulation.StepPhysics();
            if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
        }

        uint32_t Count(const glm::ivec3& min, const glm::ivec3& max, uint8_t id) {
            uint32_t n = 0;
            for (int z = min.z; z < max.z; ++z)
                for (int y = min.y; y < max.y; ++y)
                    for (int x = min.x; x < max.x; ++x) n += simulation.World().GetVoxel({x, y, z}) == id ? 1u : 0u;
            return n;
        }

        sim::Simulation simulation;
        sim::SpellTable table;
        sim::CastContext ctx;
        bool initialized = false;
    };
}

// The pulse rule: due on the hold's first tick and every streamPeriodTicks after it, none after the release; a new hold
// starts its own count.
TEST(Stream, PulsesEveryPeriodWhileHeldAndStopsOnRelease) {
    const sim::SpellTable table = sim::BuildSpellTable(kVs);
    const uint32_t period = table.spells[sim::kMoltenPour].pour.streamPeriodTicks;
    ASSERT_GT(period, 0u);
    sim::CastContext ctx;
    uint32_t due = 0, first = 0;
    for (uint32_t tick = 100; tick < 100 + 4 * period + 1; ++tick)
        if (sim::StreamPulseDue(ctx, table, 1, true, sim::kMoltenPour, tick)) {
            if (due == 0) first = tick;
            ++due;
        }
    EXPECT_EQ(first, 100u);
    EXPECT_EQ(due, 5u);
    EXPECT_FALSE(sim::StreamPulseDue(ctx, table, 1, false, sim::kMoltenPour, 100 + 4 * period + 1));
    EXPECT_FALSE(ctx.casters[1].streaming);
    EXPECT_TRUE(sim::StreamPulseDue(ctx, table, 1, true, sim::kMoltenPour, 100 + 4 * period + 5)) << "a new hold pours at once";
    // A spell with no stream never pulses, and a held Charge on it ends a stream.
    EXPECT_FALSE(sim::StreamPulseDue(ctx, table, 1, true, sim::kRisingSpire, 100 + 5 * period + 5));
    EXPECT_FALSE(ctx.casters[1].streaming);
}

// Too little mana makes the stream dry: it stays dry while the hold lasts, even when the pool refills, and a new hold
// pours again.
TEST(Stream, RunsDryAndStaysDryUntilTheHoldEnds) {
    const sim::SpellTable table = sim::BuildSpellTable(kVs);
    sim::CastContext ctx;
    ctx.casters[1].mana = 0;
    ctx.casters[1].manaTick = 1000;
    EXPECT_FALSE(sim::StreamPulseDue(ctx, table, 1, true, sim::kMoltenPour, 1000));
    EXPECT_TRUE(ctx.casters[1].dry);
    uint32_t due = 0;
    for (uint32_t tick = 1001; tick < 2000; ++tick) due += sim::StreamPulseDue(ctx, table, 1, true, sim::kMoltenPour, tick) ? 1u : 0u;
    EXPECT_EQ(due, 0u);
    sim::StreamPulseDue(ctx, table, 1, false, sim::kMoltenPour, 2000);
    EXPECT_TRUE(sim::StreamPulseDue(ctx, table, 1, true, sim::kMoltenPour, 2001));
}

// One pulse: it leaves the hands at the stream's speed, costs streamMana, and lays at most streamVolume voxels of slag
// that set into knit. A spell with no stream is refused as a pulse.
TEST(Stream, APulseCostsItsManaAndPoursASmallPuddle) {
    StreamYard yard;
    ASSERT_TRUE(yard.initialized);
    const sim::SpellDef& def = yard.table.spells[sim::kMoltenPour];
    const sim::CastSpellResult r = yard.Pulse(glm::vec3(0.0f, -0.5f, -1.0f));
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
    EXPECT_EQ(r.manaCost, def.pour.streamMana);
    EXPECT_LT(r.hitQ.z, 0);
    EXPECT_LT(r.hitQ.z, -16 * 8) << "the pulse lands more than a metre out";
    EXPECT_GT(r.hitQ.z, -16 * 8 * 5) << "and within five metres";
    const uint32_t end = yard.simulation.Tick() + r.flightTicks + sim::PourSettleTicks(sim::StreamedSpell(def)) + 2;
    while (yard.simulation.Tick() <= end) yard.Step();
    const glm::ivec3 lo(-64, G - 2, -96), hi(64, G + 16, 32);
    const uint32_t knit = yard.Count(lo, hi, yard.simulation.WorldMaterialIds().knitIron);
    std::printf("stream: one pulse landed %d q out, %u knit\n", -r.hitQ.z, knit);
    EXPECT_GT(knit, def.pour.streamVolume / 2u);
    EXPECT_LE(knit, uint32_t{def.pour.streamVolume});
    EXPECT_EQ(yard.Count(lo, hi, yard.simulation.WorldMaterialIds().slag), 0u);
    EXPECT_EQ(yard.Pulse(glm::vec3(0.0f, -0.5f, -1.0f), sim::kRisingSpire).refusal, sim::SpellRefusal::NotBuilt);
}

// A held stream from a full pool: pulses every streamPeriodTicks until the pool runs dry in a few seconds; the metal
// piles up where it lands.
TEST(Stream, AHeldStreamDrainsAFullPoolInAFewSeconds) {
    StreamYard yard;
    ASSERT_TRUE(yard.initialized);
    const uint32_t start = yard.simulation.Tick();
    uint32_t pulses = 0, refused = 0, dryTick = 0;
    for (uint32_t i = 0; i < 900 && dryTick == 0; ++i) {
        const uint32_t tick = yard.simulation.Tick();
        if (sim::StreamPulseDue(yard.ctx, yard.table, 1, true, sim::kMoltenPour, tick)) {
            const sim::CastSpellResult r = yard.Pulse(glm::vec3(0.0f, -0.45f, -1.0f));
            if (r.refusal == sim::SpellRefusal::None) ++pulses;
            else ++refused;
        }
        if (yard.ctx.casters[1].dry) dryTick = tick;
        yard.Step();
    }
    const double seconds = (dryTick - start) / 60.0;
    std::printf("stream: %u pulses, %u refused, dry after %.2f s\n", pulses, refused, seconds);
    EXPECT_GT(dryTick, start);
    EXPECT_GE(seconds, 2.5);
    EXPECT_LE(seconds, 6.0);
    EXPECT_GE(pulses, 12u);
    EXPECT_EQ(refused, 0u);
}
