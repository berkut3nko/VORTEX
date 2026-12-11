// Molten Pour's stream (docs/design/magic.md "Molten Pour's pour (decided 2026-12-08)", "The stream"): while the
// Charge level holds Molten Pour, a pulse is due every streamPeriodTicks; each pulse costs streamMana, leaves the hands
// and pours streamVolume voxels; too little mana makes the stream dry until the hold ends.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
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

// A held stream from a full pool: pulses every streamPeriodTicks until the pool runs dry after several seconds (about
// 5.2 s at 3.75 mana a pulse; [foe-1]: no regeneration while it pours, each pulse is a cast; 5.7 s at 6.5 mana with it). The aim sweeps to and fro across about 2 m, as a player's
// does: about 35 pulses at one spot pile the metal up to the hands, and the next pulses are refused Missed (no mana).
TEST(Stream, AHeldStreamDrainsAFullPoolInAFewSeconds) {
    StreamYard yard;
    ASSERT_TRUE(yard.initialized);
    const uint32_t start = yard.simulation.Tick();
    uint32_t pulses = 0, refused = 0, dryTick = 0;
    for (uint32_t i = 0; i < 900 && dryTick == 0; ++i) {
        const uint32_t tick = yard.simulation.Tick();
        if (sim::StreamPulseDue(yard.ctx, yard.table, 1, true, sim::kMoltenPour, tick)) {
            const uint32_t k = (pulses + refused) % 20;
            const float across = -0.6f + 0.12f * static_cast<float>(k < 10 ? k : 20 - k);
            const sim::CastSpellResult r = yard.Pulse(glm::vec3(across, -0.45f, -1.0f));
            if (r.refusal == sim::SpellRefusal::None) ++pulses;
            else ++refused;
        }
        if (yard.ctx.casters[1].dry) dryTick = tick;
        yard.Step();
    }
    const double seconds = (dryTick - start) / 60.0;
    std::printf("stream: %u pulses, %u refused, dry after %.2f s\n", pulses, refused, seconds);
    EXPECT_GT(dryTick, start);
    EXPECT_GE(seconds, 4.5) << "a full pool pours for several seconds (3.8 s at 8 mana a pulse)";
    EXPECT_LE(seconds, 8.0);
    EXPECT_GE(pulses, 25u);
    EXPECT_EQ(refused, 0u);
}

// The playtest of 2026-12-09 ("metal pour consume to much mana"): a useful pour costs about half the pool (since
// [foe-1] no regeneration runs while it pours). Pulses aimed at one spot pile up into a pile about 2 m across that blocks a path (at 8 mana
// and 48 voxels a pulse half the pool bought 10 pulses: 219 knit voxels, 1.6 m).
TEST(Stream, AUsefulPuddleTakesAboutHalfThePool) {
    StreamYard yard;
    ASSERT_TRUE(yard.initialized);
    const uint32_t start = yard.simulation.Tick();
    const uint16_t pool = yard.table.manaPool;
    uint32_t pulses = 0, stopTick = 0;
    // Hold until the pool is half spent (the regeneration counted), then release.
    for (uint32_t i = 0; i < 1200 && stopTick == 0; ++i) {
        const uint32_t tick = yard.simulation.Tick();
        if (pool - sim::ManaAt(yard.table, yard.ctx.casters[1], tick) >= pool / 2) stopTick = tick;
        else if (sim::StreamPulseDue(yard.ctx, yard.table, 1, true, sim::kMoltenPour, tick) &&
                 yard.Pulse(glm::vec3(0.0f, -0.45f, -1.0f)).refusal == sim::SpellRefusal::None)
            ++pulses;
        yard.Step();
    }
    ASSERT_GT(stopTick, start);
    for (int i = 0; i < 600; ++i) yard.Step();   // every pulse lands and sets
    // The puddle's extent: the columns that hold knit over the ground.
    const uint8_t knitId = yard.simulation.WorldMaterialIds().knitIron;
    int minX = 1 << 20, maxX = -(1 << 20), minZ = 1 << 20, maxZ = -(1 << 20);
    uint32_t knit = 0;
    for (int z = -96; z < 32; ++z)
        for (int x = -64; x < 64; ++x)
            for (int y = G; y < G + 12; ++y)
                if (yard.simulation.World().GetVoxel({x, y, z}) == knitId) {
                    ++knit;
                    minX = std::min(minX, x), maxX = std::max(maxX, x), minZ = std::min(minZ, z), maxZ = std::max(maxZ, z);
                }
    const double acrossX = (maxX - minX + 1) * kVs, acrossZ = (maxZ - minZ + 1) * kVs;
    std::printf("stream: half the pool poured %u pulses in %.2f s: %u knit voxels, %.2f x %.2f m\n", pulses, (stopTick - start) / 60.0, knit,
                acrossX, acrossZ);
    EXPECT_GE(pulses, 13u) << "half the pool pours about 3 s";
    EXPECT_GE(knit, 400u);
    EXPECT_GE(std::min(acrossX, acrossZ), 1.7) << "half the pool blocks a path";
}

