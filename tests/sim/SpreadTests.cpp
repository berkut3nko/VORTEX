// Fire offline (docs/design/spread.md stage S1): the driver's logical steps and credit, the step's independence of chunk
// order and threads, fire across chunk faces, the Kindle caps, stage changes that re-cook nothing, a burnout that
// releases what it held, a burning piece that lights the floor where it lands, and pitch (magic.md's Thermal) that
// burns out by the rule and lights timber, offline and in a session ([spread-S2]: the step as MapMask ops, budgets).

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVs = 0.125f;
    constexpr int G = 96;                         // flat stone ground: voxels y < 96, its top at 12 m
    constexpr double kGround = G * 0.125;
    constexpr double kEye = 1.62;

    sim::SimulationConfig SpreadConfig(unsigned threads = 2, bool spread = true) {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = threads;
        config.world.voxelSize = kVs;
        config.world.windowSize = {8, 6, 8};
        config.physics.maxBodies = 1024;
        config.physics.maxBodyPairs = 2048;
        config.physics.maxContactConstraints = 2048;
        config.physics.threads = 1;
        config.spread = spread;
        return config;
    }

    /// Flat stone ground, the window loaded round the origin; the fire driven tick by tick as the engine does.
    struct SpreadYard {
        explicit SpreadYard(unsigned threads = 2, bool spread = true) : simulation(SpreadConfig(threads, spread)) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(G, ids.stone, ids.stone));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
        }
        voxel::World& World() { return simulation.World(); }
        const voxel::WorldMaterials& Ids() const { return simulation.WorldMaterialIds(); }

        /// One tick: the driver, then physics (or a whole Step with `focus`, so terrain colliders follow).
        std::vector<sim::BlastResult> Tick(const glm::dvec3* focus = nullptr) {
            std::vector<sim::BlastResult> out = driver.Tick(simulation, &edits);
            if (focus != nullptr) {
                const glm::dvec3 points[] = {*focus};
                simulation.Step(points);
            } else {
                simulation.StepPhysics();
            }
            if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
            return out;
        }
        /// Ticks until the driver has run `steps` more logical steps.
        void Steps(uint32_t steps) {
            const uint32_t target = driver.StepIndex() + steps;
            while (driver.StepIndex() < target) Tick();
        }
        uint32_t Count(const glm::ivec3& min, const glm::ivec3& max, const std::function<bool(uint8_t)>& keep) {
            uint32_t n = 0;
            for (int z = min.z; z < max.z; ++z)
                for (int y = min.y; y < max.y; ++y)
                    for (int x = min.x; x < max.x; ++x) n += keep(World().GetVoxel({x, y, z})) ? 1u : 0u;
            return n;
        }
        bool Burning(uint8_t id) const { return voxel::WorldSpreadTable().kind[id] == voxel::SpreadKind::Burning; }
        uint64_t Hash() const {
            const voxel::World& world = simulation.World();
            return voxel::WorldHash(world, world.WindowMinChunk(), world.WindowMinChunk() + world.WindowSize()).hash;
        }
        static glm::dvec3 M(const glm::ivec3& v) { return (glm::dvec3(v) + glm::dvec3(0.5)) * static_cast<double>(kVs); }

        sim::Simulation simulation;
        sim::SpreadDriver driver;
        std::vector<voxel::VoxelEdit> edits;
        bool initialized = false;
    };

    sim::SpellGesture GestureOf(sim::GestureKind kind, std::vector<glm::ivec3> points) {
        sim::SpellGesture g;
        g.kind = kind;
        g.pointsQ = std::move(points);
        return g;
    }
    glm::ivec3 Q(const glm::dvec3& metres) {
        return {static_cast<int32_t>(std::llround(metres.x * 128.0)), static_cast<int32_t>(std::llround(metres.y * 128.0)),
                static_cast<int32_t>(std::llround(metres.z * 128.0))};
    }
}

// A stage change keeps every collider: the terrain re-cooks nothing; a burnout re-cooks the chunk.
TEST(Spread, ShapeUnchangedSkipsRecook) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.Ids();
    yard.World().FillBox({8, G, 8}, {16, G + 8, 16}, m.planks);
    const glm::dvec3 focus = SpreadYard::M({12, G + 4, 12});
    // The colliders round the block are built and installed: until no build happens for 12 ticks.
    uint32_t quiet = 0, built = yard.simulation.Terrain().Stats().built;
    for (int i = 0; i < 600 && quiet < 12; ++i) {
        yard.Tick(&focus);
        const uint32_t now = yard.simulation.Terrain().Stats().built;
        quiet = now == built ? quiet + 1 : 0;
        built = now;
    }
    const physics::TerrainColliderStats before = yard.simulation.Terrain().Stats();
    ASSERT_EQ(yard.driver.Kindle(yard.simulation, SpreadYard::M({8, G, 8}), 0.3), sim::KindleResult::Done);
    while (yard.driver.Stats().burnedOut == 0 && yard.driver.StepIndex() < 30) {
        yard.Tick(&focus);
        if (yard.driver.Stats().burnedOut == 0) {
            EXPECT_EQ(yard.simulation.Terrain().Stats().built, before.built) << "no re-cook while only stages change";
        }
    }
    const physics::TerrainColliderStats staged = yard.simulation.Terrain().Stats();
    EXPECT_GT(staged.recooksSkipped, before.recooksSkipped);
    EXPECT_GT(yard.driver.Stats().recooksSkipped, 0u);
    // Burn on until something burnt out: then its chunk is re-cooked.
    while (yard.driver.Stats().burnedOut == 0) yard.Tick(&focus);
    for (int i = 0; i < 3; ++i) yard.Tick(&focus);
    EXPECT_GT(yard.simulation.Terrain().Stats().built, staged.built);
    EXPECT_GT(yard.driver.Stats().recooks, 0u);
}

