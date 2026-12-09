// Metal builds (docs/design/magic.md "Metal builds"): Molten Pour cast into a hole fills it level with the ground
// around it, and a pour on level ground keeps its old pool.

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

    sim::SimulationConfig BuildConfig() {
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

    struct BuildYard {
        BuildYard() : simulation(BuildConfig()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(G, ids.grass, ids.stone));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
            table = sim::BuildSpellTable(kVs);
            ctx.walls = sim::WindowWalls(simulation.World());
        }

        /// Pours at `target` (lobbed there by a Fall gesture) and, with `settle`, runs past the last Set.
        sim::CastSpellResult Pour(const glm::dvec3& target, bool settle = true) {
            const glm::dvec3 eye(0.0625, kGround + kEye, 0.0625);
            sim::SpellCast c;
            c.player = 1;
            c.team = 1;
            c.spell = sim::kMoltenPour;
            c.eye = eye;
            c.dir = glm::vec3(glm::normalize(target - eye));
            c.gesture.kind = sim::GestureKind::Fall;
            c.gesture.pointsQ = {Q(target + glm::dvec3(0.0, 1.0, 0.0)), Q(target)};
            castTick = simulation.Tick();
            const sim::CastSpellResult r = sim::CastSpell(simulation, table, c, ctx, {});
            if (settle) RunTo(castTick + r.flightTicks + sim::PourSettleTicks(table.spells[sim::kMoltenPour]) + 2);
            return r;
        }

        void RunTo(uint32_t last) {
            while (simulation.Tick() <= last) {
                sim::RunScheduled(simulation, table, ctx, simulation.Tick(), {});
                simulation.StepPhysics();
                if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
            }
        }

        uint32_t Count(const glm::ivec3& min, const glm::ivec3& max, uint8_t id) {
            uint32_t n = 0;
            for (int z = min.z; z < max.z; ++z)
                for (int y = min.y; y < max.y; ++y)
                    for (int x = min.x; x < max.x; ++x) n += simulation.World().GetVoxel({x, y, z}) == id ? 1u : 0u;
            return n;
        }

        static glm::ivec3 Q(const glm::dvec3& m) {
            return {static_cast<int32_t>(std::llround(m.x * 128.0)), static_cast<int32_t>(std::llround(m.y * 128.0)),
                    static_cast<int32_t>(std::llround(m.z * 128.0))};
        }

        sim::Simulation simulation;
        sim::SpellTable table;
        sim::CastContext ctx;
        bool initialized = false;
        uint32_t castTick = 0;
    };
}

// A blast crater (the left-click blast, 1 m) 5 m out: the pour fills every carved voxel under the ground's top with
// knit and puts nothing above it.
TEST(MetalBuild, MoltenPourFillsACraterLevel) {
    BuildYard yard;
    ASSERT_TRUE(yard.initialized);
    const sim::PlayerTuning tuning;
    const glm::dvec3 hit(5.0, kGround, 0.0625);
    sim::BlastAt(yard.simulation, voxel::QuantizeSphere(hit / static_cast<double>(kVs), static_cast<double>(tuning.castRadius / kVs)),
                 voxel::QuantizePower(tuning.castPower), yard.simulation.WorldMaterialIds().grass);
    const glm::ivec3 lo(40 - 12, G - 12, -12), hi(40 + 12, G, 12);
    const uint32_t hole = yard.Count(lo, hi, 0);
    ASSERT_GT(hole, 500u);
    const sim::CastSpellResult r = yard.Pour(glm::dvec3(5.0, kGround - 0.8, 0.0625));
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
    const uint8_t knit = yard.simulation.WorldMaterialIds().knitIron;
    const uint32_t filled = yard.Count(lo, hi, knit);
    std::printf("metal build: a crater of %u voxels, %u filled with knit\n", hole, filled);
    EXPECT_EQ(yard.Count(lo, hi, 0), 0u) << "no air left under the ground's top";
    EXPECT_EQ(filled, hole);
    EXPECT_EQ(yard.Count({lo.x - 16, G, lo.z - 16}, {hi.x + 16, G + 8, hi.z + 16}, knit), 0u) << "nothing above the ground";
    EXPECT_EQ(yard.Count({lo.x - 16, G, lo.z - 16}, {hi.x + 16, G + 8, hi.z + 16}, yard.simulation.WorldMaterialIds().slag), 0u);
}