// The owner, 2026-12-09: "increase molten pour force of pouring stream". Aimed level, the jet lands about twice as far
// out as the 7 m/s stream did, and pours twice the metal a second.
TEST(Stream, TheJetThrowsFarAndPoursFast) {
    const auto levelReach = [](uint32_t speedFine, uint16_t volume) {
        StreamYard yard;
        EXPECT_TRUE(yard.initialized);
        yard.table.spells[sim::kMoltenPour].pour.streamSpeedFine = speedFine;
        yard.table.spells[sim::kMoltenPour].pour.streamVolume = volume;
        const sim::CastSpellResult r = yard.Pulse(glm::vec3(0.0f, 0.0f, -1.0f));
        EXPECT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
        std::printf("stream: speed %u fine, %u voxels: lands %.2f m out after %u ticks, %u visits\n", speedFine, unsigned{volume},
                    -r.hitQ.z / 128.0, r.flightTicks, r.stats.visits);
        return -r.hitQ.z / 128.0;
    };
    const sim::SpellTable table = sim::BuildSpellTable(kVs);
    const sim::PourDef& p = table.spells[sim::kMoltenPour].pour;
    const double before = levelReach(static_cast<uint32_t>(std::lround(7.0 / kVs / 60.0 * 4096.0)), 48);
    const double after = levelReach(p.streamSpeedFine, p.streamVolume);
    const double perSecond = 60.0 / p.streamPeriodTicks;
    std::printf("stream: reach %.2f -> %.2f m; %.0f voxels and %.1f mana a second\n", before, after, p.streamVolume * perSecond,
                p.streamMana / 60.0 * perSecond);
    EXPECT_GE(after, 5.0) << "a forceful jet";
    EXPECT_GE(after, 1.6 * before);
    EXPECT_GE(p.streamVolume * perSecond, 480.0);
}

// The playtest of 2026-12-10 ("molten pour locked to one direction (like west) ... should pour stream along players
// crosshair"): a pulse follows the player's aim. Yaws of 0, 90, 180 and 270 degrees and a pitch down and up (the
// PlayerInput integers, as a server reads them): the landing and the set metal lie along the aim, and the four yaws
// give the same reach.
TEST(Stream, APulseFollowsTheAim) {
    struct Aim {
        uint16_t yaw;
        int16_t pitch;
    };
    const int16_t down = sim::QuantizePitch(-0.45f), up = sim::QuantizePitch(0.2f);
    const Aim aims[] = {{0, down}, {16384, down}, {32768, down}, {49152, down}, {0, up}, {16384, up}, {32768, up}, {49152, up}};
    double reach[2][4] = {};
    for (size_t a = 0; a < std::size(aims); ++a) {
        StreamYard yard;
        ASSERT_TRUE(yard.initialized);
        const glm::vec3 dir = sim::LookDirection(aims[a].yaw, aims[a].pitch);
        const glm::dvec2 flat = glm::normalize(glm::dvec2(dir.x, dir.z));
        const sim::CastSpellResult r = yard.Pulse(dir);
        ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << "yaw " << aims[a].yaw << ": " << sim::ToString(r.refusal);
        // The landing, from the eye (0.0625 m = 8 q on x and z).
        const glm::dvec2 hit((r.hitQ.x - 8) / 128.0, (r.hitQ.z - 8) / 128.0);
        const double along = glm::dot(hit, flat), across = std::abs(hit.x * flat.y - hit.y * flat.x);
        const uint32_t end = yard.simulation.Tick() + r.flightTicks + sim::PourSettleTicks(sim::StreamedSpell(yard.table.spells[sim::kMoltenPour])) + 2;
        while (yard.simulation.Tick() <= end) yard.Step();
        // The set metal's middle.
        const uint8_t knitId = yard.simulation.WorldMaterialIds().knitIron;
        glm::dvec2 sum(0.0);
        uint32_t knit = 0;
        for (int z = -96; z < 96; ++z)
            for (int x = -96; x < 96; ++x)
                for (int y = G - 2; y < G + 16; ++y)
                    if (yard.simulation.World().GetVoxel({x, y, z}) == knitId) {
                        sum += glm::dvec2((x + 0.5) * kVs - 0.0625, (z + 0.5) * kVs - 0.0625);
                        ++knit;
                    }
        ASSERT_GT(knit, 0u) << "yaw " << aims[a].yaw;
        const glm::dvec2 mid = sum / static_cast<double>(knit);
        const double midAlong = glm::dot(mid, flat), midAcross = std::abs(mid.x * flat.y - mid.y * flat.x);
        std::printf("stream: yaw %5u pitch %6d: lands %.2f m along, %.2f across; %u knit, middle %.2f along, %.2f across\n",
                    unsigned{aims[a].yaw}, int{aims[a].pitch}, along, across, knit, midAlong, midAcross);
        EXPECT_GT(along, 1.0) << "yaw " << aims[a].yaw << " pitch " << aims[a].pitch << ": the pulse lands ahead of the eye";
        EXPECT_LT(across, 0.25) << "yaw " << aims[a].yaw << " pitch " << aims[a].pitch << ": on the aim's line";
        EXPECT_GT(midAlong, 0.8 * along) << "yaw " << aims[a].yaw << " pitch " << aims[a].pitch << ": the metal lies where it landed";
        EXPECT_LT(midAcross, 0.5) << "yaw " << aims[a].yaw << " pitch " << aims[a].pitch << ": the metal stays on the aim's line";
        reach[a / 4][a % 4] = along;
    }
    for (int p = 0; p < 2; ++p)
        for (int k = 1; k < 4; ++k) EXPECT_NEAR(reach[p][k], reach[p][0], 0.2) << "every yaw reaches as far";
    EXPECT_GT(reach[1][0], reach[0][0]) << "aimed up, the jet lands further out";
}
