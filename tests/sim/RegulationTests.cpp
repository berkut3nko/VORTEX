// Spell regulation (docs/design/magic.md "Regulation", fight.md "Regulation"): the stone each destructive cast
// removes from a wall (air or knit where stone or planks stood) and the health each hit takes, measured on one yard so the documented figures stay true.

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

    sim::SimulationConfig RegulationConfig() {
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

    /// A wall 8 m deep in front of the caster; a voxel of it that is now air, or knit in a carved socket, was removed
    /// (rime and heat change a voxel's id but remove nothing).
    struct WallYard {
        WallYard(int wallX, bool planks) : simulation(RegulationConfig()), lo(wallX, G, -32), hi(wallX + 64, G + 32, 32) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(G, ids.grass, ids.stone));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
            const voxel::WorldMaterials& m = simulation.WorldMaterialIds();
            simulation.World().FillBox(lo, hi, planks ? m.planks : m.stone);
            table = sim::BuildSpellTable(kVs);
            ctx.walls = sim::WindowWalls(simulation.World());
        }

        /// Casts `spell` level at the wall and runs its follow-ups for one second after the flight.
        uint32_t CastAndCount(sim::SpellId spell) {
            sim::SpellCast c;
            c.player = 1;
            c.team = 1;
            c.spell = spell;
            c.eye = Eye();
            c.dir = glm::vec3(1.0f, 0.0f, 0.0f);
            const sim::CastSpellResult r = sim::CastSpell(simulation, table, c, ctx, {});
            EXPECT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
            const uint32_t last = simulation.Tick() + r.flightTicks + 60;
            while (simulation.Tick() <= last) {
                sim::RunScheduled(simulation, table, ctx, simulation.Tick(), {});
                simulation.StepPhysics();
                if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
            }
            return Removed();
        }

        uint32_t Removed() {
            const uint8_t knit = simulation.WorldMaterialIds().knitIron;
            uint32_t n = 0;
            for (int z = lo.z; z < hi.z; ++z)
                for (int y = lo.y; y < hi.y; ++y)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const uint8_t id = simulation.World().GetVoxel({x, y, z});
                        n += id == 0 || id == knit ? 1u : 0u;
                    }
            return n;
        }

        static glm::dvec3 Eye() { return {0.0625, kGround + kEye, 0.0625}; }

        sim::Simulation simulation;
        sim::SpellTable table;
        sim::CastContext ctx;
        glm::ivec3 lo, hi;
        bool initialized = false;
    };
}

// The left-click blast at the wall's face and every spell that carves stone. The bounds hold the regulation of
// 2026-12-01 (about 40 % less than before it); the printed figures are the ones the design documents.
TEST(Regulation, DestructiveCastsRemoveTheDocumentedStone) {
    {
        WallYard yard(32, false);   // the face at 4 m
        ASSERT_TRUE(yard.initialized);
        const sim::PlayerTuning tuning;
        const glm::dvec3 hit(4.0, kGround + kEye, 0.0625);
        const sim::BlastResult blast =
            sim::BlastAt(yard.simulation, voxel::QuantizeSphere(hit / static_cast<double>(kVs), static_cast<double>(tuning.castRadius / kVs)),
                         voxel::QuantizePower(tuning.castPower), yard.simulation.WorldMaterialIds().stone);
        ASSERT_FALSE(blast.ops.empty());
        const uint32_t removed = yard.Removed();
        std::printf("regulation: blast removed %u voxels\n", removed);
        EXPECT_GT(removed, 0u);
        EXPECT_LE(removed, 1200u);
    }
    struct Case {
        sim::SpellId spell;
        const char* name;
        int wallX;
        bool planks;
        uint32_t bound;
    };
    const Case cases[] = {
        {sim::kRebarLance, "rebar lance", 32, false, 100},
        {sim::kMeltdownBeam, "meltdown beam", 32, false, 200},
        {sim::kShatterSpike, "shatter spike", 32, false, 100},
        {sim::kPunch, "punch (planks)", 12, true, 450},
    };
    for (const Case& c : cases) {
        WallYard yard(c.wallX, c.planks);
        ASSERT_TRUE(yard.initialized);
        const uint32_t removed = yard.CastAndCount(c.spell);
        std::printf("regulation: %s removed %u voxels\n", c.name, removed);
        EXPECT_GT(removed, 0u) << c.name;
        EXPECT_LE(removed, c.bound) << c.name;
    }
}

// The health one hit takes: the blast's centre and every spell's direct, zone, splash and scorch damage.
TEST(Regulation, HitsTakeTheDocumentedHealth) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    const sim::FightRules rules;
    std::printf("regulation: blast centre %d\n", rules.blast.centre);
    for (sim::SpellId s = 0; s < 16; ++s) {
        const sim::SpellDef& d = t.spells[s];
        std::printf("regulation: spell %u direct %u zone %u splash %u scorch %u\n", s, d.directDamage, d.zoneDamage, d.splashDamage, d.scorchDamage);
        EXPECT_LE(d.directDamage, 32u) << int(s);
        EXPECT_LE(d.zoneDamage, 18u) << int(s);
        EXPECT_LE(d.splashDamage, 14u) << int(s);
        EXPECT_LE(d.scorchDamage, 14u) << int(s);
    }
    EXPECT_LE(rules.blast.centre, 42);
    std::printf("regulation: pitch %u/s, burning %u/s, hazard cap %u/s\n", t.pitchHpPerSecond, t.burnHpPerSecond, t.hazardCapHpPerSecond);
    EXPECT_LE(t.hazardCapHpPerSecond, 11u);
}

// Falls under 8 m take nothing, and no fall takes more than 25.
TEST(Regulation, FallsUnderEightMetresAreFreeAndAnyFallTakesAtMost25) {
    const sim::FightRules rules;
    const auto Speed = [](double metres) { return -static_cast<float>(std::sqrt(2.0 * 9.81 * metres)); };
    EXPECT_EQ(sim::FallDamage(rules, Speed(7.9)), 0);
    EXPECT_GT(sim::FallDamage(rules, Speed(9.0)), 0);
    EXPECT_LE(sim::FallDamage(rules, Speed(60.0)), 25);
    EXPECT_EQ(sim::FallDamage(rules, -200.0f), 25);
    for (const double m : {8.0, 10.0, 12.0, 16.0, 20.0, 40.0})
        std::printf("regulation: a fall of %.0f m takes %d\n", m, sim::FallDamage(rules, Speed(m)));
}
