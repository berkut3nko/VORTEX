// Puzzles ([pz-1], [pz-2], [pz-4], engine/docs/design/puzzles.md "Proof of solvability"): the sensors against brute-force counts,
// the devices, and every template stamped on flat ground and solved by a player stepped by the movement
// rule through the server's cast pipeline (sim::CastSpell, sim::RunScheduled), as the summit tower's pilot does. The
// template opens with its stored solution, not without spells, not with the wrong element, and not with blasts, and it can
// be solved after a failed try.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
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

        /// The puzzle of a land structure in the structure itself, as the bench stamps it.
        Shrine(std::shared_ptr<const voxel::BenchResult> bench, sim::PuzzleTemplate puzzle) : simulation(sim::ServerConfig(YardConfig())), t(std::move(puzzle)) {
            initialized = bench->error.empty() && simulation.Initialize(voxel::CreateBenchGenerator(bench));
            if (!initialized) return;
            focus = glm::dvec3(t.origin) * double{kVoxel};
            simulation.World().LoadBlocking(focus);
            table = sim::BuildSpellTable(kVoxel);
            ctx.walls = sim::WindowWalls(simulation.World());
            built = true;
            stamped = sim::StampPuzzle(simulation, puzzles, t, 1, true);
            state.position = glm::vec3(t.region.spawn);
            character = simulation.Physics().CreateCharacter(sim::PlayerCharacterDesc(state.position, ctx.tuning));
        }

        /// One tick in the server's order: the player's step, the casts' follow-ups, the puzzles, the mechanisms, physics.
        void Tick(const sim::PlayerInput& input = {}) {
            simulation.UpdateStreaming(std::span<const glm::dvec3>(&focus, 1));
            const uint32_t tick = simulation.Tick();
            simulation.Terrain().FlushBox(sim::PlayerReach(state.position, ctx.tuning));
            sim::PoseMechanisms(simulation, tick, sim::PlayerReach(state.position, ctx.tuning));
            sim::PushOutOfMechanisms(simulation, tick, state, character, ctx.tuning);
            const sim::PlayerZones zones{&simulation.Zones(), &simulation.World(), tick, static_cast<uint8_t>(1u << 1)};
            sim::StepPlayer(simulation.Physics(), simulation.Terrain(), character, state, input, ctx.tuning, sim::PlayArea{}, zones,
                            simulation.FixedTimeStep());
            const std::vector<sim::SpellTarget> targets = {{1, 1, state.position}};
            sim::RunScheduled(simulation, table, ctx, tick, targets);
            spread.Tick(simulation);
            std::vector<glm::vec3> feet = {state.position};
            if (twoPlayers) feet.push_back(state.position + glm::vec3(0.6f, 0.0f, 0.0f));
            for (const sim::PuzzleEvent& e : sim::StepPuzzles(simulation, puzzles, tick, feet, sim::kOfflineMechanismLead)) events.push_back(e);
            sim::ShowPuzzleGlyphs(simulation, tick);
            sim::StepMechanisms(simulation, tick, true);
            simulation.StepPhysics();
            if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
        }
        void Run(int ticks) {
            for (int i = 0; i < ticks; ++i) Tick();
        }

        bool twoPlayers = false;   ///< a second player's feet beside the first one's

        /// The player stands at `feet` with a full pool and settles there.
        void Place(const glm::dvec3& feet) {
            state = sim::PlayerState{};
            state.position = glm::vec3(feet) + glm::vec3(0.0f, 0.05f, 0.0f);
            simulation.Physics().SetCharacterState(character, state.position, glm::vec3(0.0f));
            ctx.casters.erase(1);
            Run(20);
        }

        /// Walks in a straight line to `goal` (with `jump`, a jump every 20 ticks; else one when a step stops it, as a
        /// player does); the ticks it took, at most `limit`.
        int WalkTo(const glm::dvec3& goal, int limit, bool jump = false, bool run = false) {
            uint8_t last = 0;
            int stuck = 0;
            glm::vec3 before = state.position;
            for (int i = 0; i < limit; ++i) {
                sim::PlayerInput in;
                stuck = i > 10 && glm::length(state.position - before) < 0.005f ? stuck + 1 : 0;
                before = state.position;
                const glm::vec3 d(static_cast<float>(goal.x) - state.position.x, 0.0f, static_cast<float>(goal.z) - state.position.z);
                const float len = std::sqrt(d.x * d.x + d.z * d.z);
                if (len < 0.2f) return i;
                int16_t pitch = 0;
                sim::AimAngles(d / len, in.yaw, pitch);
                in.moveZ = 127;
                if (jump && state.OnGround() && (last & sim::PlayerButton_Jump) == 0 && i % 20 == 0) in.buttons = sim::PlayerButton_Jump;
                if (stuck > 15 && state.OnGround()) {
                    in.buttons = sim::PlayerButton_Jump;
                    stuck = 0;
                }
                last = in.buttons;
                if (run) in.buttons |= sim::PlayerButton_Run;
                Tick(in);
            }
            return limit;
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
            c.chargePermille = sim::CastPermille(table, spell, 0);   // a tap, the weakest cast
            const std::vector<sim::SpellTarget> targets = {{1, 1, state.position}};
            return sim::CastSpell(simulation, table, c, ctx, targets);
        }

        /// The Spell button down for one tick, as a player presses it: the step starts the caster's own move (a Dash).
        void PressSpell(sim::SpellId spell, const glm::dvec3& target) {
            Tick();
            sim::PlayerInput in;
            in.buttons = sim::PlayerButton_Spell;
            in.spell = spell;
            const glm::dvec3 eye = glm::dvec3(state.position) + glm::dvec3(0.0, kEye, 0.0);
            sim::AimAngles(glm::vec3(glm::normalize(target - eye)), in.yaw, in.pitch);
            Tick(in);
        }

        /// Runs the template's solution with `spells` in place of its own (same length); the ticks to the seal's opening
        /// within `limit`, or 0.
        int Solve(std::span<const sim::SpellId> spells, int limit, std::string* why = nullptr) {
            int t = 0;
            for (size_t k = 0; k < this->t.solution.size(); ++k) {
                const sim::PuzzleStep& step = this->t.solution[k];
                if (step.walk) {
                    t += WalkTo(step.stand, 400, false, step.run);
                    if (why) *why += "walked to z " + std::to_string(state.position.z) + " y " + std::to_string(state.position.y) + "; ";
                } else {
                    Place(step.stand);
                    t += 20;
                }
                if (step.cast) {
                    const sim::CastSpellResult r = Cast(spells[k], step.aim);
                    if (spells[k] == sim::kDash) PressSpell(spells[k], step.aim);
                    if (r.refusal != sim::SpellRefusal::None && why)
                        *why += std::string("step ") + std::to_string(k) + " refused: " + sim::ToString(r.refusal) + "; ";
                    if (why && r.refusal == sim::SpellRefusal::None) *why += "step " + std::to_string(k) + " hit y " + std::to_string(r.hitQ.y) + " z " + std::to_string(r.hitQ.z) + "; ";
                }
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
        /// Every template's last device is its seal.
        size_t Seal() const { return puzzles.sites[0].devices.size() - 1; }
        int16_t MaxPos(size_t i) const {
            const scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(Device(i).entity);
            return m ? m->desc.maxPos : int16_t{-2};
        }
        uint32_t Events(sim::PuzzleEvent::Kind kind) const {
            uint32_t n = 0;
            for (const sim::PuzzleEvent& e : events) n += e.kind == kind ? 1u : 0u;
            return n;
        }
        int16_t Pos(size_t i) const {
            const scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(Device(i).entity);
            return m ? sim::PositionAt(*m, simulation.Tick()) : int16_t{-1};
        }

        glm::dvec3 focus{0.0, kG * kVoxel, 0.0};
        sim::Simulation simulation;
        voxel::WorldMaterials ids;
        sim::SpellTable table;
        sim::CastContext ctx;
        sim::PlayerState state;
        physics::CharacterId character;
        sim::PuzzleTemplate t;
        sim::Puzzles puzzles;
        sim::SpreadDriver spread;
        std::vector<sim::PuzzleEvent> events;
        bool initialized = false, built = false, stamped = false;
    };

    std::vector<sim::SpellId> SolutionSpells(const sim::PuzzleTemplate& t) {
        std::vector<sim::SpellId> out;
        for (const sim::PuzzleStep& s : t.solution) out.push_back(s.spell);
        return out;
    }

    /// Ticks for the steps a player walks (puzzles.md: a walk is part of the puzzle).
    int Walks(const sim::PuzzleTemplate& t) {
        int n = 0;
        for (const sim::PuzzleStep& s : t.solution) n += s.walk ? 240 : 0;
        return n;
    }

    /// Ticks the template may take: its solution's ticks + 10 % (puzzles.md "Proof of solvability"), plus the walks.
    int Budget(const sim::PuzzleTemplate& t) { return static_cast<int>(t.solveTicks * 11 / 10 + 20 * t.solution.size()) + 120 + Walks(t); }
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

TEST(Puzzles, TheDevicesAreDrivenKinds) {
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
    d.inOrder = true;
    EXPECT_TRUE(sim::ValidateMechanismDesc(d, glm::ivec3(4), &why)) << why;
    d.kind = scene::MechanismKind::Plate;
    EXPECT_FALSE(sim::ValidateMechanismDesc(d, glm::ivec3(4))) << "only a seal has an order";
    d.inOrder = false;
    EXPECT_TRUE(sim::ValidateMechanismDesc(d, glm::ivec3(4), &why)) << why;
    d.kind = scene::MechanismKind::Vane;
    EXPECT_FALSE(sim::ValidateMechanismDesc(d, glm::ivec3(4))) << "a vane wants a quarter and turns the whole way";
    d.maxPos = 4096;
    d.want = 2;
    EXPECT_TRUE(sim::ValidateMechanismDesc(d, glm::ivec3(4), &why)) << why;
    d.element = 4;
    EXPECT_FALSE(sim::ValidateMechanismDesc(d, glm::ivec3(4)));
    EXPECT_EQ(static_cast<int>(scene::MechanismKind::Rune), 7);
    EXPECT_EQ(static_cast<int>(scene::MechanismKind::Brazier), 8);
    EXPECT_EQ(static_cast<int>(scene::MechanismKind::Plate), 9);
    EXPECT_EQ(static_cast<int>(scene::MechanismKind::Vane), 11);
    EXPECT_EQ(static_cast<int>(scene::MechanismKind::Seal), 10);
    EXPECT_EQ(static_cast<int>(scene::MechanismKind::Scale), 17);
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
    const scene::Mechanism* seal = s.simulation.Scene().TryGet<scene::Mechanism>(s.Device(2).entity);
    ASSERT_EQ(seal->inputCount, 2);
    EXPECT_EQ(seal->inputs[0], s.Device(0).entity);
    EXPECT_EQ(seal->inputs[1], s.Device(1).entity);
    EXPECT_FALSE(sim::StampPuzzle(s.simulation, s.puzzles, s.t, 1, false)) << "the site key is taken";
    EXPECT_TRUE(sim::BuildPuzzleTemplate("rune-pair", s.ids, kVoxel, glm::ivec3(0), s.t));
    sim::PuzzleTemplate none;
    EXPECT_FALSE(sim::BuildPuzzleTemplate("no-such", s.ids, kVoxel, glm::ivec3(0), none));
    EXPECT_EQ(sim::PuzzleTemplateNames().size(), 12u);
    EXPECT_NE(sim::PuzzleTableHash(), 0u);
    EXPECT_EQ(sim::PuzzleTableHash(), sim::PuzzleTableHash());
}

TEST(Puzzles, EveryTemplateIsSolvedByItsSolution) {
    for (const std::string_view name : sim::PuzzleTemplateNames()) {
        SCOPED_TRACE(name);
        Shrine s(name);
        ASSERT_TRUE(s.stamped);
        ASSERT_EQ(s.Device(s.Seal()).spec.kind, scene::MechanismKind::Seal);
        std::string why;
        const std::vector<sim::SpellId> spells = SolutionSpells(s.t);
        const int ticks = s.Solve(spells, Budget(s.t), &why);
        std::string state;
        for (size_t i = 0; i < s.Seal(); ++i)
            state += " " + std::to_string(s.Device(i).count) + (s.Device(i).lit ? " lit" : " dark");
        EXPECT_GT(ticks, 0) << why << state << ", feet " << s.state.position.x << " " << s.state.position.y << " " << s.state.position.z;
        EXPECT_LE(ticks, Budget(s.t));
        EXPECT_EQ(s.Events(sim::PuzzleEvent::Kind::Reset), 0u);
        // The seal sinks to its end and the devices stay lit for good.
        s.Run(120);
        for (const int more : {0, 3000}) {
            s.Run(more);
            EXPECT_TRUE(s.Solved());
            EXPECT_EQ(s.Pos(s.Seal()), s.MaxPos(s.Seal()));
            for (size_t i = 0; i < s.Seal(); ++i) {
                SCOPED_TRACE(i);
                const scene::Mechanism* m = s.simulation.Scene().TryGet<scene::Mechanism>(s.Device(i).entity);
                ASSERT_NE(m, nullptr);
                EXPECT_TRUE(sim::DeviceShownLit(*m, s.simulation.Tick()));
                const sim::PuzzleGlyphs* g = s.simulation.Scene().TryGet<sim::PuzzleGlyphs>(s.Device(i).entity);
                ASSERT_NE(g, nullptr);
                const scene::VoxelBody* lit = s.simulation.Scene().TryGet<scene::VoxelBody>(g->lit);
                const scene::VoxelBody* dark = s.simulation.Scene().TryGet<scene::VoxelBody>(g->dark);
                ASSERT_NE(lit, nullptr);
                ASSERT_NE(dark, nullptr);
                EXPECT_TRUE(lit->visible);
                EXPECT_FALSE(dark->visible);
            }
        }
    }
}

TEST(Puzzles, NoTemplateIsSolvedWithoutSpells) {
    for (const std::string_view name : sim::PuzzleTemplateNames()) {
        Shrine s(name);
        ASSERT_TRUE(s.stamped) << name;
        // Walk and jump through every stand box, into every sensor's box and to the seal.
        std::vector<glm::dvec3> route;
        for (const sim::PuzzleStep& step : s.t.solution) {
            route.push_back(step.stand);
            route.push_back(step.aim);
        }
        for (size_t i = 0; i <= s.Seal(); ++i) route.push_back(s.Device(i).spec.middle);
        s.Place(route[0]);
        for (const glm::dvec3& goal : route) s.WalkTo(goal, 240, true);
        s.Run(600);
        EXPECT_FALSE(s.Solved()) << name;
        EXPECT_EQ(s.Pos(s.Seal()), 0) << name << ": the seal moved";
    }
}

// The templates [from, to) of the list; in parts, for one part's time.
static void ExpectWrongElementsFail(size_t from, size_t to) {
    // Each step's spell replaced by the same form's spell of each other element. Allowed alternates (puzzles.md: the
    // sensor reads world state, not the spell): Molten Pour's slag is hot, so it lights a Heat rune as Pitchfall does; a
    // Rising Spire launches what stands over it, so it turns a vane as an Updraft does.
    std::string refused;
    const std::span<const std::string_view> names = sim::PuzzleTemplateNames();
    for (size_t i = from; i < std::min(to, names.size()); ++i) {
        const std::string_view name = names[i];
        Shrine base(name, false);
        ASSERT_TRUE(base.built);
        const std::vector<sim::SpellId> right = SolutionSpells(base.t);
        for (size_t k = 0; k < right.size(); ++k)
            for (int e = 0; e < 4; ++e) {
                const sim::SpellId wrong = sim::MakeSpell(sim::FormOf(right[k]), static_cast<sim::Element>(e));
                if (wrong == right[k] || !base.t.solution[k].cast) continue;
                if (right[k] == sim::kPitchfall && wrong == sim::kMoltenPour) continue;   // the allowed alternate
                if (right[k] == sim::kUpdraft && wrong == sim::kRisingSpire) continue;   // allowed: the spire's launch is a push too
                if (wrong == sim::kMeteorLeap) continue;   // moves its caster away and leaves no matter: tested by walking
                Shrine s(name);
                ASSERT_TRUE(s.stamped);
                std::vector<sim::SpellId> spells = right;
                spells[k] = wrong;
                std::string why;
                EXPECT_EQ(s.Solve(spells, Budget(s.t), &why), 0) << name << ": step " << k << " with spell " << static_cast<int>(wrong);
                // A refused cast proves nothing: every spell that the spot refuses is named here.
                // A Rebar Lance does not reach the far plate of timed-run and does not go into old ice.
                const bool lance = wrong == sim::kRebarLance && (name == "timed-run" || name == "old-ice-key");
                refused += lance || why.find("refused") == std::string::npos ? std::string() : std::string(name) + " spell " + std::to_string(static_cast<int>(wrong)) + " " + why + "\n";
                if (const int32_t d = s.t.solution[k].device; d >= 0)
                    EXPECT_FALSE(s.Device(static_cast<size_t>(d)).lit) << name << ": device " << d << " lit by spell " << static_cast<int>(wrong);
            }
    }
    EXPECT_EQ(refused, "");
}

TEST(Puzzles, WrongElementDoesNotSolve) { ExpectWrongElementsFail(0, 4); }
TEST(Puzzles, WrongElementDoesNotSolveTheVanesTheVaultAndTheRun) { ExpectWrongElementsFail(4, 7); }
TEST(Puzzles, WrongElementDoesNotSolveTheMouldThePanelTheThicketAndTheIce) { ExpectWrongElementsFail(7, 99); }

// No soft lock after a fight in the shrine: blasts at every device, a rest, then the solution still opens the seal.
TEST(Puzzles, ABlastedSiteIsStillSolvable) {
    for (const std::string_view name : sim::PuzzleTemplateNames()) {
        SCOPED_TRACE(name);
        Shrine s(name);
        ASSERT_TRUE(s.stamped);
        for (int round = 0; round < 6; ++round)
            for (size_t i = 0; i < s.Seal(); ++i) {
                const sim::Sensor& sensor = s.Device(i).spec.sensor;
                const glm::dvec3 at = 0.5 * glm::dvec3(sensor.min + sensor.max);
                sim::Blast(s.simulation, voxel::QuantizeSphere(at, 1.0 / kVoxel), voxel::QuantizePower(6.0f));
                s.Run(1);
            }
        s.Run(600);
        EXPECT_FALSE(s.Solved());
        std::string why;
        EXPECT_GT(s.Solve(SolutionSpells(s.t), Budget(s.t), &why), 0) << why;
    }
}

TEST(Puzzles, MoltenPourLightsTheHeatRuneAsAnAllowedAlternate) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    const std::array<sim::SpellId, 2> spells = {sim::kMoltenPour, sim::kFlashFreeze};
    EXPECT_GT(s.Solve(spells, Budget(s.t)), 0) << "slag is hot";
}