// The step index counts logical steps only: a spent credit holds slots and the fire with them; a wood voxel still
// burns out within K + B x pace = 88 logical steps.
TEST(Spread, StepClockCountsLogicalSteps) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.Ids();
    yard.World().FillBox({8, G, 8}, {20, G + 4, 20}, m.wood);
    const glm::ivec3 lit(12, G, 12);
    ASSERT_EQ(yard.driver.Kindle(yard.simulation, SpreadYard::M(lit), 0.1), sim::KindleResult::Done);
    ASSERT_EQ(yard.World().GetVoxel(lit), m.woodK1);
    yard.driver.SetCredit(-4 * sim::kSpreadWorkPerStep);   // refills of one step each: three slots wait
    const uint32_t s0 = yard.driver.StepIndex();
    for (uint32_t i = 0; i < 3 * sim::kSpreadSlotTicks; ++i) yard.Tick();
    EXPECT_EQ(yard.driver.StepIndex(), s0) << "three slots waited";
    EXPECT_EQ(yard.driver.Stats().slotsWaited, 3u);
    EXPECT_EQ(yard.World().GetVoxel(lit), m.woodK1) << "nothing moved while the credit was spent";
    uint32_t steps = 0;
    while (yard.World().GetVoxel(lit) != m.charredWood && steps < 200) {
        yard.Steps(1);
        ++steps;
    }
    EXPECT_LE(steps, 88u);
    std::printf("wood voxel: charred after %u logical steps\n", steps);
}

// Nothing burning: every slot is still a logical step (the index advances alone), so a fire lit later meets the same
// phase as on any other machine.
TEST(Spread, PhaseGatedContentAdvancesWithNothingElseAwake) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    for (uint32_t i = 0; i < 10 * sim::kSpreadSlotTicks; ++i) yard.Tick();
    EXPECT_EQ(yard.driver.StepIndex(), 10u);
    EXPECT_EQ(yard.driver.Stats().silentSteps, 10u);
    EXPECT_EQ(yard.driver.Stats().steps, 0u);
}

// A timber yard over 3 x 2 x 3 chunks: one worker, four workers, four workers in reverse chunk order: equal worlds.
TEST(Spread, ResultIndependentOfChunkOrderAndThreads) {
    std::vector<uint64_t> hashes;
    std::vector<uint64_t> burnt;
    for (const auto& [threads, reverse] : {std::pair{1u, false}, std::pair{4u, false}, std::pair{4u, true}}) {
        SpreadYard yard(threads);
        ASSERT_TRUE(yard.initialized);
        yard.driver.reverseOrder = reverse;
        const voxel::WorldMaterials& m = yard.Ids();
        // Planks floors and walls, wood posts, a leaf layer: timber across chunk faces, edges and corners.
        yard.World().FillBox({8, G, 8}, {88, G + 1, 88}, m.planks);
        for (int x = 8; x < 88; x += 12) yard.World().FillBox({x, G + 1, 8}, {x + 2, G + 40, 88}, m.planks);
        for (int z = 10; z < 88; z += 16) yard.World().FillBox({8, G + 1, z}, {88, G + 30, z + 2}, m.wood);
        yard.World().FillBox({8, G + 40, 8}, {88, G + 41, 88}, m.leaves);
        ASSERT_EQ(yard.driver.Kindle(yard.simulation, SpreadYard::M({8, G, 8}), 0.5), sim::KindleResult::Done);
        yard.Steps(100);
        hashes.push_back(yard.Hash());
        burnt.push_back(yard.driver.Stats().burnedOut);
        EXPECT_GT(yard.driver.Stats().awakeMax, 1u);
    }
    EXPECT_GT(burnt[0], 0u);
    EXPECT_EQ(hashes[0], hashes[1]) << "threads";
    EXPECT_EQ(hashes[0], hashes[2]) << "chunk order";
    EXPECT_EQ(burnt[0], burnt[2]);
}

