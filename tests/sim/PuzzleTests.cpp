// Puzzles ([pz-1], engine/docs/design/puzzles.md "Proof of solvability"): the sensors against brute-force counts, the
// rune and seal devices, and the rune-pair template stamped on flat ground and solved by a player stepped by the movement
// rule through the server's cast pipeline (sim::CastSpell, sim::RunScheduled), as the summit tower's pilot does. The
// template opens with its stored solution, not without spells, not with the wrong element, and not with blasts.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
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
    constexpr int kG = 96;   // flat ground: voxels y < 96, its top at 12 m
    constexpr float kEye = 1.62f;

    class FlatGround final : public voxel::IWorldGenerator {
    public:
        explicit FlatGround(const voxel::WorldMaterials& m) : m_M(m) {}
        voxel::ChunkContent Generate(const glm::ivec3& coord, voxel::Chunk& chunk) const override {
            constexpr int n = voxel::kChunkSize;
            const int y0 = coord.y * n;
            if (y0 >= kG) return {voxel::ChunkKind::Empty, 0};
            if (y0 + n <= kG - 1) return {voxel::ChunkKind::Uniform, m_M.stone};
            for (int z = 0; z < n; ++z)
                for (int y = 0; y < n; ++y)
                    for (int x = 0; x < n; ++x) {
                        const int wy = y0 + y;
                        chunk.ids[voxel::Chunk::VoxelIndex(x, y, z)] = wy < kG - 1 ? m_M.stone : wy == kG - 1 ? m_M.grass : uint8_t{0};
                    }
            return {voxel::ChunkKind::Dense, 0};
        }
        voxel::HeightBounds VerticalBounds() const override { return {0.0f, 32.0f}; }

    private:
        voxel::WorldMaterials m_M;
    };

    sim::SimulationConfig YardConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 4096;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVoxel;
        config.world.windowSize = {10, 4, 10};
        config.world.fullHeight = true;
        config.physics.maxBodies = 1024;
        config.physics.maxBodyPairs = 2048;
        config.physics.maxContactConstraints = 2048;
        config.physics.threads = 1;
        return config;
    }

    /// Flat ground with a template stamped at the origin, one player and the cast pipeline.
    struct Shrine {
        explicit Shrine(std::string_view name = "rune-pair", bool stamp = true) : simulation(sim::ServerConfig(YardConfig())) {
            voxel::MaterialLibrary scratch;
            ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(std::make_shared<FlatGround>(ids));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, kG * kVoxel, 0.0));
            table = sim::BuildSpellTable(kVoxel);
            ctx.walls = sim::WindowWalls(simulation.World());
            built = sim::BuildPuzzleTemplate(name, simulation.WorldMaterialIds(), kVoxel, glm::ivec3(0, kG, 0), t);
            if (built && stamp) stamped = sim::StampPuzzle(simulation, puzzles, t, 1, true);
            state.position = glm::vec3(t.region.spawn);
            character = simulation.Physics().CreateCharacter(sim::PlayerCharacterDesc(state.position, ctx.tuning));
        }

        /// One tick in the server's order: the player's step, the casts' follow-ups, the puzzles, the mechanisms, physics.
        void Tick(const sim::PlayerInput& input = {}) {
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(0.0, kG * kVoxel, 0.0)};
            simulation.UpdateStreaming(focus);
            const uint32_t tick = simulation.Tick();
            simulation.Terrain().FlushBox(sim::PlayerReach(state.position, ctx.tuning));
            sim::PoseMechanisms(simulation, tick, sim::PlayerReach(state.position, ctx.tuning));
            const sim::PlayerZones zones{&simulation.Zones(), &simulation.World(), tick, static_cast<uint8_t>(1u << 1)};
            sim::StepPlayer(simulation.Physics(), simulation.Terrain(), character, state, input, ctx.tuning, sim::PlayArea{}, zones,
                            simulation.FixedTimeStep());
            const std::vector<sim::SpellTarget> targets = {{1, 1, state.position}};
            sim::RunScheduled(simulation, table, ctx, tick, targets);
            const std::array<glm::vec3, 1> feet = {state.position};
            for (const sim::PuzzleEvent& e : sim::StepPuzzles(simulation, puzzles, tick, feet, sim::kOfflineMechanismLead)) events.push_back(e);
            sim::ShowPuzzleGlyphs(simulation, puzzles, tick);
            sim::StepMechanisms(simulation, tick, true);
            simulation.StepPhysics();
            if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
        }
        void Run(int ticks) {
            for (int i = 0; i < ticks; ++i) Tick();
        }

        /// The player stands at `feet` with a full pool and settles there.
        void Place(const glm::dvec3& feet) {
            state = sim::PlayerState{};
            state.position = glm::vec3(feet) + glm::vec3(0.0f, 0.05f, 0.0f);
            simulation.Physics().SetCharacterState(character, state.position, glm::vec3(0.0f));
            ctx.casters.erase(1);
            Run(20);
        }

        sim::CastSpellResult Cast(sim::SpellId spell, const glm::dvec3& target) {
            sim::SpellCast c;
            c.player = 1;
            c.team = 1;
            c.spell = spell;
            c.inputTick = simulation.Tick();
            c.eye = glm::dvec3(state.position) + glm::dvec3(0.0, kEye, 0.0);
            c.dir = glm::vec3(glm::normalize(target - c.eye));
            c.casterState = &state;
            const std::vector<sim::SpellTarget> targets = {{1, 1, state.position}};
            return sim::CastSpell(simulation, table, c, ctx, targets);
        }

        /// Runs the template's solution with `spells` in place of its own (same length); the ticks to the seal's opening
        /// within `limit`, or 0.
        int Solve(std::span<const sim::SpellId> spells, int limit, std::string* why = nullptr) {
            int t = 0;
            for (size_t k = 0; k < this->t.solution.size(); ++k) {
                const sim::PuzzleStep& step = this->t.solution[k];
                Place(step.stand);
                t += 20;
                const sim::CastSpellResult r = Cast(spells[k], step.aim);
                if (r.refusal != sim::SpellRefusal::None && why) *why += std::string("step ") + std::to_string(k) + " refused: " + sim::ToString(r.refusal) + "; ";
                for (uint32_t i = 0; i < step.waitTicks; ++i, ++t) {
                    Tick();
                    if (Solved()) return t;
                }
            }
            for (; t < limit; ++t) {
                if (Solved()) return t;
                Tick();
            }
            return Solved() ? t : 0;
        }

        bool Solved() const { return !puzzles.sites.empty() && puzzles.sites[0].solved; }
        const sim::PuzzleDevice& Device(size_t i) const { return puzzles.sites[0].devices[i]; }
        int16_t Pos(size_t i) const {
            const scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(Device(i).entity);
            return m ? sim::PositionAt(*m, simulation.Tick()) : int16_t{-1};
        }

        sim::Simulation simulation;
        voxel::WorldMaterials ids;
        sim::SpellTable table;
        sim::CastContext ctx;
        sim::PlayerState state;
        physics::CharacterId character;
        sim::PuzzleTemplate t;
        sim::Puzzles puzzles;
        std::vector<sim::PuzzleEvent> events;
        bool initialized = false, built = false, stamped = false;
    };

    std::vector<sim::SpellId> SolutionSpells(const sim::PuzzleTemplate& t) {
        std::vector<sim::SpellId> out;
        for (const sim::PuzzleStep& s : t.solution) out.push_back(s.spell);
        return out;
    }

    /// Ticks the template may take: its solution's ticks + 10 % (puzzles.md "Proof of solvability"), plus the walks.
    int Budget(const sim::PuzzleTemplate& t) { return static_cast<int>(t.solveTicks * 11 / 10 + 20 * t.solution.size()) + 120; }
}