TEST(Puzzles, CannotBeBlastedOpen) {
    for (const std::string_view name : sim::PuzzleTemplateNames()) {
        SCOPED_TRACE(name);
        Shrine s(name);
        ASSERT_TRUE(s.stamped);
        // Blasts of power 6 at every device and at the seal's wall, and Fireballs at the seal.
        const scene::Scene& scene = s.simulation.Scene();
        const int rounds = name == "rune-pair" ? 40 : 12;
        for (int round = 0; round < rounds; ++round)
            for (size_t i = 0; i <= s.Seal(); ++i) {
                const glm::dvec3 at = s.Device(i).spec.middle + glm::dvec3(0.0, 0.0, 0.3);
                sim::Blast(s.simulation, voxel::QuantizeSphere(at / static_cast<double>(kVoxel), 1.0 / kVoxel), voxel::QuantizePower(6.0f));
                if (round % 8 == 0) s.Run(1);
            }
        s.Place(s.t.region.spawn);
        for (int i = 0; i < 10; ++i) {
            s.ctx.casters.erase(1);
            s.Cast(sim::kFireball, s.Device(s.Seal()).spec.middle);
            s.Run(20);
        }
        s.Run(300);
        EXPECT_FALSE(s.Solved());
        for (size_t i = 0; i <= s.Seal(); ++i) {
            const scene::Mechanism* m = scene.TryGet<scene::Mechanism>(s.Device(i).entity);
            ASSERT_NE(m, nullptr) << "device " << i << " is gone";
            EXPECT_EQ(m->track.Newest().flags & (scene::MechanismFlag_Freed | scene::MechanismFlag_Broken), 0) << "device " << i;
        }
        EXPECT_EQ(s.Pos(s.Seal()), 0);
    }
}