// A planks slab across a chunk face, lit in the first chunk: the second catches.
TEST(Spread, FireCrossesChunkFaces) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.Ids();
    yard.World().FillBox({20, G, 4}, {44, G + 1, 12}, m.planks);
    ASSERT_EQ(yard.driver.Kindle(yard.simulation, SpreadYard::M({20, G, 8}), 0.2), sim::KindleResult::Done);
    yard.Steps(60);
    const uint32_t beyond = yard.Count({32, G, 4}, {44, G + 1, 12}, [&m](uint8_t id) { return id != m.planks; });
    EXPECT_GT(beyond, 0u) << "the fire crossed x = 32";
}

// Sixteen burning chunks within 32 m of a hit: a Kindle there is refused, and lights nothing.
TEST(Spread, KindleCapsRefuse) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.Ids();
    for (int cx = 0; cx < 4; ++cx)
        for (int cz = 0; cz < 4; ++cz) yard.World().FillBox({cx * 32 + 4, G, cz * 32 + 4}, {cx * 32 + 6, G + 2, cz * 32 + 6}, m.woodB1);
    yard.World().FillBox({60, G, 60}, {64, G + 4, 64}, m.planks);
    for (uint32_t i = 0; i <= sim::kSpreadSlotTicks; ++i) yard.Tick();   // a slot indexes what the edits lit
    EXPECT_EQ(yard.driver.BurningChunks(), 16u);
    EXPECT_EQ(yard.driver.Kindle(yard.simulation, SpreadYard::M({62, G, 62}), 0.5), sim::KindleResult::TooMuchFire);
    EXPECT_EQ(yard.World().GetVoxel({62, G, 62}), m.planks);
    EXPECT_EQ(yard.driver.Stats().kindlesRefused, 1u);
}

// Four planks posts under a heavy stone slab, one post kindled at its foot: before that post is gone, the load check
// finds the other three cannot carry the slab and releases it.
TEST(Spread, BurnoutReleasesAStructure) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.Ids();
    const int x0 = 16, z0 = 16, side = 24, post = 2, high = 24;
    for (const int x : {x0, x0 + side - post})
        for (const int z : {z0, z0 + side - post}) yard.World().FillBox({x, G, z}, {x + post, G + high, z + post}, m.planks);
    yard.World().FillBox({x0, G + high, z0}, {x0 + side, G + high + 4, z0 + side}, m.stone);
    ASSERT_EQ(yard.driver.Kindle(yard.simulation, SpreadYard::M({x0, G, z0}), 0.3), sim::KindleResult::Done);
    bool released = false;
    for (uint32_t step = 0; step < 300 && !released; ++step) {
        yard.Steps(1);
        released = yard.driver.Stats().releases > 0;
    }
    EXPECT_TRUE(released);
    EXPECT_GT(yard.simulation.IslandSearchCheck().neckReleases, 0u) << "the load check released it";
    EXPECT_EQ(yard.World().GetVoxel({x0 + side / 2, G + high + 1, z0 + side / 2}), 0) << "the slab fell";
}

// A burning wood beam on a support that burns out: the site check releases it, and when it would have fallen to the
// planks floor below, the floor under its lowest burning voxel catches.
TEST(Spread, FallingBurningPieceLightsFloor) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.Ids();
    yard.World().FillBox({4, G, 4}, {60, G + 1, 40}, m.planks);                       // the floor
    yard.World().FillBox({8, G + 1, 20}, {12, G + 40, 24}, m.stone);                  // a stone pillar
    const uint8_t lastPlanks = static_cast<uint8_t>(m.planksB1 + 5);
    yard.World().FillBox({10, G + 40, 20}, {12, G + 43, 22}, lastPlanks);             // a support about to burn out
    yard.World().FillBox({10, G + 43, 20}, {40, G + 45, 22}, m.woodB1);               // the beam on it, past the pillar
    yard.World().FillBox({30, G + 38, 20}, {40, G + 43, 22}, m.woodB1);               // its far end hangs lower
    uint32_t releaseTick = 0;
    for (uint32_t step = 0; step < 40 && releaseTick == 0; ++step) {
        yard.Steps(1);
        if (yard.driver.Stats().releases > 0) releaseTick = yard.simulation.Tick();
    }
    ASSERT_NE(releaseTick, 0u) << "the beam was released";
    EXPECT_EQ(yard.World().GetVoxel({20, G + 43, 20}), 0) << "the beam left the terrain";
    // Its lowest burning voxel is (30, G + 38, 20) (lowest y, then z, then x); the floor under it at y = G.
    const int64_t drop = 38;
    const int64_t fallSq1024 = std::llround(2.0 * kVs / 9.81 / (1.0 / 3600.0) * 1024.0);
    const uint32_t fallTicks = static_cast<uint32_t>(sim::ISqrt64(drop * fallSq1024 / 1024)) + 1u;
    bool caught = false;
    while (yard.simulation.Tick() <= releaseTick + fallTicks + 12 && !caught) {
        yard.Tick();
        caught = yard.Burning(yard.World().GetVoxel({30, G, 20}));
    }
    EXPECT_TRUE(caught) << "the floor under the beam caught within " << fallTicks + 12 << " ticks of the release";
    EXPECT_EQ(yard.driver.Stats().landingsEmitted, 1u);
    std::printf("landing: released at tick %u, fall %u ticks\n", releaseTick, fallTicks);
}