// ---- Sensors ----------------------------------------------------------------------------------------------------

TEST(Sensors, VoxelKindsMatchABruteForceCount) {
    Shrine s("rune-pair", false);
    ASSERT_TRUE(s.initialized);
    voxel::World& world = s.simulation.World();
    const voxel::WorldMaterials& m = s.simulation.WorldMaterialIds();
    // A 6 x 4 x 6 box with one voxel of every id the sensors read, and some they do not.
    const glm::ivec3 lo(-20, kG, -20), hi(-14, kG + 4, -14);
    const std::array<uint8_t, 13> laid = {m.pitch, m.slag, m.ironHot, m.planksB1, m.ice, m.floe, m.stoneRimed, m.knitIron, m.knitIronRimed,
                                          m.stone, m.water, m.knitIronHot, m.frostSpike};
    for (size_t i = 0; i < laid.size(); ++i) {
        const glm::ivec3 v = lo + glm::ivec3(static_cast<int>(i % 6), 0, static_cast<int>(i / 6));
        sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box(v, v + 1, laid[i]));
    }
    const sim::SensorIds ids = sim::MakeSensorIds(s.simulation.Materials(), m);
    const voxel::MaterialLibrary& lib = s.simulation.Materials();
    const auto brute = [&](sim::SensorKind kind) {
        uint32_t n = 0;
        for (int z = lo.z; z < hi.z; ++z)
            for (int y = lo.y; y < hi.y; ++y)
                for (int x = lo.x; x < hi.x; ++x) {
                    const uint8_t id = world.GetVoxel({x, y, z});
                    if (id == 0) continue;
                    const uint32_t f = lib.Get(voxel::kWorldPalette, id).flags;
                    bool in = false;
                    if (kind == sim::SensorKind::Heat) in = (f & (voxel::MaterialFlag_Burning | voxel::MaterialFlag_Hot)) != 0;
                    if (kind == sim::SensorKind::Cold)
                        in = id == m.ice || id == m.frostSpike || id == m.floe || id == m.knitIronRimed || id == m.stoneRimed || id == m.stoneDarkRimed ||
                             id == m.brickRimed || id == m.ironRimed;
                    if (kind == sim::SensorKind::Metal) in = id == m.knitIron || id == m.knitIronHot || id == m.knitIronRimed || id == m.slag;
                    if (kind == sim::SensorKind::Clear)
                        in = (f & (voxel::MaterialFlag_Liquid | voxel::MaterialFlag_Film | voxel::MaterialFlag_Foliage)) == 0;
                    n += in ? 1u : 0u;
                }
        return n;
    };
    for (const sim::SensorKind kind : {sim::SensorKind::Heat, sim::SensorKind::Cold, sim::SensorKind::Metal, sim::SensorKind::Clear})
        EXPECT_EQ(sim::CountSensorVoxels(world, ids, kind, lo, hi), brute(kind)) << sim::ToString(kind);
    EXPECT_EQ(sim::CountSensorVoxels(world, ids, sim::SensorKind::Heat, lo, hi), 5u);    // pitch, slag, hot iron, burning planks, hot knit
    EXPECT_EQ(sim::CountSensorVoxels(world, ids, sim::SensorKind::Cold, lo, hi), 5u);    // ice, frost spike, floe, rimed stone, rimed knit
    EXPECT_EQ(sim::CountSensorVoxels(world, ids, sim::SensorKind::Metal, lo, hi), 4u);   // knit, rimed knit, slag, hot knit
}