// A trench longer than the pour's reach: the part within the pour's 3 m box fills level, the rest stays open.
TEST(MetalBuild, MoltenPourFillsATrenchLevelWithinItsReach) {
    BuildYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.simulation.World().FillBox({28, G - 4, -64}, {36, G, 64}, 0);   // 1 m wide, 0.5 m deep, 16 m long
    const sim::CastSpellResult r = yard.Pour(glm::dvec3(4.0, kGround - 0.5, 0.0625));
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
    const uint8_t knit = yard.simulation.WorldMaterialIds().knitIron;
    EXPECT_EQ(yard.simulation.World().GetVoxel({32, G - 1, 0}), knit) << "filled to the ground's top";
    EXPECT_EQ(yard.simulation.World().GetVoxel({32, G - 4, 0}), knit) << "from the floor";
    EXPECT_EQ(yard.simulation.World().GetVoxel({32, G, 0}), 0) << "nothing above";
    EXPECT_EQ(yard.simulation.World().GetVoxel({32, G - 2, 50}), 0) << "out of reach";
}

// On level ground there is no hole: the pour grid spreads a thick puddle round the landing (magic.md "Molten Pour's
// pour"), about its volume, all of it set at the end.
TEST(MetalBuild, MoltenPourOnLevelGroundSpreadsAThickPuddle) {
    BuildYard yard;
    ASSERT_TRUE(yard.initialized);
    const sim::CastSpellResult r = yard.Pour(glm::dvec3(5.0, kGround, 0.0625));
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
    const sim::SpellDef& d = yard.table.spells[sim::kMoltenPour];
    EXPECT_GT(r.stats.planned, d.pour.volume / 2u);
    EXPECT_LE(r.stats.planned, d.pour.volume + d.pour.volume / 2u);
    const uint8_t knit = yard.simulation.WorldMaterialIds().knitIron;
    EXPECT_EQ(yard.Count({-16, G, -64}, {96, G + 16, 64}, knit), r.stats.planned) << "all of it set";
    EXPECT_EQ(yard.Count({-16, G, -64}, {96, G + 16, 64}, yard.simulation.WorldMaterialIds().slag), 0u);
    EXPECT_GT(yard.Count({38, G + 2, -2}, {42, G + 3, 2}, knit), 0u) << "three voxels thick or more at the landing";
}

// Down a slope the metal runs further than across flat ground, and less runs back over the level ground behind.
TEST(MetalBuild, MoltenPourRunsDownASlope) {
    BuildYard flat, slope;
    ASSERT_TRUE(flat.initialized && slope.initialized);
    // Level ground to x = 40 (5 m out), then an incline: the ground falls one voxel every 3 columns toward +x.
    for (int x = 40; x < 120; ++x) {
        const int top = G - (x - 40) / 3;
        if (top < G) slope.simulation.World().FillBox({x, top, -64}, {x + 1, G, 64}, 0);
    }
    const sim::CastSpellResult rf = flat.Pour(glm::dvec3(5.0, kGround, 0.0625));
    const sim::CastSpellResult rs = slope.Pour(glm::dvec3(5.0, kGround, 0.0625));
    ASSERT_EQ(rf.refusal, sim::SpellRefusal::None) << sim::ToString(rf.refusal);
    ASSERT_EQ(rs.refusal, sim::SpellRefusal::None) << sim::ToString(rs.refusal);
    // The reach from the landing column, in voxels along x.
    const auto reach = [](BuildYard& yard, const sim::CastSpellResult& r, int sign) {
        const uint8_t knit = yard.simulation.WorldMaterialIds().knitIron;
        const int from = r.hitQ.x >> 4;
        int far = 0;
        for (int d = 1; d < 80; ++d)
            if (yard.Count({from + sign * d, G - 40, -24}, {from + 1 + sign * d, G + 24, 24}, knit) > 0) far = d;
        return far;
    };
    const int flatDown = reach(flat, rf, 1), slopeDown = reach(slope, rs, 1), slopeUp = reach(slope, rs, -1);
    std::printf("metal build: the pour reaches %d voxels on flat ground, %d down the slope, %d up it (landed at x %d)\n", flatDown,
                slopeDown, slopeUp, rs.hitQ.x >> 4);
    EXPECT_GE(rs.hitQ.x >> 4, 36) << "landed at the top of the incline";
    EXPECT_GT(slopeDown, flatDown + 8);
    EXPECT_LE(slopeUp, flatDown);
    // Less metal stays behind the landing, over the level ground: the rest drains down the incline.
    const auto behind = [](BuildYard& yard, const sim::CastSpellResult& r) {
        return yard.Count({-24, G - 40, -24}, {r.hitQ.x >> 4, G + 24, 24}, yard.simulation.WorldMaterialIds().knitIron);
    };
    const uint32_t flatBehind = behind(flat, rf), slopeBehind = behind(slope, rs);
    std::printf("metal build: %u voxels behind the landing on flat ground, %u on the slope\n", flatBehind, slopeBehind);
    EXPECT_LT(slopeBehind * 4u, flatBehind * 3u) << "less runs back over the level ground behind";
}