// Pitch offline: laid at its first burn stage, it burns out by the rule within 4 x 10 steps; as a source it lights
// the planks wall beside it, and the fire climbs the wall to its top; a wood post on its other side never catches
// (pitch's last stage is under wood's side delay), and nothing under it burns.
TEST(Spread, PitchClimbsAndLightsTimber) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.Ids();
    yard.World().FillBox({40, G, 0}, {41, G + 24, 16}, m.planks);       // a planks wall, 3 m high
    // Elsewhere: pitch on a planks block, wood beside the pitch.
    yard.World().FillBox({20, G, 20}, {24, G + 2, 24}, m.planks);
    yard.World().FillBox({21, G + 2, 21}, {23, G + 3, 23}, m.pitch);
    yard.World().FillBox({23, G + 2, 21}, {24, G + 3, 23}, m.wood);
    voxel::VoxelMask mask(glm::ivec3(1, 1, 16));
    for (int z = 0; z < 16; ++z) mask.Set(glm::ivec3(0, 0, z), true);
    const sim::WorldOp pitch = sim::WorldOp::MapMasked(voxel::Map_Pitch, glm::ivec3(39, G, 0), mask);
    ASSERT_EQ(sim::ApplyOp(yard.World(), pitch).changed, 16u);
    EXPECT_EQ(yard.World().GetVoxel({39, G, 8}), m.pitch);
    yard.Steps(45);
    EXPECT_EQ(yard.Count({39, G, 0}, {40, G + 1, 16}, [&m](uint8_t id) { return id >= m.pitch && id <= m.pitchLast; }), 0u)
        << "the pitch burnt out";
    EXPECT_GT(yard.Count({40, G, 0}, {41, G + 1, 16}, [&m](uint8_t id) { return id != m.planks; }), 0u) << "the wall's foot caught";
    yard.Steps(80);
    EXPECT_GT(yard.Count({40, G + 20, 0}, {41, G + 24, 16}, [&m](uint8_t id) { return id != m.planks; }), 0u) << "the fire climbed the wall";
    EXPECT_EQ(yard.Count({23, G + 2, 21}, {24, G + 3, 23}, [&m](uint8_t id) { return id == m.wood; }), 2u) << "pitch never lights wood beside it";
    EXPECT_EQ(yard.Count({20, G, 20}, {24, G + 2, 24}, [&m](uint8_t id) { return id == m.planks; }), 32u) << "nor the planks under it";
    EXPECT_GE(yard.driver.Stats().lowestStepIgnition, G);
}

// [spread-S2] A session world (sim::ServerConfig) runs the fire as the offline game does: two servers fed the same
// Pitchfall and driven by their own drivers have equal worlds, and the pitch burns out by the rule within
// kPitchBurnoutTicks of its landing (two slots of slack: the first step waits for a slot). Offline alike.
TEST(Spread, PitchBurnsOutInASessionAndOffline) {
    EXPECT_TRUE(sim::ServerConfig(SpreadConfig(2, false)).spread) << "a session server runs the fire";
    const auto castPitchfall = [](sim::Simulation& simulation, sim::CastContext& ctx, const sim::SpellTable& table) {
        sim::SpellCast c;
        c.player = 1;
        c.team = 1;
        c.spell = sim::kPitchfall;
        c.eye = glm::dvec3(0.0625, kGround + kEye, 0.0625);
        c.dir = glm::vec3(1.0f, 0.0f, 0.0f);
        c.gesture = GestureOf(sim::GestureKind::Fall, {Q({4.0, kGround + 0.5, 0.0625}), Q({4.0, kGround, 0.0625})});
        return sim::CastSpell(simulation, table, c, ctx, {});
    };
    const sim::SpellTable table = sim::BuildSpellTable(kVs);
    const auto pitchIn = [](sim::Simulation& simulation) {
        const voxel::WorldMaterials& m = simulation.WorldMaterialIds();
        uint32_t n = 0;
        for (int z = -48; z < 48; ++z)
            for (int y = G - 2; y < G + 8; ++y)
                for (int x = -16; x < 80; ++x) {
                    const uint8_t id = simulation.World().GetVoxel({x, y, z});
                    n += id >= m.pitch && id <= m.pitchLast ? 1u : 0u;
                }
        return n;
    };
    std::vector<uint64_t> hashes;
    for (int i = 0; i < 3; ++i) {
        const bool session = i < 2;
        sim::Simulation simulation(session ? sim::ServerConfig(SpreadConfig(2, true)) : SpreadConfig(2, true));
        voxel::MaterialLibrary scratch;
        const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
        ASSERT_TRUE(simulation.Initialize(voxel::CreateFlatGenerator(G, ids.grass, ids.stone)));
        simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
        sim::CastContext ctx;
        ctx.walls = sim::WindowWalls(simulation.World());
        sim::SpreadDriver driver;
        const uint32_t t0 = simulation.Tick();
        const sim::CastSpellResult r = castPitchfall(simulation, ctx, table);
        ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
        const uint32_t landed = t0 + r.flightTicks;
        uint32_t burning = 0;
        while (simulation.Tick() <= landed + sim::kPitchBurnoutTicks + 2 * sim::kSpreadSlotTicks) {
            sim::RunScheduled(simulation, table, ctx, simulation.Tick(), {});
            driver.Tick(simulation);
            if (simulation.Tick() == landed + 1) burning = pitchIn(simulation);
            simulation.StepPhysics();
        }
        EXPECT_GT(burning, 100u) << i;
        EXPECT_EQ(pitchIn(simulation), 0u) << "the fire rule burnt it out (" << (session ? "session" : "offline") << ")";
        EXPECT_GT(driver.Stats().steps, 0u);
        EXPECT_EQ(driver.Stats().mismatched, 0u);
        hashes.push_back(voxel::WorldHash(simulation.World(), simulation.World().WindowMinChunk(),
                                          simulation.World().WindowMinChunk() + simulation.World().WindowSize()).hash);
    }
    EXPECT_EQ(hashes[0], hashes[1]) << "two session servers";
    EXPECT_EQ(hashes[0], hashes[2]) << "a session server and the offline game take one path";
}