// The count reads a chunk at a time; over Packed, Dense and Uniform chunks it equals a count voxel by voxel.
TEST(Sensors, TheCountOverPackedChunksEqualsTheVoxelCount) {
    voxel::ChunkStore store(4096);
    JobSystem jobs(3);
    voxel::MaterialLibrary materials;
    voxel::WorldConfig config;
    config.voxelSize = 0.5f;
    config.windowSize = {8, 8, 8};
    config.fullHeight = true;
    config.heightRange = {-64.0f, 64.0f};
    config.packHidden = true;
    config.nearRadius = 4.0f;
    voxel::TerrainSettings terrain;
    terrain.seed = 1337;
    terrain.voxelSize = 0.5f;
    terrain.materials = voxel::RegisterDefaultWorldMaterials(materials);
    voxel::World world(config, store, jobs, voxel::CreateTerrainGenerator(terrain), &materials);
    world.LoadBlocking(glm::dvec3(0.0, 30.0, 0.0));
    const glm::ivec3 lo = world.WindowMinChunk() * voxel::kChunkSize + glm::ivec3(5, 7, 3);
    const glm::ivec3 hi = (world.WindowMinChunk() + world.WindowSize()) * voxel::kChunkSize - glm::ivec3(6, 4, 9);
    uint32_t packed = 0;
    for (int cz = lo.z >> voxel::kChunkShift; cz <= (hi.z - 1) >> voxel::kChunkShift; ++cz)
        for (int cy = lo.y >> voxel::kChunkShift; cy <= (hi.y - 1) >> voxel::kChunkShift; ++cy)
            for (int cx = lo.x >> voxel::kChunkShift; cx <= (hi.x - 1) >> voxel::kChunkShift; ++cx)
                packed += world.StateOf({cx, cy, cz}) == voxel::CellState::Packed ? 1u : 0u;
    ASSERT_GT(packed, 0u) << "the box crosses no Packed chunk";
    const sim::SensorIds ids = sim::MakeSensorIds(materials, terrain.materials);
    uint32_t brute = 0;
    for (int z = lo.z; z < hi.z; ++z)
        for (int y = lo.y; y < hi.y; ++y)
            for (int x = lo.x; x < hi.x; ++x) {
                const uint8_t id = world.GetVoxel({x, y, z});
                const uint32_t f = id == 0 ? 0u : materials.Get(voxel::kWorldPalette, id).flags;
                brute += id != 0 && (f & (voxel::MaterialFlag_Liquid | voxel::MaterialFlag_Film | voxel::MaterialFlag_Foliage)) == 0 ? 1u : 0u;
            }
    EXPECT_GT(brute, 0u);
    EXPECT_EQ(sim::CountSensorVoxels(world, ids, sim::SensorKind::Clear, lo, hi), brute);
    jobs.WaitIdle();
}