// The pour lands in waves from the landing on, its thin crust sets while its thick core is still slag, and all of
// it is knit at PourSettleTicks.
TEST(MetalBuild, MoltenPourLandsInWavesAndTheCrustSetsFirst) {
    BuildYard yard;
    ASSERT_TRUE(yard.initialized);
    const sim::CastSpellResult r = yard.Pour(glm::dvec3(5.0, kGround, 0.0625), false);
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
    const uint8_t knit = yard.simulation.WorldMaterialIds().knitIron, slag = yard.simulation.WorldMaterialIds().slag;
    const glm::ivec3 lo(-16, G, -64), hi(96, G + 16, 64);
    const uint32_t landed = yard.castTick + r.flightTicks;
    yard.RunTo(landed - 1);
    EXPECT_EQ(yard.Count(lo, hi, slag), 0u) << "in flight";
    yard.RunTo(landed);
    const uint32_t first = yard.Count(lo, hi, slag);
    EXPECT_GT(first, 0u) << "the first wave with the landing";
    EXPECT_LT(first, r.stats.planned) << "the rest later";
    bool crustWhileCore = false;
    const uint32_t settle = landed + sim::PourSettleTicks(yard.table.spells[sim::kMoltenPour]);
    for (uint32_t t = landed + 1; t <= settle; ++t) {
        yard.RunTo(t);
        crustWhileCore = crustWhileCore || (yard.Count(lo, hi, knit) > 0 && yard.Count(lo, hi, slag) > 0);
    }
    EXPECT_TRUE(crustWhileCore) << "knit and slag at once";
    EXPECT_EQ(yard.Count(lo, hi, slag), 0u);
    EXPECT_EQ(yard.Count(lo, hi, knit), r.stats.planned);
}

// The metal heats what it touches: an iron plate in the ground under the landing glows hot, then cools back.
TEST(MetalBuild, MoltenPourHeatsTheIronItTouches) {
    BuildYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.simulation.WorldMaterialIds();
    yard.simulation.World().FillBox({36, G - 1, -4}, {44, G, 4}, m.iron);
    const sim::CastSpellResult r = yard.Pour(glm::dvec3(5.0, kGround, 0.0625), false);
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
    EXPECT_GT(r.stats.heated, 0u);
    const uint32_t landed = yard.castTick + r.flightTicks;
    yard.RunTo(landed + 2);
    EXPECT_GT(yard.Count({36, G - 1, -4}, {44, G, 4}, m.ironHot), 0u) << "hot under the metal";
    yard.RunTo(landed + yard.table.spells[sim::kMoltenPour].heatLifetimeTicks + sim::PourSettleTicks(yard.table.spells[sim::kMoltenPour]));
    EXPECT_EQ(yard.Count({36, G - 1, -4}, {44, G, 4}, m.ironHot), 0u) << "cooled";
}