// [spread-S2] The step writes only through MapMask ops: a second world that applies the driver's ops in order (as a
// client applies the stream) equals the world the driver stepped, at every slot, and the fire goes out on both.
TEST(Spread, AnotherWorldFedTheOpsBurnsTheSame) {
    SpreadYard a;
    SpreadYard b(2, false);   // no driver of its own: a client
    ASSERT_TRUE(a.initialized && b.initialized);
    const voxel::WorldMaterials& m = a.Ids();
    for (SpreadYard* yard : {&a, &b}) {
        yard->World().FillBox({0, G, 0}, {40, G + 1, 40}, m.planks);                 // a floor across chunk faces
        yard->World().FillBox({0, G + 1, 0}, {1, G + 24, 40}, m.planks);              // a wall on its west edge
        yard->World().FillBox({20, G + 1, 20}, {22, G + 20, 22}, m.wood);            // a post
        yard->World().FillBox({10, G + 20, 10}, {30, G + 21, 30}, m.thatch);         // a thatch roof over the post
        yard->World().FillBox({14, G, 14}, {16, G + 1, 16}, m.water);                // a puddle in the floor: wet timber
        (void)yard->World().TakeEditedChunks();
    }
    std::vector<sim::AppliedOp> ops;
    ASSERT_EQ(a.driver.Kindle(a.simulation, SpreadYard::M({1, G + 1, 1}), sim::kKindleRadiusMetres, nullptr, &ops), sim::KindleResult::Done);
    // A Kindle lights wet timber at the puddle's rim too (a map never reads a neighbour): the rule quenches it.
    ASSERT_EQ(a.driver.Kindle(a.simulation, SpreadYard::M({12, G, 15}), sim::kKindleRadiusMetres, nullptr, &ops), sim::KindleResult::Done);
    uint32_t slots = 0, maxOps = 0;
    while (slots < 2000) {
        const std::vector<sim::BlastResult> sites = a.driver.Tick(a.simulation, nullptr, &ops);
        for (const sim::BlastResult& site : sites)
            for (const sim::AppliedOp& applied : site.ops) ops.push_back(applied);
        maxOps = std::max<uint32_t>(maxOps, static_cast<uint32_t>(ops.size()));
        for (const sim::AppliedOp& applied : ops) {
            EXPECT_TRUE(applied.op.kind == sim::WorldOpKind::MapMask || applied.op.kind == sim::WorldOpKind::MapShape ||
                        applied.op.kind == sim::WorldOpKind::Detach || applied.op.kind == sim::WorldOpKind::ClearMask);
            sim::ApplyOp(b.World(), applied.op);
        }
        ops.clear();
        a.simulation.StepPhysics();
        b.simulation.StepPhysics();
        if (a.simulation.Tick() % sim::kSpreadSlotTicks == 1) {
            ++slots;
            ASSERT_EQ(a.Hash(), b.Hash()) << "slot " << slots;
            if (a.driver.BurningVoxels() == 0 && a.driver.Stats().steps > 0) break;
        }
    }
    EXPECT_EQ(a.driver.BurningVoxels(), 0u) << "the fire went out";
    EXPECT_EQ(a.Count({-8, G, -8}, {48, G + 32, 48}, [&a](uint8_t id) { return a.Burning(id); }), 0u);
    EXPECT_EQ(a.Count({0, G + 20, 0}, {40, G + 21, 40}, [&m](uint8_t id) { return id == m.thatch; }), 0u) << "the roof caught and burnt";
    EXPECT_GT(a.driver.Stats().quenched, 0u) << "the puddle quenched its rim";
    EXPECT_EQ(a.driver.Stats().mismatched, 0u);
    EXPECT_EQ(a.Hash(), b.Hash());
    const sim::SpreadStats& st = a.driver.Stats();
    std::printf("house: %u steps, %llu ops, %llu bytes (max %u a step), %llu ignited, %llu burned out\n", st.steps,
                static_cast<unsigned long long>(st.ops), static_cast<unsigned long long>(st.bytes), st.bytesMax,
                static_cast<unsigned long long>(st.ignited), static_cast<unsigned long long>(st.burnedOut));
}