TEST(Sensors, ClearHoldsOnlyWithNoCollidableVoxel) {
    Shrine s("rune-pair", false);
    ASSERT_TRUE(s.initialized);
    const sim::SensorIds ids = sim::MakeSensorIds(s.simulation.Materials(), s.simulation.WorldMaterialIds());
    sim::Sensor clear;
    clear.kind = sim::SensorKind::Clear;
    clear.min = {-4, kG, -4};
    clear.max = {4, kG + 8, 4};
    const auto count = [&] { return sim::CountSensorVoxels(s.simulation.World(), ids, sim::SensorKind::Clear, clear.min, clear.max); };
    EXPECT_TRUE(sim::SensorHolds(clear, count()));
    sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box({0, kG, 0}, {1, kG + 1, 1}, s.simulation.WorldMaterialIds().water));
    EXPECT_TRUE(sim::SensorHolds(clear, count())) << "water is no collider";
    sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box({1, kG, 0}, {2, kG + 1, 1}, s.simulation.WorldMaterialIds().planks));
    EXPECT_FALSE(sim::SensorHolds(clear, count()));
}

TEST(Sensors, WindMeetsOnlyPressureZonesLiveAtTheTick) {
    sim::ZoneSet zones;
    const glm::ivec3 lo(0, 0, 0), hi(8, 8, 8);
    sim::Zone pin;
    pin.zoneId = 1;
    pin.kind = sim::ZoneKind::Pin;
    pin.shape.kind = voxel::kShapeSphere;
    pin.shape.a = {64, 64, 64};
    pin.shape.radiusQ = 32;
    pin.startTick = 10;
    pin.duration = 30;
    ASSERT_TRUE(zones.Insert(pin));
    EXPECT_FALSE(sim::WindMeets(zones, 20, lo, hi)) << "a Pin zone is no wind";
    sim::Zone lift = pin;
    lift.zoneId = 2;
    lift.kind = sim::ZoneKind::Lift;
    lift.startTick = 30;
    ASSERT_TRUE(zones.Insert(lift));
    EXPECT_FALSE(sim::WindMeets(zones, 29, lo, hi));
    EXPECT_TRUE(sim::WindMeets(zones, 30, lo, hi));
    EXPECT_FALSE(sim::WindMeets(zones, 60, lo, hi)) << "ended";
    EXPECT_FALSE(sim::WindMeets(zones, 40, {40, 40, 40}, {48, 48, 48})) << "far from the box";
}