// puzzles.md "Proof of solvability", no soft lock: every step but the last, then nothing until each device is dark; the
// solution still opens the seal.
TEST(Puzzles, AFailedTryCanBeRepeated) {
    for (const std::string_view name : sim::PuzzleTemplateNames()) {
        SCOPED_TRACE(name);
        Shrine s(name);
        ASSERT_TRUE(s.stamped);
        if (s.t.solution.size() < 2) continue;
        for (size_t k = 0; k + 1 < s.t.solution.size(); ++k) {
            s.Place(s.t.solution[k].stand);
            s.Cast(s.t.solution[k].spell, s.t.solution[k].aim);
            s.Run(static_cast<int>(s.t.solution[k].waitTicks));
        }
        s.Place(s.t.region.spawn);
        s.Run(4200);
        EXPECT_FALSE(s.Solved());
        for (size_t i = 0; i < s.Seal(); ++i)
            if (s.Device(i).spec.kind != scene::MechanismKind::Vane) EXPECT_EQ(s.Pos(i), 0) << "device " << i << " count " << s.Device(i).count;
        std::string why;
        std::vector<sim::SpellId> spells = SolutionSpells(s.t);
        // The wheel of the vane keeps its quarter: the rest of the turn solves it.
        if (name == "vane-shaft") {
            s.t.solution.erase(s.t.solution.begin());
            spells.erase(spells.begin());
        }
        EXPECT_GT(s.Solve(spells, Budget(s.t), &why), 0) << why;
    }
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
    // Its cell reset: the store forgets the site, a re-built shrine is unsolved again.
    sim::RemovePuzzle(s.simulation, s.puzzles, 1);
    s.puzzles.store.ForgetSite(1);
    ASSERT_TRUE(sim::StampPuzzle(s.simulation, s.puzzles, s.t, 1, false));
    EXPECT_FALSE(s.Solved());
    EXPECT_EQ(s.Pos(2), 0);
}

TEST(Puzzles, TheHintNamesTheNearestUnsolvedDevice) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    EXPECT_EQ(sim::PuzzleHintLine(s.simulation, glm::vec3(s.Device(0).spec.middle) + glm::vec3(0.0f, -0.75f, 2.0f), 1), "THERMAL BASIN");
    EXPECT_EQ(sim::PuzzleHintLine(s.simulation, glm::vec3(s.Device(1).spec.middle) + glm::vec3(0.0f, -0.75f, 2.0f), 1), "FROST FACE");
    EXPECT_EQ(sim::PuzzleHintLine(s.simulation, glm::vec3(s.Device(2).spec.middle) + glm::vec3(0.0f, -1.25f, 1.5f), 1), "SEAL: 0 OF 2 LIT");
    EXPECT_EQ(sim::PuzzleHintLine(s.simulation, glm::vec3(s.t.region.spawn) + glm::vec3(0.0f, 0.0f, 20.0f), 1), "") << "far from every device";
}

// ---- More kinds of puzzle ------------------------------------------------------------------------------------------

// timed-run: no run is fast enough, in either direction, with or without jumps; a run with one Dash is.
TEST(Puzzles, ATimedRunNeedsTheDash) {
    for (const bool back : {false, true})
        for (const bool jump : {false, true}) {
            Shrine s("timed-run");
            ASSERT_TRUE(s.stamped);
            const glm::dvec3 from = s.Device(back ? 1 : 0).spec.middle, to = s.Device(back ? 0 : 1).spec.middle;
            // Along the runway at full speed, over the first plate.
            s.Place(from + glm::dvec3(back ? 1.2 : -1.2, 0.0, 0.0));
            EXPECT_LT(s.WalkTo(to, 400, jump, true), 400);
            s.Run(60);
            EXPECT_FALSE(s.Solved()) << (back ? "back" : "there") << (jump ? ", with jumps" : "");
            EXPECT_GE(s.Events(sim::PuzzleEvent::Kind::Lit), 2u) << "both plates went down, one after the other";
        }
    Shrine s("timed-run");
    ASSERT_TRUE(s.stamped);
    EXPECT_GT(s.Solve(SolutionSpells(s.t), Budget(s.t)), 0);
    EXPECT_LE(s.Device(1).holdSince + 12, s.Device(0).lastHeld + s.Device(0).spec.sensor.holdTicks) << "with 0.2 s to spare";
}

// mould: conjured metal that only stands in a mould does not fill it.
TEST(Puzzles, AKnitWallDoesNotFillAMould) {
    for (const sim::SpellId spell : {sim::kBarricadeWave, sim::kRebarLance, sim::kRisingSpire})
        for (size_t k = 0; k < 2; ++k) {
            Shrine s("mould");
            ASSERT_TRUE(s.stamped);
            s.Place(s.t.solution[k].stand);
            s.Cast(spell, s.t.solution[k].aim);
            s.Run(240);
            EXPECT_FALSE(s.Device(k).lit) << "mould " << k << " spell " << static_cast<int>(spell) << ": " << s.Device(k).count;
        }
}