// [spread-S2] The byte credit: a spent credit holds the slots (the step index does not move) until it refills; the
// burning cap: a driver holding kMaxBurningVoxels lights nothing new, and what burns still burns down.
TEST(Spread, ByteCreditAndBurningCapHoldTheFire) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.Ids();
    yard.World().FillBox({0, G, 0}, {16, G + 1, 16}, m.planks);
    ASSERT_EQ(yard.driver.Kindle(yard.simulation, SpreadYard::M({8, G, 8})), sim::KindleResult::Done);
    yard.Steps(2);
    const uint32_t s = yard.driver.StepIndex();
    yard.driver.SetByteCredit(-3 * sim::kSpreadBytesPerStep);
    for (uint32_t t = 0; t < 2 * sim::kSpreadSlotTicks; ++t) yard.Tick();
    EXPECT_EQ(yard.driver.StepIndex(), s) << "two slots waited";
    EXPECT_EQ(yard.driver.Stats().slotsWaitedBytes, 2u);
    yard.Steps(1);
    EXPECT_EQ(yard.driver.StepIndex(), s + 1);

    // A field of pitch over the cap beside a planks strip: nothing new lights while it burns.
    SpreadYard capped;
    ASSERT_TRUE(capped.initialized);
    capped.World().FillBox({-80, G, -80}, {80, G + 2, 46}, m.pitch);   // 160 x 2 x 126 = 40 320 burning voxels
    capped.World().FillBox({-80, G, 46}, {80, G + 2, 48}, m.planks);
    capped.Steps(16);
    EXPECT_GE(capped.driver.Stats().peakBurningVoxels, sim::kMaxBurningVoxels);
    EXPECT_GT(capped.driver.Stats().withheld, 0u);
    EXPECT_EQ(capped.Count({-80, G, 46}, {80, G + 2, 48}, [&m](uint8_t id) { return id != m.planks; }), 0u) << "the front waits";
    capped.Steps(60);
    EXPECT_EQ(capped.Count({-80, G, -80}, {80, G + 2, 46}, [&m](uint8_t id) { return id >= m.pitch && id <= m.pitchLast; }), 0u)
        << "the pitch burnt out under the cap";
}

// [spread-S2] A burning chunk that leaves the window stays in the index (dormant) and burns on when it is loaded again;
// a dormant chunk counts for no cap. Adopt and Forget hand a chunk between zones.
TEST(Spread, ADormantChunkBurnsOnWhenLoadedAgain) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.driver.mayIndex = [](const glm::ivec3&) { return true; };   // a zoned driver: it records dropped chunks
    const voxel::WorldMaterials& m = yard.Ids();
    yard.World().FillBox({0, G, 0}, {8, G + 1, 8}, m.pitch);
    yard.Steps(1);
    const glm::ivec3 chunk = voxel::VoxelToChunk(glm::ivec3(0, G, 0));
    ASSERT_TRUE(yard.driver.Indexes(chunk));
    sim::SpreadDriver other;
    other.Adopt(yard.World(), chunk);
    EXPECT_TRUE(other.Indexes(chunk));
    EXPECT_EQ(other.Stats().adopted, 1u);
    other.Forget(chunk);
    EXPECT_FALSE(other.Indexes(chunk));
    sim::SpreadDriver filtered;
    filtered.mayIndex = [](const glm::ivec3&) { return false; };
    filtered.Adopt(yard.World(), chunk);
    EXPECT_TRUE(filtered.Indexes(chunk)) << "Adopt passes the filter";
    // Move the window away until the chunk unloads (no fire step meanwhile, so it still burns), then back.
    const glm::dvec3 far[] = {glm::dvec3(0.0, kGround, 400.0)};
    for (int i = 0; i < 400 && yard.World().IsChunkLoaded(chunk); ++i) {
        yard.simulation.UpdateStreaming(far[0], far);
        yard.simulation.Jobs().WaitIdle();
    }
    ASSERT_FALSE(yard.World().IsChunkLoaded(chunk));
    yard.Steps(1);
    EXPECT_TRUE(yard.driver.Indexes(chunk)) << "dormant, still indexed";
    EXPECT_EQ(yard.driver.TakeDropped().size(), 1u);
    EXPECT_EQ(yard.driver.BurningChunks(), 0u) << "a dormant chunk counts for no cap";
    const glm::dvec3 home[] = {glm::dvec3(0.0, kGround, 0.0)};
    for (int i = 0; i < 400 && !yard.World().IsChunkLoaded(chunk); ++i) {
        yard.simulation.UpdateStreaming(home[0], home);
        yard.simulation.Jobs().WaitIdle();
    }
    ASSERT_TRUE(yard.World().IsChunkLoaded(chunk));
    EXPECT_GT(yard.Count({0, G, 0}, {8, G + 1, 8}, [&m](uint8_t id) { return id >= m.pitch && id <= m.pitchLast; }), 0u) << "the store kept it";
    yard.Steps(1);
    EXPECT_EQ(yard.driver.BurningChunks(), 1u) << "awake again";
    yard.Steps(60);
    EXPECT_EQ(yard.Count({0, G, 0}, {8, G + 1, 8}, [&m](uint8_t id) { return id >= m.pitch && id <= m.pitchLast; }), 0u)
        << "it burnt out once loaded again";
}