TEST(Sensors, PresenceCountsFeetByTheirVoxel) {
    const glm::ivec3 lo(0, 0, 0), hi(8, 8, 8);
    const std::array<glm::vec3, 3> feet = {glm::vec3(0.5f, 0.0f, 0.5f), glm::vec3(0.999f, 0.5f, 0.2f), glm::vec3(1.0f, 0.0f, 0.5f)};
    EXPECT_EQ(sim::CountFeet(feet, kVoxel, lo, hi), 2u);   // 1.0 m is voxel 8: outside [0, 8)
    sim::Sensor presence;
    presence.kind = sim::SensorKind::Presence;
    presence.threshold = 2;
    EXPECT_TRUE(sim::SensorHolds(presence, 2));
    EXPECT_FALSE(sim::SensorHolds(presence, 1));
}

TEST(Sensors, AVoxelSensorTestsOnlyWhenAChunkUnderItsBoxChanges) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    s.Run(60);
    EXPECT_GE(s.puzzles.stats.voxelTests, 2u) << "one test per rune at the start";
    const uint64_t tests = s.puzzles.stats.voxelTests;
    s.Run(120);
    EXPECT_EQ(s.puzzles.stats.voxelTests, tests) << "none while nothing changes";
    EXPECT_GT(s.puzzles.stats.skipped, 200u);
    // An edit far away (another chunk) tests nothing; one in the basin's chunk tests its rune again.
    sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box({140, kG, 140}, {141, kG + 1, 141}, s.ids.stone));
    s.Run(2);
    EXPECT_EQ(s.puzzles.stats.voxelTests, tests);
    const sim::Sensor& heat = s.Device(0).spec.sensor;
    sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box(heat.min, heat.min + 1, s.ids.stone));
    s.Run(2);
    EXPECT_GE(s.puzzles.stats.voxelTests, tests + 1);
    EXPECT_LE(s.puzzles.stats.maxScanVoxels, 32u * 32u * 32u);
}

// ---- Devices ----------------------------------------------------------------------------------------------------

TEST(Puzzles, RuneAndSealAreDrivenKindsTheWireRefuses) {
    scene::MechanismDesc d;
    d.kind = scene::MechanismKind::Rune;
    d.flags = scene::MechanismDesc_Warded;
    d.minPos = 0;
    d.maxPos = sim::kRuneLit;
    d.openTicks = d.closeTicks = 12;
    d.useBox = d.blockBox = d.hingeBox = {glm::ivec3(0), glm::ivec3(4)};
    std::string why;
    EXPECT_TRUE(sim::ValidateMechanismDesc(d, glm::ivec3(4), &why)) << why;
    d.flags |= scene::MechanismDesc_Usable;
    EXPECT_FALSE(sim::ValidateMechanismDesc(d, glm::ivec3(4))) << "a rune answers a spell, not E";
    d.flags = 0;
    d.kind = scene::MechanismKind::Seal;
    EXPECT_TRUE(sim::ValidateMechanismDesc(d, glm::ivec3(4), &why)) << why;
    EXPECT_EQ(static_cast<int>(scene::MechanismKind::Rune), 7);
    EXPECT_EQ(static_cast<int>(scene::MechanismKind::Seal), 10);
}

TEST(Puzzles, GlyphMaterialsSitAtTheirFixedIds) {
    voxel::MaterialLibrary lib;
    const voxel::WorldMaterials m = voxel::RegisterDefaultWorldMaterials(lib);
    for (size_t e = 0; e < 4; ++e) {
        EXPECT_EQ(m.glyphDark[e], voxel::kGlyphFirstId + e);
        EXPECT_EQ(m.glyphLit[e], voxel::kGlyphFirstId + 4 + e);
        EXPECT_EQ(lib.Get(voxel::kWorldPalette, m.glyphDark[e]).emissive, 0.0f);
        EXPECT_GT(lib.Get(voxel::kWorldPalette, m.glyphLit[e]).emissive, 1.0f);
    }
    EXPECT_EQ(lib.Name(voxel::kWorldPalette, m.glyphLit[3]), "glyph_frost_lit");
}