// shatter-seal: the panel must break while it is frozen. Force alone, or heat and force, clears it and lights nothing.
TEST(Puzzles, OnlyAFrozenPanelShatters) {
    const auto panel = [](const Shrine& s) { return s.Device(1).spec.sensor; };
    {
        Shrine s("shatter-seal");
        ASSERT_TRUE(s.stamped);
        s.Place(s.t.solution[1].stand);
        for (int i = 0; i < 4; ++i) {
            s.ctx.casters.erase(1);
            s.Cast(sim::kPunch, s.t.solution[1].aim);
            s.Run(40);
            s.ctx.casters.erase(1);
            s.Cast(sim::kFireball, s.t.solution[1].aim);
            s.Run(40);
        }
        EXPECT_EQ(s.Events(sim::PuzzleEvent::Kind::Lit), 0u);
        EXPECT_EQ(s.Events(sim::PuzzleEvent::Kind::Reset), 0u);
        // The panel comes back, and the solution works.
        s.Run(300);
        const sim::SensorIds ids = sim::MakeSensorIds(s.simulation.Materials(), s.ids);
        EXPECT_EQ(sim::CountSensorVoxels(s.simulation.World(), ids, sim::SensorKind::Clear, panel(s).min, panel(s).max), 288u);
        EXPECT_GT(s.Solve(SolutionSpells(s.t), Budget(s.t)), 0);
    }
    {   // Frozen, then left to thaw: rime that goes by itself is no break.
        Shrine s("shatter-seal");
        ASSERT_TRUE(s.stamped);
        s.Place(s.t.solution[0].stand);
        ASSERT_EQ(s.Cast(s.t.solution[0].spell, s.t.solution[0].aim).refusal, sim::SpellRefusal::None);
        s.Run(1500);
        EXPECT_EQ(s.Events(sim::PuzzleEvent::Kind::Lit), 1u) << "the frost eye alone";
        EXPECT_FALSE(s.Device(1).lit);
        EXPECT_FALSE(s.Solved());
    }
}

// burn-way: a way dug or leapt to the plate is not enough, and the fire is not enough: both.
TEST(Puzzles, TheThicketMustBurnAndThePlateMustBeStoodOn) {
    Shrine s("burn-way");
    ASSERT_TRUE(s.stamped);
    s.Place(s.Device(1).spec.middle + glm::dvec3(0.0, 0.25, 0.0));
    s.Run(60);
    EXPECT_TRUE(s.Device(1).lit);
    EXPECT_FALSE(s.Solved());
    // Dug out from the front with blasts: the way is open and nothing burned.
    const sim::PuzzleDeviceSpec& fire = s.Device(0).spec;
    for (int i = 0; i < 8; ++i) {
        const glm::dvec3 at = glm::dvec3(0.5 * (fire.fuelMin.x + fire.fuelMax.x), fire.fuelMin.y + 8.0, fire.fuelMax.z - 1.5 * i);
        sim::Blast(s.simulation, voxel::QuantizeSphere(at, 1.0 / kVoxel), voxel::QuantizePower(6.0f));
    }
    s.Run(60);
    EXPECT_FALSE(s.Device(0).lit);
    EXPECT_FALSE(s.Solved());
    // The player away, the thatch grows back.
    s.Place(s.t.region.spawn);
    s.Run(300);
    EXPECT_EQ(s.simulation.World().GetVoxel(fire.fuelMin), s.ids.thatch);
    EXPECT_GT(s.Solve(SolutionSpells(s.t), Budget(s.t)), 0);
}

TEST(Puzzles, OldIceAnswersOnlyHeat) {
    const voxel::TurningTable& maps = voxel::WorldTurningTable();
    voxel::MaterialLibrary lib;
    const voxel::WorldMaterials m = voxel::RegisterDefaultWorldMaterials(lib);
    EXPECT_EQ(m.iceOld, voxel::kIceOldId);
    for (size_t map = 0; map < maps.maps.size(); ++map)
        EXPECT_EQ(maps.maps[map][m.iceOld], map == voxel::Map_Heat ? 0 : m.iceOld) << "map " << map;
    const sim::SensorIds ids = sim::MakeSensorIds(lib, m);
    EXPECT_EQ(ids.bits[m.iceOld], 8) << "a collider, and no cold: a frost rune beside it stays dark";
    Shrine s("old-ice-key");
    ASSERT_TRUE(s.stamped);
    const sim::Sensor& ice = s.Device(1).spec.sensor;
    const auto left = [&] { return sim::CountSensorVoxels(s.simulation.World(), ids, sim::SensorKind::Clear, ice.min, ice.max); };
    ASSERT_EQ(left(), 128u);
    s.Place(s.t.solution[0].stand);
    for (const sim::SpellId spell : {sim::kPunch, sim::kRebarLance, sim::kShatterSpike, sim::kFlashFreeze, sim::kBarricadeWave}) {
        s.ctx.casters.erase(1);
        s.Cast(spell, s.t.solution[0].aim);
        s.Run(60);
        EXPECT_EQ(left(), 128u) << "spell " << static_cast<int>(spell);
    }
    s.ctx.casters.erase(1);
    s.Cast(sim::kFireball, s.t.solution[0].aim);
    s.Run(60);
    EXPECT_LT(left(), ice.threshold);
}

TEST(Puzzles, AHatchKeepsOneCrate) {
    Shrine s("old-ice-key");
    ASSERT_TRUE(s.stamped);
    const auto crates = [&] {
        uint32_t n = 0;
        for (const auto [entity, body] : s.simulation.Scene().Registry().view<const scene::VoxelBody>().each())
            n += body.model && body.model->Name() == "key crate" ? 1u : 0u;
        return n;
    };
    const auto& hatch = [&]() -> const sim::PuzzleHatch& { return s.puzzles.sites[0].hatches[0]; };
    s.Run(120);
    ASSERT_EQ(crates(), 1u);
    EXPECT_EQ(hatch().made, 1u);
    EXPECT_EQ(s.Device(0).count, 0u) << "on the shelf, not on the plate";
    // Broken (here: gone), it comes back.
    s.simulation.Scene().Destroy(hatch().crate);
    s.Run(120);
    EXPECT_EQ(crates(), 1u);
    EXPECT_EQ(hatch().made, 2u);
    // Off its whole shelf, it goes back there after a moment, also from the plate itself.
    const auto move = [&](const glm::dvec3& to) {
        s.simulation.Scene().SetTransform(hatch().crate, glm::vec3(to), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true);
    };
    move(s.Device(0).spec.middle + glm::dvec3(-0.375, 0.2, -0.3));
    s.Run(30);
    EXPECT_GE(s.Device(0).count, s.Device(0).spec.sensor.threshold);
    EXPECT_FALSE(s.Solved()) << "the ice is whole";
    s.Run(300);
    EXPECT_EQ(crates(), 1u);
    EXPECT_EQ(hatch().made, 3u);
    EXPECT_EQ(s.Device(0).count, 0u);
    // Carried off: replaced. After the ice is gone the new one falls onto the plate.
    s.Place(s.t.solution[0].stand);
    s.simulation.Scene().Destroy(hatch().crate);
    s.Cast(sim::kFireball, s.t.solution[0].aim);
    s.Run(300);
    EXPECT_EQ(crates(), 1u);
    EXPECT_TRUE(s.Solved());
    EXPECT_GE(s.Device(0).count, s.Device(0).spec.sensor.threshold);
    // The site takes its crate with it, and a solved site makes none.
    sim::RemovePuzzle(s.simulation, s.puzzles, 1);
    EXPECT_EQ(crates(), 0u);
    ASSERT_TRUE(sim::StampPuzzle(s.simulation, s.puzzles, s.t, 1, false));
    s.Run(120);
    EXPECT_EQ(crates(), 0u);
}

TEST(Puzzles, ASpellOfAnotherElementAtADarkDeviceFizzles) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    s.Run(2);
    const glm::dvec3 basin = s.t.solution[0].aim, face = s.t.solution[1].aim;
    const uint32_t tick = s.simulation.Tick();
    EXPECT_TRUE(sim::SpellFizzles(s.simulation, sim::kFlashFreeze, basin, tick));
    EXPECT_TRUE(sim::SpellFizzles(s.simulation, sim::kPunch, face, tick));
    EXPECT_FALSE(sim::SpellFizzles(s.simulation, sim::kPitchfall, basin, tick));
    EXPECT_FALSE(sim::SpellFizzles(s.simulation, sim::kMoltenPour, basin, tick)) << "slag is hot";
    EXPECT_FALSE(sim::SpellFizzles(s.simulation, sim::kFlashFreeze, face, tick));
    EXPECT_FALSE(sim::SpellFizzles(s.simulation, sim::kFlashFreeze, s.t.region.spawn, tick)) << "far from every device";
    EXPECT_FALSE(sim::SpellFizzles(s.simulation, sim::kPunch, s.Device(2).spec.middle, tick)) << "a seal is no target";
    s.Place(s.t.solution[0].stand);
    s.Cast(sim::kPitchfall, basin);
    s.Run(90);
    ASSERT_TRUE(s.Device(0).lit);
    EXPECT_FALSE(sim::SpellFizzles(s.simulation, sim::kFlashFreeze, basin, s.simulation.Tick())) << "a lit device asks for nothing";
    // A second freeze while the first one holds is no mistake, and the mould's rune is farther from its mouth than most.
    Shrine panel("shatter-seal");
    ASSERT_TRUE(panel.stamped);
    panel.Place(panel.t.solution[0].stand);
    panel.Cast(sim::kShatterSpike, panel.t.solution[0].aim);
    panel.Run(60);
    ASSERT_TRUE(panel.Device(0).lit);
    EXPECT_FALSE(sim::SpellFizzles(panel.simulation, sim::kShatterSpike, panel.t.solution[0].aim, panel.simulation.Tick()));
    Shrine mould("mould");
    ASSERT_TRUE(mould.stamped);
    mould.Run(2);
    for (const sim::PuzzleStep& step : mould.t.solution) {
        EXPECT_TRUE(sim::SpellFizzles(mould.simulation, sim::kFlashFreeze, step.aim, mould.simulation.Tick()));
        EXPECT_FALSE(sim::SpellFizzles(mould.simulation, sim::kMoltenPour, step.aim, mould.simulation.Tick()));
    }
}