// [spread-S2] A fill that lands after its lifetime still expires (spread.md "[spread-S2]: fire in a session", item 4):
// with a lifetime shorter than the lob's flight, the old owner expired before its pitch landed and the pitch stayed
// for good. Now the owner is due a lifetime after its last band. No fire driver: the registry alone takes it.
TEST(Spread, AFillThatLandsAfterItsLifetimeStillExpires) {
    sim::SpellTable table = sim::BuildSpellTable(kVs);
    table.spells[sim::kPitchfall].lifetimeTicks = 4;
    sim::Simulation simulation(SpreadConfig(2, false));
    voxel::MaterialLibrary scratch;
    const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
    ASSERT_TRUE(simulation.Initialize(voxel::CreateFlatGenerator(G, ids.grass, ids.stone)));
    simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
    sim::CastContext ctx;
    ctx.walls = sim::WindowWalls(simulation.World());
    sim::SpellCast c;
    c.player = 1;
    c.team = 1;
    c.spell = sim::kPitchfall;
    c.eye = glm::dvec3(0.0625, kGround + kEye, 0.0625);
    c.dir = glm::vec3(1.0f, 0.0f, 0.0f);
    c.gesture = GestureOf(sim::GestureKind::Fall, {Q({6.0, kGround + 0.5, 0.0625}), Q({6.0, kGround, 0.0625})});
    const uint32_t t0 = simulation.Tick();
    const sim::CastSpellResult r = sim::CastSpell(simulation, table, c, ctx, {});
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
    ASSERT_GT(r.flightTicks, 4u) << "the fill lands after the lifetime";
    const auto pitchIn = [&simulation, &ids]() {
        uint32_t n = 0;
        for (int z = -48; z < 48; ++z)
            for (int y = G - 2; y < G + 8; ++y)
                for (int x = -16; x < 96; ++x) {
                    const uint8_t id = simulation.World().GetVoxel({x, y, z});
                    n += id >= ids.pitch && id <= ids.pitchLast ? 1u : 0u;
                }
        return n;
    };
    uint32_t most = 0;
    while (simulation.Tick() <= t0 + r.flightTicks + 600) {
        sim::RunScheduled(simulation, table, ctx, simulation.Tick(), {});
        most = std::max(most, pitchIn());
        simulation.StepPhysics();
    }
    EXPECT_GT(most, 0u) << "the pitch landed";
    EXPECT_EQ(pitchIn(), 0u) << "and its owner took it away";
}

// [spread-S2] No fire lights in a spawn area (magic.md "Readability rules" 10: no spell reaches an enemy spawn; fire is
// nobody's, so every spawn area is closed to it): a planks strip that runs into a noFire box burns up to its edge and
// no further, and a spark inside the box lights nothing.
TEST(Spread, NoFireLightsInASpawnArea) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::WorldMaterials& m = yard.Ids();
    yard.driver.noFire = {{glm::ivec3(8, G - 4, -4), glm::ivec3(48, G + 8, 12)}};
    yard.World().FillBox({0, G, 0}, {32, G + 1, 8}, m.planks);
    EXPECT_EQ(yard.driver.Kindle(yard.simulation, SpreadYard::M({20, G, 4})), sim::KindleResult::Nothing) << "a spark in the spawn area";
    EXPECT_GT(yard.driver.Stats().guarded, 0u);
    ASSERT_EQ(yard.driver.Kindle(yard.simulation, SpreadYard::M({2, G, 4})), sim::KindleResult::Done);
    yard.Steps(200);
    EXPECT_LT(yard.Count({0, G, 0}, {8, G + 1, 8}, [&m](uint8_t id) { return id == m.planks; }), 64u) << "the strip outside burned";
    EXPECT_EQ(yard.Count({8, G, 0}, {32, G + 1, 8}, [&m](uint8_t id) { return id != m.planks; }), 0u) << "nothing lit inside";
    EXPECT_GT(yard.driver.Stats().guarded, 1u);
    EXPECT_EQ(yard.driver.BurningVoxels(), 0u) << "the fire outside burnt out";
}