TEST(Puzzles, TheTemplateStampsTwoRunesAndASeal) {
    Shrine s;
    ASSERT_TRUE(s.built);
    ASSERT_TRUE(s.stamped);
    ASSERT_EQ(s.puzzles.sites.size(), 1u);
    ASSERT_EQ(s.puzzles.sites[0].devices.size(), 3u);
    EXPECT_EQ(s.Device(0).spec.kind, scene::MechanismKind::Rune);
    EXPECT_EQ(s.Device(1).spec.kind, scene::MechanismKind::Rune);
    EXPECT_EQ(s.Device(2).spec.kind, scene::MechanismKind::Seal);
    EXPECT_EQ(sim::DeviceName(s.Device(0).spec.element, s.Device(0).spec.form), "THERMAL BASIN");
    EXPECT_EQ(sim::DeviceName(s.Device(1).spec.element, s.Device(1).spec.form), "FROST FACE");
    for (size_t i = 0; i < 3; ++i) {
        const scene::Mechanism* m = s.simulation.Scene().TryGet<scene::Mechanism>(s.Device(i).entity);
        ASSERT_NE(m, nullptr);
        EXPECT_NE(m->desc.flags & scene::MechanismDesc_Warded, 0) << "puzzles cannot be blasted open";
    }
    EXPECT_NE(s.Device(0).glyphDark, scene::kNoEntity);
    EXPECT_NE(s.Device(0).glyphLit, scene::kNoEntity);
    EXPECT_FALSE(sim::StampPuzzle(s.simulation, s.puzzles, s.t, 1, false)) << "the site key is taken";
    EXPECT_TRUE(sim::BuildPuzzleTemplate("rune-pair", s.ids, kVoxel, glm::ivec3(0), s.t));
    sim::PuzzleTemplate none;
    EXPECT_FALSE(sim::BuildPuzzleTemplate("no-such", s.ids, kVoxel, glm::ivec3(0), none));
    EXPECT_EQ(sim::PuzzleTemplateNames().size(), 1u);
}

TEST(Puzzles, EveryTemplateIsSolvedByItsSolution) {
    for (const std::string_view name : sim::PuzzleTemplateNames()) {
        Shrine s(name);
        ASSERT_TRUE(s.stamped) << name;
        std::string why;
        const std::vector<sim::SpellId> spells = SolutionSpells(s.t);
        const int ticks = s.Solve(spells, Budget(s.t), &why);
        EXPECT_GT(ticks, 0) << name << ": " << why << " heat " << s.Device(0).count << ", cold " << s.Device(1).count;
        EXPECT_LE(ticks, Budget(s.t)) << name;
        // The seal sinks to its end and the runes stay lit for good.
        s.Run(120);
        EXPECT_EQ(s.Pos(2), s.simulation.Scene().TryGet<scene::Mechanism>(s.Device(2).entity)->desc.maxPos) << name;
        EXPECT_EQ(s.Pos(0), sim::kRuneLit);
        EXPECT_EQ(s.Pos(1), sim::kRuneLit);
        s.Run(1800);
        EXPECT_TRUE(s.Solved());
        EXPECT_EQ(s.Pos(0), sim::kRuneLit) << "a solved shrine keeps its runes lit";
        const scene::VoxelBody* lit = s.simulation.Scene().TryGet<scene::VoxelBody>(s.Device(0).glyphLit);
        const scene::VoxelBody* dark = s.simulation.Scene().TryGet<scene::VoxelBody>(s.Device(0).glyphDark);
        ASSERT_NE(lit, nullptr);
        ASSERT_NE(dark, nullptr);
        EXPECT_TRUE(lit->visible);
        EXPECT_FALSE(dark->visible);
    }
}