// The hatch and physics alone: what replaces a crate and what does not.
TEST(Puzzles, AHatchReplacesALightAFarAndAForgottenCrateButNeverAHeldOne) {
    Shrine s("old-ice-key");
    ASSERT_TRUE(s.stamped);
    s.Run(60);
    const auto hatch = [&]() -> const sim::PuzzleHatch& { return s.puzzles.sites[0].hatches[0]; };
    const auto step = [&](uint32_t ticks) {
        for (uint32_t i = 0; i < ticks; ++i) {
            sim::StepPuzzles(s.simulation, s.puzzles, s.simulation.Tick(), {}, sim::kOfflineMechanismLead);
            s.simulation.StepPhysics();
        }
    };
    const auto move = [&](const glm::dvec3& to) {
        s.simulation.Scene().SetTransform(hatch().crate, glm::vec3(to), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), true);
    };
    ASSERT_EQ(hatch().made, 1u);
    const glm::dvec3 near = glm::dvec3(hatch().spec.perch) * static_cast<double>(kVoxel) + glm::dvec3(3.0, 0.0, 0.0);
    // Held: any time, any distance.
    s.simulation.Scene().Registry().emplace_or_replace<scene::Held>(hatch().crate);
    move(near + glm::dvec3(9.0, 0.0, 0.0));
    step(900);
    EXPECT_EQ(hatch().made, 1u);
    s.simulation.Scene().Registry().remove<scene::Held>(hatch().crate);
    step(12);
    EXPECT_EQ(hatch().made, 2u) << "let go past the leash";
    // Near, its ice whole: 2 s.
    move(near);
    step(sim::kHatchReturnTicks - 12);
    EXPECT_EQ(hatch().made, 2u);
    step(24);
    EXPECT_EQ(hatch().made, 3u);
    // Matter in the cage: none until it is gone.
    const glm::ivec3 perch = hatch().spec.perch;
    s.simulation.World().FillBox(perch, perch + 2, s.ids.knitIron);
    move(near);
    step(sim::kHatchReturnTicks + 2 * sim::kHatchRetryTicks);
    EXPECT_EQ(hatch().made, 3u);
    EXPECT_EQ(hatch().crate, scene::kNoEntity);
    s.simulation.World().FillBox(perch, perch + 2, 0);
    step(sim::kHatchRetryTicks + 6);
    EXPECT_EQ(hatch().made, 4u);
    // The ice gone: time to lift it onto the plate, then a new one.
    const sim::Sensor& ice = s.Device(1).spec.sensor;
    s.simulation.World().FillBox(ice.min, ice.max, 0);
    step(12);
    move(near);
    step(sim::kHatchIdleTicks - 30);
    EXPECT_EQ(hatch().made, 4u);
    step(60);
    EXPECT_EQ(hatch().made, 5u);
    // Too light for its plate.
    const glm::dvec3 middle = (glm::dvec3(perch) + 0.5 * glm::dvec3(hatch().spec.model->Volume().Size())) * static_cast<double>(kVoxel);
    s.simulation.Scene().Damage(hatch().crate, glm::vec3(middle), 0.3f);
    step(12);
    EXPECT_EQ(hatch().made, 6u);
}

// ---- The devices of a session -------------------------------------------------------------------------------------

TEST(Sensors, WeightSumsFeetBodiesAndConjuredMatter) {
    Shrine s("weight-plate");
    ASSERT_TRUE(s.stamped);
    const sim::Sensor& w = s.Device(0).spec.sensor;
    ASSERT_EQ(w.kind, sim::SensorKind::Weight);
    s.Run(12);
    EXPECT_EQ(s.Device(0).count, 0u);
    // One player: 80 kg, not enough; the plate sinks part of the way.
    s.Place(s.Device(0).spec.middle + glm::dvec3(0.0, 0.125, 0.0));
    s.Run(20);
    EXPECT_EQ(s.Device(0).count, sim::kPlayerWeight);
    EXPECT_FALSE(s.Device(0).lit);
    EXPECT_GT(s.Pos(0), 0);
    EXPECT_LT(s.Pos(0), s.MaxPos(0));
    s.Place(s.t.region.spawn);
    s.Run(60);
    EXPECT_EQ(s.Pos(0), 0);
    // 8 x 8 x 4 voxels of knit: 256 x 2000 / (8 x 512) = 125 kg; stone (not conjured) weighs nothing here.
    const glm::ivec3 lo = w.min + glm::ivec3(4, 2, 4);
    sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box(lo, lo + glm::ivec3(8, 4, 8), s.ids.stone));
    s.Run(12);
    EXPECT_EQ(s.Device(0).count, 0u);
    sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box(lo, lo + glm::ivec3(8, 4, 8), s.ids.knitIron));
    s.Run(12);
    EXPECT_EQ(s.Device(0).count, 125u);
    EXPECT_TRUE(s.Solved());
}

TEST(Sensors, ABodyWeighsTheSumOfItsDensities) {
    Shrine s("weight-plate");
    ASSERT_TRUE(s.stamped);
    const auto crate = [&](int side) {
        voxel::VoxelVolume v(glm::ivec3{side});
        v.FillBox(glm::ivec3(0), glm::ivec3(side), s.ids.planks);
        return std::make_shared<voxel::VoxelModel>(std::move(v), voxel::kWorldPalette, "crate");
    };
    const auto model = crate(8);   // 1 m^3 of planks
    const auto density = static_cast<uint32_t>(std::lround(s.simulation.Materials().Get(voxel::kWorldPalette, s.ids.planks).density));
    EXPECT_EQ(sim::BodyWeight(s.simulation.Materials(), *model, kVoxel), density);
    scene::VoxelObjectDesc desc;
    desc.model = model;
    desc.position = glm::vec3(s.Device(0).spec.middle) + glm::vec3(-0.5f, 0.3f, -0.5f);
    ASSERT_NE(s.simulation.Scene().CreateVoxelObject(desc), scene::kNoEntity);
    s.Run(60);
    EXPECT_EQ(s.Device(0).count, density);
    EXPECT_TRUE(s.Solved()) << "a crate is an allowed alternate";
}

// ---- Scales -------------------------------------------------------------------------------------------------------

namespace {
    /// The pulley of pulley-gate: device 0 is its basket, device 1 its grid (80 kg). Puts `kg` of conjured metal in the basket.
    void Load(Shrine& s, int kg) {
        const sim::Sensor& box = s.Device(0).spec.sensor;
        const glm::ivec3 lo = box.min + glm::ivec3(4, 8, 4);
        sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box(lo, lo + glm::ivec3(16, 8, 16), 0));
        // A layer of 8 x 8 voxels of knit: 64 x 2000 / (8 x 512) = 31 kg.
        if (kg > 0) sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box(lo, lo + glm::ivec3(8, kg / 31, 8), s.ids.knitIron));
    }
    size_t Segments(const Shrine& s, size_t i) { return s.simulation.Scene().TryGet<scene::Mechanism>(s.Device(i).entity)->track.count; }
}

TEST(Scale, HeavierPanGoesDown) {
    EXPECT_EQ(sim::ScaleSide(101, 80), 1);
    EXPECT_EQ(sim::ScaleSide(100, 80), 0);
    EXPECT_EQ(sim::ScaleSide(60, 80), 0);
    EXPECT_EQ(sim::ScaleSide(59, 80), -1);
    Shrine s("pulley-gate");
    ASSERT_TRUE(s.stamped);
    ASSERT_EQ(s.Device(0).spec.kind, scene::MechanismKind::Scale);
    ASSERT_EQ(s.Device(1).spec.kind, scene::MechanismKind::Scale);
    s.Run(60);
    EXPECT_EQ(s.Pos(0), 0);
    Load(s, 124);
    for (int i = 0; i < 240; ++i) {
        s.Tick();
        // One chain: both pans are at the same part of their ways at every tick.
        EXPECT_NEAR(static_cast<double>(s.Pos(0)) / s.MaxPos(0), static_cast<double>(s.Pos(1)) / s.MaxPos(1), 1.5 / s.MaxPos(0)) << i;
    }
    EXPECT_EQ(s.Device(0).count, 125u);
    EXPECT_EQ(s.Pos(0), s.MaxPos(0));
    EXPECT_EQ(s.Pos(1), s.MaxPos(1));
    EXPECT_FALSE(s.Solved()) << "the grid is open, the plate behind it is not stood on";
    // One player is no match for the grid; with two it is.
    Load(s, 0);
    s.Run(240);
    EXPECT_EQ(s.Pos(0), 0);
    s.Place(s.Device(0).spec.middle);
    s.Run(120);
    EXPECT_EQ(s.Device(0).count, sim::kPlayerWeight);
    EXPECT_EQ(s.Pos(0), 0);
    s.twoPlayers = true;
    s.Run(240);
    EXPECT_EQ(s.Device(0).count, 2 * sim::kPlayerWeight);
    EXPECT_EQ(s.Pos(0), s.MaxPos(0));
}