// [foe-7] (enemies.md "[foe-7]: the counters and the ground"): a smuggler's fire pot lays pitch as one world operation and the
// fire rule does the rest.
TEST(GangGround, AFirePotsPitchSparesThePlayerLightsTimberAndBurnsOut) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.World().FillBox({10, G, -8}, {18, G + 6, 8}, yard.Ids().planks);
    sim::CastContext ctx;
    ctx.walls = sim::WindowWalls(yard.World());
    const sim::SpellTarget player{1, 1, glm::vec3(0.0f, static_cast<float>(kGround), 0.0f)};
    const std::optional<sim::AppliedOp> pitch = sim::LightGangFire(yard.simulation, ctx, std::span(&player, 1), glm::vec3(0.3f, static_cast<float>(kGround), 0.0f));
    ASSERT_TRUE(pitch.has_value());
    EXPECT_EQ(pitch->op.kind, sim::WorldOpKind::MapMask);
    EXPECT_GT(pitch->edits.size(), 300u);
    EXPECT_LT(pitch->edits.size(), 650u);
    EXPECT_EQ(yard.World().GetVoxel({0, G, 0}), 0) << "no pitch in the player's cells";
    yard.Steps(25);   // the planks kindle first
    EXPECT_GT(yard.Count({10, G, -8}, {18, G + 6, 8}, [&](uint8_t id) { return yard.Burning(id); }), 0u) << "the timber beside it caught fire";
    // The pot's own pitch is out within the bound of every pitch fill.
    yard.Steps(sim::kPitchBurnoutTicks / sim::kSpreadSlotTicks + 1);
    EXPECT_EQ(yard.Count({-14, G, -14}, {8, G + 1, 14}, [&](uint8_t id) { return id != 0; }), 0u);
}

// A keg digs no crater that meets 6 m round a place where players wake (on the ground plane, at any height).
TEST(GangGround, AKegDigsNoPitWherePlayersWake) {
    const std::array<glm::vec2, 2> wakes{glm::vec2(0.0f, 0.0f), glm::vec2(100.0f, -50.0f)};
    EXPECT_FALSE(sim::KegCarves({0.0f, 10.0f, 0.0f}, wakes));
    EXPECT_FALSE(sim::KegCarves({7.0f, -3.0f, 0.0f}, wakes)) << "its 1.25 m crater still reaches the 6 m";
    EXPECT_TRUE(sim::KegCarves({7.5f, 10.0f, 0.0f}, wakes));
    EXPECT_FALSE(sim::KegCarves({100.0f, 10.0f, -45.0f}, wakes)) << "every wake point counts";
    EXPECT_TRUE(sim::KegCarves({0.0f, 10.0f, 0.0f}, {})) << "no wake point: it carves";
}

TEST(GangGround, NoFireInASpawnAreaAndColdPutsItOut) {
    SpreadYard yard;
    ASSERT_TRUE(yard.initialized);
    sim::CastContext ctx;
    ctx.walls = sim::WindowWalls(yard.World());
    sim::SpawnArea spawn;
    spawn.min = {12, G - 8, -20};
    spawn.max = {60, G + 40, 20};
    spawn.team = 1;
    ctx.spawns = {spawn};
    const float y = static_cast<float>(kGround);
    EXPECT_FALSE(sim::LightGangFire(yard.simulation, ctx, {}, {0.5f, y, 0.0f}).has_value()) << "its disc reaches the area";
    const glm::vec3 at(-2.0f, y, 0.0f);
    ASSERT_TRUE(sim::LightGangFire(yard.simulation, ctx, {}, at).has_value());
    const std::optional<sim::AppliedOp> cold = sim::QuenchGangFire(yard.simulation, at);
    ASSERT_TRUE(cold.has_value());
    EXPECT_EQ(yard.Count({-40, G, -40}, {40, G + 8, 40}, [&](uint8_t id) { return yard.Burning(id); }), 0u);
    EXPECT_FALSE(sim::QuenchGangFire(yard.simulation, at).has_value()) << "nothing burns there any more";
    // A simulation with no fire rule gets no pitch: it would never burn out.
    SpreadYard still(2, false);
    ASSERT_TRUE(still.initialized);
    EXPECT_FALSE(sim::LightGangFire(still.simulation, ctx, {}, at).has_value());
}