TEST(Puzzles, NoTemplateIsSolvedWithoutSpells) {
    for (const std::string_view name : sim::PuzzleTemplateNames()) {
        Shrine s(name);
        ASSERT_TRUE(s.stamped) << name;
        // Walk and jump through every stand box, into the basin and over the face, to the seal.
        std::vector<glm::dvec3> route;
        for (const sim::PuzzleStep& step : s.t.solution) {
            route.push_back(step.stand);
            route.push_back(step.aim);
        }
        route.push_back(s.Device(2).spec.middle);
        s.Place(route[0]);
        uint8_t last = 0;
        for (const glm::dvec3& goal : route)
            for (int i = 0; i < 240; ++i) {
                sim::PlayerInput in;
                const glm::vec3 d(static_cast<float>(goal.x) - s.state.position.x, 0.0f, static_cast<float>(goal.z) - s.state.position.z);
                const float len = std::sqrt(d.x * d.x + d.z * d.z);
                if (len < 0.2f) break;
                int16_t pitch = 0;
                sim::AimAngles(d / len, in.yaw, pitch);
                in.moveZ = 127;
                if (s.state.OnGround() && (last & sim::PlayerButton_Jump) == 0 && i % 20 == 0) in.buttons = sim::PlayerButton_Jump;
                last = in.buttons;
                s.Tick(in);
            }
        s.Run(600);
        EXPECT_FALSE(s.Solved()) << name;
        EXPECT_EQ(s.Pos(2), 0) << name << ": the seal moved";
    }
}

TEST(Puzzles, WrongElementDoesNotSolve) {
    // Each step's spell replaced by the same form's spell of each other element. Allowed alternates (puzzles.md: the
    // sensor reads world state, not the spell): Molten Pour's slag is hot, so it lights a Heat rune as Pitchfall does.
    for (const std::string_view name : sim::PuzzleTemplateNames()) {
        Shrine base(name, false);
        ASSERT_TRUE(base.built);
        const std::vector<sim::SpellId> right = SolutionSpells(base.t);
        for (size_t k = 0; k < right.size(); ++k)
            for (int e = 0; e < 4; ++e) {
                const sim::SpellId wrong = sim::MakeSpell(sim::FormOf(right[k]), static_cast<sim::Element>(e));
                if (wrong == right[k]) continue;
                if (right[k] == sim::kPitchfall && wrong == sim::kMoltenPour) continue;   // the allowed alternate
                if (wrong == sim::kMeteorLeap) continue;   // moves its caster away and leaves no matter: tested by walking
                Shrine s(name);
                ASSERT_TRUE(s.stamped);
                std::vector<sim::SpellId> spells = right;
                spells[k] = wrong;
                EXPECT_EQ(s.Solve(spells, Budget(s.t)), 0) << name << ": step " << k << " with spell " << static_cast<int>(wrong);
                EXPECT_FALSE(s.Device(static_cast<size_t>(k)).lit) << name << ": rune " << k << " lit by spell " << static_cast<int>(wrong);
            }
    }
}

TEST(Puzzles, MoltenPourLightsTheHeatRuneAsAnAllowedAlternate) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    const std::array<sim::SpellId, 2> spells = {sim::kMoltenPour, sim::kFlashFreeze};
    EXPECT_GT(s.Solve(spells, Budget(s.t)), 0) << "slag is hot";
}

TEST(Puzzles, CannotBeBlastedOpen) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    // 40 blasts of power 6 at every device and at the seal's wall, and Fireballs at the seal.
    const scene::Scene& scene = s.simulation.Scene();
    for (int round = 0; round < 40; ++round)
        for (size_t i = 0; i < 3; ++i) {
            const glm::dvec3 at = s.Device(i).spec.middle + glm::dvec3(0.0, 0.0, 0.3);
            sim::Blast(s.simulation, voxel::QuantizeSphere(at / static_cast<double>(kVoxel), 1.0 / kVoxel), voxel::QuantizePower(6.0f));
            if (round % 8 == 0) s.Run(1);
        }
    s.Place(s.Device(2).spec.middle + glm::dvec3(0.0, -1.25, 6.0));
    for (int i = 0; i < 10; ++i) {
        s.ctx.casters.erase(1);
        s.Cast(sim::kFireball, s.Device(2).spec.middle);
        s.Run(20);
    }
    s.Run(300);
    EXPECT_FALSE(s.Solved());
    for (size_t i = 0; i < 3; ++i) {
        const scene::Mechanism* m = scene.TryGet<scene::Mechanism>(s.Device(i).entity);
        ASSERT_NE(m, nullptr) << "device " << i << " is gone";
        EXPECT_EQ(m->track.Newest().flags & (scene::MechanismFlag_Freed | scene::MechanismFlag_Broken), 0) << "device " << i;
    }
    EXPECT_EQ(s.Pos(2), 0);
}