TEST(Scale, ConjuredWeightExpires) {
    Shrine s("pulley-gate");
    ASSERT_TRUE(s.stamped);
    s.Place(s.t.solution[0].stand);
    ASSERT_EQ(s.Cast(sim::kBarricadeWave, s.t.solution[0].aim).refusal, sim::SpellRefusal::None);
    s.Run(300);
    EXPECT_GT(s.Device(0).count, 100u);
    EXPECT_EQ(s.Pos(1), s.MaxPos(1));
    s.Run(1500);
    EXPECT_EQ(s.Device(0).count, 0u);
    EXPECT_EQ(s.Pos(0), 0);
    EXPECT_EQ(s.Pos(1), 0) << "the grid is down again";
}

TEST(Scale, DeadbandStopsTwitching) {
    Shrine s("pulley-gate");
    ASSERT_TRUE(s.stamped);
    Load(s, 124);
    s.Run(60);
    // 93 kg against 80: the pans stop where they are, once, and stay.
    Load(s, 93);
    s.Run(30);
    const int16_t basket = s.Pos(0), grid = s.Pos(1);
    const size_t segments = Segments(s, 0);
    EXPECT_GT(basket, 0);
    EXPECT_LT(basket, s.MaxPos(0));
    const uint32_t newest = s.simulation.Scene().TryGet<scene::Mechanism>(s.Device(0).entity)->track.Newest().startTick;
    s.Run(600);
    EXPECT_EQ(s.Pos(0), basket);
    EXPECT_EQ(s.Pos(1), grid);
    EXPECT_EQ(Segments(s, 0), segments);
    EXPECT_EQ(s.simulation.Scene().TryGet<scene::Mechanism>(s.Device(0).entity)->track.Newest().startTick, newest);
}

// The grid is solid while it rises; a stop half way and the fall push out who stands in the doorway.
TEST(Scale, NobodyStaysInTheGrid) {
    Shrine s("pulley-gate");
    ASSERT_TRUE(s.stamped);
    const auto grid = [&] { return s.simulation.Scene().TryGet<scene::Mechanism>(s.Device(1).entity); };
    const glm::dvec3 doorway(s.Device(1).spec.middle.x, kG * kVoxel, s.Device(1).spec.middle.z);
    Load(s, 124);
    s.Run(40);
    ASSERT_TRUE(sim::IsMoving(*grid(), s.simulation.Tick()));
    EXPECT_EQ(sim::MechanismLayer(*grid(), s.simulation.Tick()), physics::Layer::Dynamic) << "nobody walks through the bars";
    s.Run(200);
    const auto inside = [&] {
        const double bottom = kG * kVoxel + s.Pos(1) / 128.0;
        return std::abs(s.state.position.z - doorway.z - 0.125) < 0.4 && std::abs(s.state.position.x - doorway.x) < 0.7 && s.state.position.y + 1.7 > bottom;
    };
    // It falls on the player, and stops half way.
    s.Place(doorway);
    Load(s, 0);
    s.Run(100);
    Load(s, 93);
    s.Run(30);
    EXPECT_GT(s.Pos(1), 0);
    EXPECT_LT(s.Pos(1), s.MaxPos(1));
    EXPECT_FALSE(inside()) << "z " << s.state.position.z - doorway.z;
    // It comes down for good.
    Load(s, 124);
    s.Run(240);
    s.Place(doorway);
    Load(s, 0);
    s.Run(300);
    EXPECT_EQ(s.Pos(1), 0);
    EXPECT_FALSE(inside()) << "z " << s.state.position.z - doorway.z;
}

TEST(Puzzles, AVaneTurnsAQuarterForEachWind) {
    Shrine s("vane-shaft");
    ASSERT_TRUE(s.stamped);
    const sim::PuzzleStep& step = s.t.solution[0];
    s.Place(step.stand);
    ASSERT_EQ(s.Cast(step.spell, step.aim).refusal, sim::SpellRefusal::None);
    s.Run(120);
    EXPECT_EQ(s.Pos(0), 1024) << "one zone, one quarter, however long it blows";
    EXPECT_FALSE(s.Device(0).lit);
    EXPECT_EQ(s.Pos(1), 0);
    // A push at the foot of the chimney does not reach the wheel.
    s.ctx.casters.erase(1);
    s.Cast(sim::kPunch, step.aim);
    s.Run(120);
    EXPECT_EQ(s.Pos(0), 1024);
}

TEST(Puzzles, AWrongOrderPutsTheRunesOutAndSpendsTheMatter) {
    Shrine s("vault-of-three");
    ASSERT_TRUE(s.stamped);
    const auto cast = [&](size_t k) {
        s.Place(s.t.solution[k].stand);
        ASSERT_EQ(s.Cast(s.t.solution[k].spell, s.t.solution[k].aim).refusal, sim::SpellRefusal::None);
        s.Run(static_cast<int>(s.t.solution[k].waitTicks));
    };
    cast(0);
    EXPECT_TRUE(s.Device(0).lit);
    cast(2);   // the third before the second
    EXPECT_EQ(s.Events(sim::PuzzleEvent::Kind::Reset), 1u);
    EXPECT_FALSE(s.Device(0).lit);
    EXPECT_FALSE(s.Device(2).lit) << "the ice still lies there, but it is spent";
    EXPECT_TRUE(s.Device(2).holds);
    EXPECT_TRUE(s.Device(2).spent);
    s.Run(1800);
    EXPECT_FALSE(s.Device(2).spent) << "the ice is gone: the rune may light again";
    EXPECT_GT(s.Solve(SolutionSpells(s.t), Budget(s.t)), 0);
}

TEST(Puzzles, ColdPutsABrazierOutAndItsFuelComesBack) {
    Shrine s("brazier-ring");
    ASSERT_TRUE(s.stamped);
    s.Place(s.t.solution[0].stand);
    s.Cast(s.t.solution[0].spell, s.t.solution[0].aim);
    s.Run(60);
    ASSERT_TRUE(s.Device(0).lit);
    const sim::PuzzleDeviceSpec& b = s.Device(0).spec;
    sim::ApplyOp(s.simulation.World(), sim::WorldOp::Box(b.fuelMin, b.fuelMin + glm::ivec3(8, 1, 8), s.ids.ice));
    s.Run(1);
    EXPECT_FALSE(s.Device(0).lit) << "a douse does not wait for the hold";
    // The ice is authored here, so it does not melt: the fire dies and the box is laid full of timber again.
    s.Run(1500);
    uint32_t planks = 0;
    for (int z = b.fuelMin.z; z < b.fuelMax.z; ++z)
        for (int y = b.fuelMin.y; y < b.fuelMax.y; ++y)
            for (int x = b.fuelMin.x; x < b.fuelMax.x; ++x) planks += s.simulation.World().GetVoxel({x, y, z}) == s.ids.planks ? 1u : 0u;
    EXPECT_EQ(planks, 8u * 4u * 8u);
}

TEST(Puzzles, AHalfSolvedSiteKeepsItsStateAndItsHoldAcrossARebuild) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    s.Place(s.t.solution[0].stand);
    s.Cast(s.t.solution[0].spell, s.t.solution[0].aim);
    s.Run(90);
    ASSERT_TRUE(s.Device(0).lit);
    const uint32_t held = s.Device(0).lastHeld;
    sim::RemovePuzzle(s.simulation, s.puzzles, 1);
    ASSERT_TRUE(sim::StampPuzzle(s.simulation, s.puzzles, s.t, 1, false));
    EXPECT_TRUE(s.Device(0).lit);
    EXPECT_EQ(s.Device(0).lastHeld, held);
    EXPECT_EQ(s.Pos(0), sim::kRuneLit);
    EXPECT_FALSE(s.Device(1).lit);
    EXPECT_FALSE(s.Solved());
    // A hold that ended while the site was away is over at its first step.
    s.Run(600);   // the pitch burns out
    sim::RemovePuzzle(s.simulation, s.puzzles, 1);
    s.Run(1300);
    ASSERT_TRUE(sim::StampPuzzle(s.simulation, s.puzzles, s.t, 1, false));
    EXPECT_TRUE(s.Device(0).lit);
    s.Run(1);
    EXPECT_FALSE(s.Device(0).lit);
}

TEST(Puzzles, AGlyphPulsesWhileItsHoldRunsOut) {
    Shrine s;
    ASSERT_TRUE(s.stamped);
    s.Place(s.t.solution[0].stand);
    s.Cast(s.t.solution[0].spell, s.t.solution[0].aim);
    s.Run(90);
    ASSERT_TRUE(s.Device(0).lit);
    const scene::Entity lit = s.simulation.Scene().TryGet<sim::PuzzleGlyphs>(s.Device(0).entity)->lit;
    uint32_t shown = 0, hidden = 0, longest = 0, run = 0;
    for (int i = 0; i < 3000 && s.Device(0).lit; ++i) {
        s.Tick();
        if (s.simulation.Scene().TryGet<scene::VoxelBody>(lit)->visible) {
            ++shown;
            run = 0;
        } else {
            ++hidden;
            longest = std::max(longest, ++run);
        }
    }
    EXPECT_GT(shown, 1000u);
    EXPECT_GE(hidden, 45u);
    EXPECT_LE(longest, 20u) << "a pulse, not a dark glyph";
}

TEST(DeviceSet, BuildsNearPlayersAndTakesAwayFarOnes) {
    Shrine s("rune-pair", false);
    ASSERT_TRUE(s.built);
    std::vector<sim::PuzzlePlacement> plan(1);
    plan[0].key = 7;
    plan[0].t = s.t;
    sim::DeviceSet set;
    sim::PuzzleStore store;
    set.puzzles.shared = &store;
    uint32_t laid = 0;
    const auto lay = [&](const sim::PuzzlePlacement& p) {
        sim::ApplyTemplateOps(s.simulation, p.t.region);
        plan[0].matter = true;
        ++laid;
        return true;
    };
    const double y = kG * kVoxel;
    const std::array<glm::dvec3, 1> away = {glm::dvec3(50.0, y, 0.0)}, near = {glm::dvec3(40.0, y, 0.0)}, edge = {glm::dvec3(60.0, y, 0.0)},
                                    gone = {glm::dvec3(65.0, y, 0.0)};
    EXPECT_TRUE(set.Build(s.simulation, plan, away, {}, lay).built.empty());
    EXPECT_TRUE(set.Build(s.simulation, plan, near, [](uint32_t) { return true; }, lay).built.empty()) << "another zone holds it";
    EXPECT_EQ(laid, 0u);
    ASSERT_EQ(set.Build(s.simulation, plan, near, {}, lay).built.size(), 1u);
    EXPECT_EQ(laid, 1u);
    EXPECT_TRUE(set.Holds(7));
    EXPECT_EQ(set.Live(), 3u);
    EXPECT_TRUE(set.Build(s.simulation, plan, near, {}, lay).built.empty());
    EXPECT_TRUE(set.Remove(s.simulation, plan, edge).removed.empty()) << "kept up to 64 m";
    EXPECT_EQ(set.Remove(s.simulation, plan, gone).removed.size(), 1u);
    EXPECT_EQ(set.Live(), 0u);
    ASSERT_EQ(set.Build(s.simulation, plan, near, {}, lay).built.size(), 1u);
    EXPECT_EQ(laid, 1u) << "its matter is laid once";
    plan[0].matter = false;   // a reset took it
    EXPECT_EQ(set.Remove(s.simulation, plan, near).removed.size(), 1u);
}

// [pz-3] The second hint line names a spell that the template's own solution casts at the device.
TEST(PuzzleHelp, NamesASpellOfTheSolutionForEveryDevice) {
    voxel::MaterialLibrary lib;
    const voxel::WorldMaterials m = voxel::RegisterDefaultWorldMaterials(lib);
    for (const std::string_view name : sim::PuzzleTemplateNames()) {
        sim::PuzzleTemplate t;
        ASSERT_TRUE(sim::BuildPuzzleTemplate(name, m, kVoxel, {0, kG, 0}, t));
        for (const sim::PuzzleDeviceSpec& d : t.devices) {
            if (d.kind == scene::MechanismKind::Seal) continue;
            const sim::SpellId spell = sim::SpellForDevice(d.kind, static_cast<uint8_t>(d.element), static_cast<uint8_t>(d.form));
            EXPECT_TRUE(std::any_of(t.solution.begin(), t.solution.end(), [&](const sim::PuzzleStep& s) { return s.cast && s.spell == spell; }))
                << name << ": " << sim::DeviceName(d.element, d.form, d.kind);
        }
    }
}

TEST(PuzzleHelp, ShowsAfterAMinuteWithoutProgressNearADevice) {
    Shrine s;
    ASSERT_TRUE(s.initialized);
    const glm::vec3 at(-2.0f, kG * kVoxel, 2.0f), far(0.0f, kG * kVoxel, 40.0f);
    sim::PuzzleHelp help;
    const uint32_t t0 = s.simulation.Tick();
    EXPECT_FALSE(help.Update(s.simulation, at, t0));
    EXPECT_FALSE(help.Update(s.simulation, at, t0 + sim::kPuzzleHelpTicks - 1));
    const std::optional<sim::SpellId> spell = help.Update(s.simulation, at, t0 + sim::kPuzzleHelpTicks);
    ASSERT_TRUE(spell.has_value());
    EXPECT_EQ(*spell, sim::kPitchfall) << "the basin is the nearest";
    // Away and back: the minute starts again.
    EXPECT_FALSE(help.Update(s.simulation, far, t0 + sim::kPuzzleHelpTicks + 10));
    EXPECT_FALSE(help.Update(s.simulation, at, t0 + sim::kPuzzleHelpTicks + 20));
    // Progress: the basin lights, and the next hint is the face's, a minute after it.
    s.Place(s.t.solution[0].stand);
    sim::PuzzleHelp second;
    const uint32_t t1 = s.simulation.Tick();
    EXPECT_FALSE(second.Update(s.simulation, at, t1));
    s.Cast(s.t.solution[0].spell, s.t.solution[0].aim);
    for (int i = 0; i < 120; ++i) {
        s.Tick();
        EXPECT_FALSE(second.Update(s.simulation, at, s.simulation.Tick()));
    }
    EXPECT_FALSE(second.Update(s.simulation, at, t1 + sim::kPuzzleHelpTicks)) << "the minute runs from the progress";
    EXPECT_EQ(second.Update(s.simulation, at, s.simulation.Tick() + sim::kPuzzleHelpTicks), std::optional<sim::SpellId>(sim::kFlashFreeze));
}

// ---- The puzzles of the land's structures ([pz-5]) --------------------------------------------------------------------

namespace {
    /// A structure on the flat bench ground and its puzzle.
    struct PlacedSite {
        voxel::LandStructureSite site;
        std::shared_ptr<const voxel::BenchResult> bench;
        std::vector<sim::PuzzlePlacement> plan;
    };
    PlacedSite PlaceSite(voxel::LandStructureKind kind, uint32_t seed, int turn) {
        voxel::BenchStructure s;
        s.kind = kind;
        s.seed = seed;
        s.turn = turn;
        voxel::BenchOptions options;
        options.threads = 2;
        options.checks = false;
        PlacedSite out;
        out.bench = std::make_shared<const voxel::BenchResult>(voxel::RunStructureBench(s, voxel::BenchTerrain{}, options));
        if (!out.bench->error.empty()) return out;
        // The bench's own hash of a seed (RunStructureBench).
        out.site = voxel::PlanLandStructureAt(*out.bench->map, out.bench->land, kind, out.bench->middle, turn, Hash32(seed * 0x9e3779b9u + 0x62656e63u));
        voxel::LandStructures all;
        all.sites.push_back(out.site);
        voxel::MaterialLibrary scratch;
        out.plan = sim::PlanLandPuzzles(all, voxel::RegisterDefaultWorldMaterials(scratch), kVoxel);
        return out;
    }