TEST(Puzzles, ARuneAloneGoesDarkAfterItsHoldAndTheSealStaysShut) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    s.Place(s.t.solution[0].stand);
    ASSERT_EQ(s.Cast(s.t.solution[0].spell, s.t.solution[0].aim).refusal, sim::SpellRefusal::None);
    int litAt = -1;
    for (int i = 0; i < 240 && litAt < 0; ++i) {
        s.Tick();
        if (s.Device(0).lit) litAt = i;
    }
    ASSERT_GE(litAt, 0) << "heat " << s.Device(0).count;
    EXPECT_FALSE(s.Device(1).lit);
    // The pitch burns out; the rune stays lit for its hold, then goes dark. The seal never moved.
    const uint32_t hold = s.Device(0).spec.sensor.holdTicks;
    s.Run(static_cast<int>(hold) + 600);
    EXPECT_FALSE(s.Device(0).holds);
    EXPECT_FALSE(s.Device(0).lit);
    EXPECT_EQ(s.Pos(0), 0);
    EXPECT_EQ(s.Pos(2), 0);
    bool lit = false, dark = false;
    for (const sim::PuzzleEvent& e : s.events) {
        lit = lit || (e.kind == sim::PuzzleEvent::Kind::Lit && e.device == 0);
        dark = dark || (e.kind == sim::PuzzleEvent::Kind::Dark && e.device == 0);
        EXPECT_NE(e.kind, sim::PuzzleEvent::Kind::Opened);
    }
    EXPECT_TRUE(lit);
    EXPECT_TRUE(dark);
}

TEST(Puzzles, TheStoreKeepsASolvedSiteAcrossARebuild) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    const std::vector<sim::SpellId> spells = SolutionSpells(s.t);
    ASSERT_GT(s.Solve(spells, Budget(s.t)), 0);
    s.Run(120);
    EXPECT_EQ(s.puzzles.store.Size(), 3u);
    sim::RemovePuzzle(s.simulation, s.puzzles, 1);
    EXPECT_TRUE(s.puzzles.sites.empty());
    ASSERT_TRUE(sim::StampPuzzle(s.simulation, s.puzzles, s.t, 1, false));
    EXPECT_TRUE(s.Solved());
    EXPECT_GT(s.Pos(2), 0) << "the seal comes back open";
    EXPECT_EQ(s.Pos(0), sim::kRuneLit);
    // Its cell reset ([pz-2]): the store forgets the site, a re-built shrine is unsolved again.
    s.puzzles.store.ForgetSite(1);
    sim::RemovePuzzle(s.simulation, s.puzzles, 1);
    ASSERT_TRUE(sim::StampPuzzle(s.simulation, s.puzzles, s.t, 1, false));
    EXPECT_FALSE(s.Solved());
    EXPECT_EQ(s.Pos(2), 0);
}

TEST(Puzzles, TheHintNamesTheNearestUnsolvedDevice) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    EXPECT_EQ(sim::PuzzleHintLine(s.puzzles, glm::vec3(s.Device(0).spec.middle) + glm::vec3(0.0f, -0.75f, 2.0f)), "THERMAL BASIN");
    EXPECT_EQ(sim::PuzzleHintLine(s.puzzles, glm::vec3(s.Device(1).spec.middle) + glm::vec3(0.0f, -0.75f, 2.0f)), "FROST FACE");
    EXPECT_EQ(sim::PuzzleHintLine(s.puzzles, glm::vec3(s.Device(2).spec.middle) + glm::vec3(0.0f, -1.25f, 1.5f)), "SEAL: 0 OF 2 RUNES LIT");
    EXPECT_EQ(sim::PuzzleHintLine(s.puzzles, glm::vec3(s.t.region.spawn) + glm::vec3(0.0f, 0.0f, 20.0f)), "") << "far from every device";
}