    void ExpectSolvedInPlace(const PlacedSite& p) {
        ASSERT_EQ(p.bench->error, "");
        ASSERT_EQ(p.plan.size(), 1u);
        const sim::PuzzleTemplate& t = p.plan[0].t;
        SCOPED_TRACE(t.name + " turn " + std::to_string(p.site.turn));
        Shrine s(p.bench, t);
        ASSERT_TRUE(s.stamped);
        // The slabs stand in free air and the seal fills the vault's door.
        s.Place(t.region.spawn);
        EXPECT_NEAR(s.state.position.y, t.region.spawn.y, 0.1) << "the player stands on the hall's floor";
        std::string why;
        int ticks = 0;
        bool arrived = true;
        for (size_t k = 0; k < t.solution.size() && !s.Solved(); ++k) {
            const sim::PuzzleStep& step = t.solution[k];
            const int walk = s.WalkTo(step.stand, 400);
            arrived = arrived && walk < 400;
            why += "step " + std::to_string(k) + " walked " + std::to_string(walk);
            if (step.cast) {
                s.Run(20);
                s.ctx.casters.erase(1);   // the pool is the pilot's matter, not this test's
                const sim::CastSpellResult r = s.Cast(step.spell, step.aim);
                if (r.refusal != sim::SpellRefusal::None) why += std::string(" refused: ") + sim::ToString(r.refusal);
            }
            s.Run(static_cast<int>(step.waitTicks));
            if (step.device >= 0) {
                const sim::PuzzleDevice& d = s.Device(static_cast<size_t>(step.device));
                why += " count " + std::to_string(d.count) + (d.lit ? " lit; " : " dark; ");
            }
            ticks += walk + 20 + static_cast<int>(step.waitTicks);
        }
        for (int i = 0; i < 180 && !s.Solved(); ++i) s.Tick();
        EXPECT_TRUE(arrived) << why;
        EXPECT_TRUE(s.Solved()) << why << " feet " << s.state.position.x << " " << s.state.position.y << " " << s.state.position.z;
        EXPECT_EQ(s.Events(sim::PuzzleEvent::Kind::Reset), 0u);
        EXPECT_LE(ticks, 60 * 45) << "a site is a short stop";
        // The seal sinks and the vault is open: the player walks in.
        s.Run(240);
        EXPECT_EQ(s.Pos(s.Seal()), s.MaxPos(s.Seal()));
        const voxel::TallyShrine shrine = voxel::TallyShrineOf(p.site);
        const voxel::RuinCellar cellar = voxel::RuinCellarOf(p.site);
        const voxel::MineMaze maze = voxel::MineMazeOf(p.site);
        // A lock of the maze on the way opens a door: what lies behind it is the next district.
        voxel::TowerBox beyond = maze.vault;
        if (maze.placed && !p.plan[0].tally) {
            beyond = maze.locks[p.plan[0].key - sim::kMazePuzzleKey].door;
            const glm::vec3 out = beyond.max.x - beyond.min.x > beyond.max.z - beyond.min.z ? glm::vec3(0.0f, 0.0f, 1.5f) : glm::vec3(1.5f, 0.0f, 0.0f);
            const glm::vec3 from = 0.5f * (beyond.min + beyond.max) - glm::vec3(t.region.spawn);
            const float sign = glm::dot(out, from) > 0.0f ? 1.0f : -1.0f;
            beyond.min += sign * out;
            beyond.max += sign * out;
        }
        const voxel::TowerBox& vault = shrine.placed ? shrine.vault : maze.placed ? beyond : cellar.vault;
        const glm::dvec3 in = 0.5 * glm::dvec3(vault.min + vault.max);
        size_t door = 0;   // the first seal: the third lock of the maze has another one behind its vault
        while (s.Device(door).spec.kind != scene::MechanismKind::Seal) ++door;
        const glm::dvec3 seal = s.Device(door).spec.middle;
        const glm::dvec3 front = seal + 2.0 * glm::normalize(glm::dvec3(seal.x - in.x, 0.0, seal.z - in.z));
        if (!shrine.placed) s.WalkTo(s.t.solution.back().stand, 400);
        s.WalkTo(front, 400);
        EXPECT_LT(s.WalkTo(in, 400), 400) << "into the vault: feet " << s.state.position.x << " " << s.state.position.y << " " << s.state.position.z << ", middle " << in.x << " " << in.z;
    }
}

TEST(LandPuzzles, EveryShrineIsSolvedInItsHall) {
    // Every layout with every pair of elements, at the turns in turn.
    std::vector<int> seen;
    int turn = 0;
    for (uint32_t seed = 1; seed < 400 && seen.size() < 18; ++seed) {
        voxel::LandStructureSite probe = PlaceSite(voxel::LandStructureKind::TallyShrine, seed, 0).site;
        const voxel::TallyShrine shrine = voxel::TallyShrineOf(probe);
        const std::pair<int, int> pair = std::minmax(static_cast<int>(shrine.elements[0]), static_cast<int>(shrine.elements[1]));
        const int key = static_cast<int>(shrine.layout) * 100 + pair.first * 10 + pair.second;
        if (std::find(seen.begin(), seen.end(), key) != seen.end()) continue;
        seen.push_back(key);
        SCOPED_TRACE(std::string(voxel::ShrineLayoutName(shrine.layout)) + " seed " + std::to_string(seed));
        ExpectSolvedInPlace(PlaceSite(voxel::LandStructureKind::TallyShrine, seed, turn));
        turn = (turn + 1) % 4;
    }
    EXPECT_EQ(seen.size(), 18u) << "3 layouts with 6 pairs of elements";
}

TEST(LandPuzzles, TheCellarIsSolvedAtEveryTurn) {
    for (int turn = 0; turn < 4; ++turn) ExpectSolvedInPlace(PlaceSite(voxel::LandStructureKind::RuinCellar, 1, turn));
}

// The three locks of the mine's maze, each with its own player: the runes' elements and the doors come from the hash.
TEST(LandPuzzles, TheMazesLocksAreSolvedAtEveryTurn) {
    for (int turn = 0; turn < 4; ++turn)
        for (uint32_t seed = 1; seed <= 3; ++seed) {
            PlacedSite maze = PlaceSite(voxel::LandStructureKind::MineMaze, seed, turn);
            ASSERT_EQ(maze.bench->error, "");
            ASSERT_EQ(maze.plan.size(), 3u);
            for (size_t k = 0; k < 3; ++k) {
                EXPECT_EQ(maze.plan[k].key, sim::kMazePuzzleKey + k);
                EXPECT_EQ(maze.plan[k].tally, k == 2);
                SCOPED_TRACE("seed " + std::to_string(seed));
                PlacedSite one;
                one.site = maze.site;
                one.bench = maze.bench;
                one.plan = {maze.plan[k]};
                ExpectSolvedInPlace(one);
            }
        }
}

TEST(LandPuzzles, FourQuarterTurnsAreNoTurn) {
    voxel::MaterialLibrary scratch;
    const voxel::WorldMaterials m = voxel::RegisterDefaultWorldMaterials(scratch);
    const sim::PuzzleTemplate a = sim::BuildShrinePuzzle(voxel::ShrineLayout::Screen, {voxel::ShrineElement::Metal, voxel::ShrineElement::Pressure}, 1, m, kVoxel, {40, 96, -24});
    sim::PuzzleTemplate b = a;
    for (int i = 0; i < 4; ++i) {
        ASSERT_TRUE(sim::TurnPuzzle(b, 1, kVoxel));
        EXPECT_EQ(b.min == a.min && b.max == a.max, i == 3) << i;
    }
    ASSERT_EQ(a.devices.size(), b.devices.size());
    for (size_t i = 0; i < a.devices.size(); ++i) {
        EXPECT_EQ(a.devices[i].sensor.min, b.devices[i].sensor.min);
        EXPECT_EQ(a.devices[i].sensor.max, b.devices[i].sensor.max);
        EXPECT_EQ(a.devices[i].middle, b.devices[i].middle);
        EXPECT_EQ(a.region.mechanisms[i].spawnVoxel, b.region.mechanisms[i].spawnVoxel);
        EXPECT_EQ(a.region.mechanisms[i].quarterTurns, b.region.mechanisms[i].quarterTurns);
    }
    // A template with a hatch is not turned.
    sim::PuzzleTemplate hatch;
    ASSERT_TRUE(sim::BuildPuzzleTemplate("old-ice-key", m, kVoxel, glm::ivec3(0), hatch));
    ASSERT_FALSE(hatch.hatches.empty());
    EXPECT_FALSE(sim::TurnPuzzle(hatch, 1, kVoxel));
}

// A key names a site kind and its place in the plan: a pad, a shrine and a cellar never share one.
TEST(LandPuzzles, TheKeysNameTheirKind) {
    voxel::LandStructures all;
    for (const voxel::LandStructureKind kind : {voxel::LandStructureKind::RuinCellar, voxel::LandStructureKind::TallyShrine, voxel::LandStructureKind::TallyShrine})
        all.sites.push_back(PlaceSite(kind, 1, 0).site);
    voxel::MaterialLibrary scratch;
    const std::vector<sim::PuzzlePlacement> plan = sim::PlanLandPuzzles(all, voxel::RegisterDefaultWorldMaterials(scratch), kVoxel);
    ASSERT_EQ(plan.size(), 3u);
    EXPECT_EQ(plan[0].key, sim::kCellarPuzzleKey);
    EXPECT_EQ(plan[1].key, sim::kShrinePuzzleKey);
    EXPECT_EQ(plan[2].key, sim::kShrinePuzzleKey + 1);
    sim::QuestPlan quests;
    sim::SetSealQuests(quests, plan);
    ASSERT_EQ(quests.quests.size(), 3u);
    EXPECT_EQ(quests.quests[0].name, "RUIN CELLAR");
    EXPECT_EQ(quests.quests[0].id, sim::kSealQuestBase + sim::kCellarPuzzleKey);
}
