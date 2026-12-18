// The summit tower's course (engine/docs/design/summit-tower.md "Tests"): the tower stamped by the land stamper on flat
// ground, its sliding slabs built and driven by the door set (sim::DoorSet), and a player stepped by the movement rule
// (sim::StepPlayer) through the server's cast pipeline (sim::CastSpell, sim::RunScheduled) and the mechanisms' pose and
// step. Each section of the spiral stair is passed with its move, and none of the spells' with walking and jumping
// alone; a fall into the shaft hurts but never kills.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <memory>
#include <span>
#include <string>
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
    constexpr int kG = 96;                       // flat ground: voxels y < 96, its top at 12 m
    constexpr float kGround = kG * kVoxel;
    constexpr float kEye = 1.62f;

    /// Flat ground with the land structures of `structures` stamped as the land generator stamps them.
    class TowerGround final : public voxel::IWorldGenerator {
    public:
        TowerGround(voxel::LandStructures structures, const voxel::WorldMaterials& m) : m_Structures(std::move(structures)), m_M(m) {}

        voxel::ChunkContent Generate(const glm::ivec3& coord, voxel::Chunk& chunk) const override {
            constexpr int n = voxel::kChunkSize;
            const glm::ivec3 c0 = coord * n;
            int lo = 0, hi = 0;
            const bool stamped = voxel::LandStructureRows(m_Structures, c0.x, c0.z, c0.x + n, c0.z + n, lo, hi) && hi > c0.y && lo < c0.y + n;
            if (!stamped) {
                if (c0.y >= kG) return {voxel::ChunkKind::Empty, 0};
                if (c0.y + n <= kG - 1) return {voxel::ChunkKind::Uniform, m_M.stone};
            }
            for (int z = 0; z < n; ++z)
                for (int y = 0; y < n; ++y)
                    for (int x = 0; x < n; ++x) {
                        const int wy = c0.y + y;
                        chunk.ids[voxel::Chunk::VoxelIndex(x, y, z)] = wy < kG - 1 ? m_M.stone : wy == kG - 1 ? m_M.grass : uint8_t{0};
                    }
            if (stamped) {
                std::array<float, n * n> ground;
                ground.fill(static_cast<float>(kG));
                voxel::StampLandStructures(m_Structures, m_M, kVoxel, coord, ground.data(), chunk);
            }
            return {voxel::ChunkKind::Dense, 0};
        }
        voxel::HeightBounds VerticalBounds() const override { return {0.0f, 64.0f}; }

    private:
        voxel::LandStructures m_Structures;
        voxel::WorldMaterials m_M;
    };

    sim::SimulationConfig TowerConfig(int across = 10) {
        sim::SimulationConfig config;
        config.chunkCapacity = 6144;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVoxel;
        config.world.windowSize = {across, 6, across};
        config.world.fullHeight = true;   // the whole tower, ground to top, stays loaded
        config.physics.maxBodies = 1024;
        config.physics.maxBodyPairs = 2048;
        config.physics.maxContactConstraints = 2048;
        config.physics.threads = 1;
        return config;
    }

    /// The tower on flat ground at the origin (its front to +x), its sliding slabs, one player, the cast pipeline.
    struct TowerYard {
        explicit TowerYard(int across = 10) : simulation(sim::ServerConfig(TowerConfig(across))) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            voxel::LandStructures structures;
            structures.sites.push_back(voxel::PlanSummitTower(ids, kVoxel, {0.0f, 0.0f}, 0, kGround, kGround - 1.5f));
            voxel::IndexLandStructures(structures, kVoxel);
            course = voxel::SummitTowerCourseOf(structures.sites[0]);
            initialized = simulation.Initialize(std::make_shared<TowerGround>(structures, ids));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(course.centre) + glm::dvec3(0.0, 16.0, 0.0));
            plan = std::make_shared<const std::vector<sim::BuildingDoor>>(sim::PlanBuildingDoors(structures, kVoxel, simulation.WorldMaterialIds()));
            doors = sim::DoorSet(plan);
            traps = sim::TrapSet(plan);
            table = sim::BuildSpellTable(kVoxel);
            ctx.walls = sim::WindowWalls(simulation.World());
            state.position = course.stages[0].steps.front().from;
            character = simulation.Physics().CreateCharacter(sim::PlayerCharacterDesc(state.position, ctx.tuning));
        }

        /// One tick in the server's order: the door set (every kDoorStepTicks, the shaft's middle its player: it builds the
        /// slabs and never waits for a player to leave them), the mechanisms' pose, the step, the casts' follow-ups, the
        /// mechanisms' step, physics.
        sim::PlayerStepResult Tick(const sim::PlayerInput& input) {
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(course.centre)};
            simulation.UpdateStreaming(focus);
            const uint32_t tick = simulation.Tick();
            if (tick % sim::kDoorStepTicks == 7) {
                // The crumbling blocks see the feet only when a test asks (the slabs' builds never wait for them).
                const std::array<glm::dvec3, 2> both = {glm::dvec3(course.centre), glm::dvec3(state.position)};
                const sim::DoorStepResult r = doors.Step(simulation, feetToDoors ? std::span<const glm::dvec3>(both) : std::span<const glm::dvec3>(focus));
                crumbled += r.crumbled;
                for (const sim::MechanismChange& c : r.moves) {
                    leadMin = std::min(leadMin, static_cast<int64_t>(c.segment.startTick) - static_cast<int64_t>(tick));
                    ++moves;
                }
            }
            // [trap-1] The blades' zones ahead and this tick's strikes, as the server's StepTraps (before the step).
            const std::array<sim::TrapTarget, 1> target = {sim::TrapTarget{1, state.position}};
            const auto trapStart = std::chrono::steady_clock::now();
            const sim::TrapStepResult strikes = traps.Step(tick, target, kVoxel, [&](sim::Zone& z) {
                z.zoneId = sim::TakeFreeZoneId(ctx, simulation.Zones());
                if (z.zoneId == 0 || !simulation.Zones().Insert(z)) return false;
                zoneLeadMin = std::min(zoneLeadMin, static_cast<int64_t>(z.startTick) - static_cast<int64_t>(tick));
                return true;
            });
            const double trapSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - trapStart).count();
            trapStepSeconds += trapSeconds;
            trapStepMax = std::max(trapStepMax, trapSeconds);
            ++trapSteps;
            for (const sim::TrapHit& h : strikes.hits) {
                ++trapHits;
                trapDamage += h.amount;
                lastHitTick = tick;
            }
            simulation.Terrain().FlushBox(sim::PlayerReach(state.position, ctx.tuning));
            sim::PoseMechanisms(simulation, tick, sim::PlayerReach(state.position, ctx.tuning));
            sim::PushOutOfMechanisms(simulation, tick, state, character, ctx.tuning);
            const sim::PlayerZones zones{&simulation.Zones(), &simulation.World(), tick, static_cast<uint8_t>(1u << 1)};
            sim::PlayerStepResult r = sim::StepPlayer(simulation.Physics(), simulation.Terrain(), character, state, input, ctx.tuning, sim::PlayArea{},
                                                      zones, simulation.FixedTimeStep());
            const std::vector<sim::SpellTarget> targets = {{1, 1, state.position}};
            sim::RunScheduled(simulation, table, ctx, tick, targets);
            sim::StepMechanisms(simulation, tick, true);
            simulation.StepPhysics();
            if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
            if (overTicks < 0 && state.position.y > overHeight) overTicks = static_cast<int>(tick - overFrom);
            lastButtons = input.buttons;
            return r;
        }

        /// Ticks until the door set built every mechanism in reach (it builds `DoorBudget::buildsPerStep` a step).
        void BuildAll() {
            for (int i = 0; i < 8 * static_cast<int>(sim::kDoorStepTicks); ++i) Tick(sim::PlayerInput{});
        }

        /// The player stands at `feet` with nothing on it, mana full, and settles there.
        void Place(const glm::vec3& feet) {
            state = sim::PlayerState{};
            state.position = feet + glm::vec3(0.0f, 0.05f, 0.0f);
            simulation.Physics().SetCharacterState(character, state.position, glm::vec3(0.0f));
            ctx.casters.erase(1);
            lastButtons = 0;
            for (int i = 0; i < 20; ++i) Tick(sim::PlayerInput{});
        }

        sim::CastSpellResult Cast(sim::SpellId spell, const glm::dvec3& target, const sim::SpellGesture& gesture = {}) {
            sim::SpellCast c;
            c.player = 1;
            c.team = 1;
            c.spell = spell;
            c.inputTick = simulation.Tick();
            c.eye = glm::dvec3(state.position) + glm::dvec3(0.0, kEye, 0.0);
            c.dir = glm::vec3(glm::normalize(target - c.eye));
            c.casterState = &state;
            c.gesture = gesture;
            const std::vector<sim::SpellTarget> targets = {{1, 1, state.position}};
            return sim::CastSpell(simulation, table, c, ctx, targets);
        }

        glm::ivec3 Q(const glm::vec3& metres) const {
            const double q = 16.0 / static_cast<double>(kVoxel);
            return {static_cast<int32_t>(std::llround(metres.x * q)), static_cast<int32_t>(std::llround(metres.y * q)),
                    static_cast<int32_t>(std::llround(metres.z * q))};
        }

        /// Walk toward `target` (horizontally); `jump` presses Jump on the ground (an edge: never two ticks running).
        sim::PlayerInput WalkTo(const glm::vec3& target, bool jump, bool run = false) const {
            sim::PlayerInput in;
            const glm::vec3 d(target.x - state.position.x, 0.0f, target.z - state.position.z);
            const float len = std::sqrt(d.x * d.x + d.z * d.z);
            if (len > 0.08f) {
                int16_t pitch = 0;
                sim::AimAngles(d / len, in.yaw, pitch);
                in.moveZ = static_cast<int8_t>(std::clamp(static_cast<int>(len / 0.4f * 127.0f), 40, 127));
            }
            uint8_t b = run ? sim::PlayerButton_Run : 0;
            if (jump && state.OnGround() && (lastButtons & sim::PlayerButton_Jump) == 0) b |= sim::PlayerButton_Jump;
            in.buttons = b;
            return in;
        }

        /// Section `k` is passed: the feet on the ground in its goal (on the top for the last).
        bool Reached(size_t k) const {
            if (!state.OnGround()) return false;
            return course.stages[k].goal.Contains(state.position) || (k + 1 == course.stages.size() && course.top.Contains(state.position));
        }

        /// The slab `k` of the course (its key in the door set: the only site, index 0), or no entity.
        const scene::Mechanism* Slab(size_t k) {
            const auto it = doors.Doors().find(static_cast<uint32_t>(k));
            return it == doors.Doors().end() ? nullptr : simulation.Scene().TryGet<scene::Mechanism>(it->second);
        }

        sim::Simulation simulation;
        sim::SpellTable table;
        sim::CastContext ctx;
        sim::PlayerState state;
        physics::CharacterId character;
        voxel::SummitTowerCourse course;
        std::shared_ptr<const std::vector<sim::BuildingDoor>> plan;
        sim::DoorSet doors;
        sim::TrapSet traps;
        bool feetToDoors = false;
        uint32_t crumbled = 0;
        int trapHits = 0, trapDamage = 0;
        uint32_t lastHitTick = 0;
        double trapStepSeconds = 0.0, trapStepMax = 0.0;
        int trapSteps = 0;
        int64_t zoneLeadMin = 1 << 30;   ///< the fewest ticks a blade's zone went out ahead of its start
        int64_t leadMin = 1 << 30;   ///< the fewest ticks a slab's segment was given ahead of its start
        int moves = 0;
        float overHeight = 1.0e9f;   ///< a height to pass, and the ticks from `overFrom` until the feet are over it (-1: not yet)
        uint32_t overFrom = 0;
        int overTicks = -1;
        uint8_t lastButtons = 0;
        bool initialized = false;
    };

    /// Meteor Leap's aim at `target`: sim::LeapAimToward where the arc reaches it, else the pitch whose arc comes down
    /// through the target's height farthest along (the most a player can do from too far back).
    glm::vec3 LeapAim(const glm::vec3& feet, const glm::vec3& target) {
        const glm::vec3 d = target - feet;
        const float dx = std::sqrt(d.x * d.x + d.z * d.z);
        const float v = static_cast<float>(sim::kLeapSpeedCmS) / 100.0f, g = 9.81f;
        if (v * v * v * v - g * (g * dx * dx + 2.0f * d.y * v * v) >= 0.0f) return sim::LeapAimToward(feet, glm::dvec3(target));
        float best = sim::kLeapMinPitchDegrees, far = -1.0f;
        for (float p = sim::kLeapMinPitchDegrees; p <= sim::kLeapMaxPitchDegrees; p += 0.5f) {
            const float a = p * 3.14159265f / 180.0f, vy = v * std::sin(a), disc = vy * vy - 2.0f * g * d.y;
            if (disc < 0.0f) continue;
            const float range = v * std::cos(a) * (vy + std::sqrt(disc)) / g;
            if (range > far) {
                far = range;
                best = a;
            }
        }
        return glm::vec3(d.x / dx * std::cos(best), std::sin(best), d.z / dx * std::cos(best));
    }

    /// The tick of the slabs' cycle (every set starts its cycle at tick 0 + n * kTowerSlabPeriod).
    int CycleTick(const TowerYard& yard) { return static_cast<int>(yard.simulation.Tick() % voxel::kTowerSlabPeriod); }

    /// Runs one step of a section from where the feet are: its cast, then onto its `onto`. `next` is the step after it
    /// (null for the last): a Dash followed by a Dash chains at once, the feet still in the air. `wait`: an Updraft's
    /// hover that many ticks before the walk off; the sliding slabs' cycle tick to start walking at. False (with `why`) if
    /// the feet never stand on `onto`.
    bool RunStep(TowerYard& yard, const voxel::TowerStep& step, const voxel::TowerStep* next, int& t, int limit, std::string& why, int wait) {
        const auto on = [&](float reach) {
            const glm::vec3 d = step.onto - yard.state.position;
            return yard.state.OnGround() && std::abs(d.y) < 0.15f && d.x * d.x + d.z * d.z < reach * reach;
        };
        const auto walkOnto = [&](bool jump) {
            for (; t < limit && !on(0.6f); ++t) yard.Tick(yard.WalkTo(step.onto, jump && yard.state.position.y < step.onto.y - 0.15f));
        };
        switch (step.move) {
        case voxel::TowerMove::Updraft: {
            const sim::CastSpellResult r = yard.Cast(sim::kUpdraft, glm::dvec3(step.aim));
            if (r.refusal != sim::SpellRefusal::None) {
                why = std::string("Updraft refused: ") + sim::ToString(r.refusal);
                return false;
            }
            // Ride the Lift; once the feet are over the floor to step onto (and `wait` ticks after), walk off onto it.
            int over = 0;
            for (; t < limit && !on(1.2f); ++t) {
                if (yard.state.position.y > step.onto.y + 0.3f) ++over;
                yard.Tick(over > wait ? yard.WalkTo(step.onto, false) : sim::PlayerInput{});
            }
            break;
        }
        case voxel::TowerMove::Dash:
        case voxel::TowerMove::MeteorLeap: {
            const bool chain = next != nullptr && next->move == voxel::TowerMove::Dash && step.move == voxel::TowerMove::Dash;
            // The Spell button down on this tick only: one released tick first, so the press is an edge.
            yard.Tick(sim::PlayerInput{});
            ++t;
            sim::PlayerInput in;
            in.buttons = sim::PlayerButton_Spell;
            in.spell = step.move == voxel::TowerMove::Dash ? sim::kDash : sim::kMeteorLeap;
            const glm::vec3 eye = yard.state.position + glm::vec3(0.0f, kEye, 0.0f);
            const glm::vec3 aim = step.move == voxel::TowerMove::Dash ? glm::normalize(step.aim - eye) : LeapAim(yard.state.position, step.aim);
            sim::AimAngles(aim, in.yaw, in.pitch);
            const sim::PlayerStepResult r = yard.Tick(in);
            ++t;
            if (!r.spellMove) {
                why = std::string(voxel::TowerMoveSpell(step.move)) + ": the spell edge started no move";
                return false;
            }
            sim::PlayerInput held = in;
            held.buttons = sim::PlayerButton_Spell;   // held: no new edge
            const auto done = [&](int i) {
                if (i <= 2) return false;
                if (chain) return yard.state.dashLeft == 0;   // the next dash goes at once, in the air or on the slab
                return yard.state.OnGround() && yard.state.dashLeft == 0 && (yard.state.status & sim::PlayerStatus_Leaping) == 0;
            };
            for (int i = 0; i < 240 && t < limit && !done(i); ++i, ++t) yard.Tick(held);
            if (chain) return true;
            for (int i = 0; i < 20 && t < limit && !on(0.6f); ++i, ++t) yard.Tick(sim::PlayerInput{});
            // Landed short of `onto` on its floor: walk the rest (never off the floor below: the height says so).
            if (std::abs(yard.state.position.y - step.onto.y) > 0.15f) break;
            walkOnto(false);
            break;
        }
        case voxel::TowerMove::SpireStairs: {
            const sim::CastSpellResult r = yard.Cast(sim::kRisingSpire, glm::dvec3(step.aim));
            if (r.refusal != sim::SpellRefusal::None || r.stats.riseShape != static_cast<uint8_t>(sim::RiseKind::Stairs)) {
                why = std::string("Rising Spire made no stairs: ") + sim::ToString(r.refusal) + " shape " + std::to_string(r.stats.riseShape);
                return false;
            }
            for (int i = 0; i < 90 && t < limit; ++i, ++t) yard.Tick(sim::PlayerInput{});
            walkOnto(true);
            break;
        }
        case voxel::TowerMove::SpireBridge: {
            sim::SpellGesture g;
            g.kind = sim::GestureKind::Rise;
            const glm::vec3 a = step.from, b = step.aim;
            const int pieces = static_cast<int>(std::ceil(glm::length(b - a) / 1.5f));
            for (int i = 0; i <= pieces; ++i) g.pointsQ.push_back(yard.Q(a + (b - a) * (static_cast<float>(i) / static_cast<float>(pieces))));
            const sim::CastSpellResult r = yard.Cast(sim::kRisingSpire, glm::dvec3(a), g);
            if (r.refusal != sim::SpellRefusal::None || r.stats.riseShape != static_cast<uint8_t>(sim::RiseKind::Bridge)) {
                why = std::string("Rising Spire made no bridge: ") + sim::ToString(r.refusal) + " shape " + std::to_string(r.stats.riseShape);
                return false;
            }
            for (int i = 0; i < 90 && t < limit; ++i, ++t) yard.Tick(sim::PlayerInput{});
            walkOnto(false);
            break;
        }
        case voxel::TowerMove::SlidingSlabs: {
            // Wait on the last step for the cycle's tick `wait`, then walk over the slabs and up the first step after them.
            for (int i = 0; i < 2 * voxel::kTowerSlabPeriod && t < limit && CycleTick(yard) != wait; ++i, ++t) yard.Tick(sim::PlayerInput{});
            walkOnto(true);
            break;
        }
        }
        if (!on(step.move == voxel::TowerMove::Updraft ? 1.2f : 0.6f)) {
            why = std::string(voxel::TowerMoveSpell(step.move)) + " stopped at (" + std::to_string(yard.state.position.x) + ", " +
                  std::to_string(yard.state.position.y) + ", " + std::to_string(yard.state.position.z) + ")";
            return false;
        }
        return true;
    }

    /// The default `wait` of a section's first step: the Updraft steps off at once; the sliding slabs are walked from the
    /// cycle tick 50 (every slab of either set is out by then or comes out under the feet in time).
    int DefaultWait(const voxel::SummitTowerStage& s) { return s.move == voxel::TowerMove::SlidingSlabs ? 50 : 0; }

    /// Runs section `k` from its first step's start, `back` metres behind it (away from that step's aim), `wait` for its
    /// first step (-1: DefaultWait). Returns the ticks to its goal, 0 if never.
    int PassStage(TowerYard& yard, size_t k, std::string& why, float back = 0.0f, int wait = -1) {
        const voxel::SummitTowerStage& stage = yard.course.stages[k];
        glm::vec3 from = stage.steps.front().from;
        if (back > 0.0f) {
            glm::vec3 d = stage.steps.front().aim - from;
            d.y = 0.0f;
            from -= glm::normalize(d) * back;
        }
        yard.Place(from);
        const int limit = 2000;
        int t = 0;
        for (size_t i = 0; i < stage.steps.size(); ++i)
            if (!RunStep(yard, stage.steps[i], i + 1 < stage.steps.size() ? &stage.steps[i + 1] : nullptr, t, limit, why,
                         i == 0 ? (wait < 0 ? DefaultWait(stage) : wait) : 0)) {
                why = "step " + std::to_string(i + 1) + ": " + why;
                return 0;
            }
        // From the last step's floor into the goal (a jump where it lies higher).
        const glm::vec3 goal = 0.5f * (stage.goal.min + stage.goal.max);
        const glm::vec3 g(goal.x, stage.goal.min.y + 0.3f, goal.z);
        for (; t < limit && !yard.Reached(k); ++t) yard.Tick(yard.WalkTo(g, yard.state.position.y < g.y - 0.15f));
        if (!yard.Reached(k)) {
            why = "short of the goal at (" + std::to_string(yard.state.position.x) + ", " + std::to_string(yard.state.position.y) + ", " +
                  std::to_string(yard.state.position.z) + ")";
            return 0;
        }
        return std::max(t, 1);
    }
}

// The course: nine sections in two turns of the stair, each one's start in its own zone and over the last one's floor
// (a Dash lands under its start, the double Dash 1.125 m under), the last one's goal on the top; the six slabs built by the door set.
TEST(SummitTower, TheCourseClimbsTheShaft) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    ASSERT_EQ(yard.course.stages.size(), 9u);
    ASSERT_EQ(yard.course.slabs.size(), 6u);
    for (size_t k = 0; k < yard.course.stages.size(); ++k) {
        const voxel::SummitTowerStage& s = yard.course.stages[k];
        ASSERT_FALSE(s.steps.empty());
        ASSERT_LE(s.steps.size(), voxel::kTowerStepsMax);
        EXPECT_EQ(yard.course.StageAt(s.steps.front().from), static_cast<int>(k)) << "section " << k + 1;
        if (k > 0) EXPECT_GT(s.steps.front().from.y, yard.course.stages[k - 1].floor - 1.25f) << "section " << k + 1;
        EXPECT_LE(s.goalFloor, yard.course.topFloor + 0.01f) << "section " << k + 1;
        EXPECT_EQ(s.trial, k >= 5) << "section " << k + 1;
    }
    EXPECT_NEAR(yard.course.stages.back().goalFloor, yard.course.topFloor, 0.01f);
    // The door set pushes only the next segment, kSlabLeadTicks ahead on a step every kDoorStepTicks: two slide starts
    // closer than that would skip one, and the slab would stay out or in for a whole cycle.
    for (const voxel::SummitTowerSlab& slab : yard.course.slabs) {
        EXPECT_GE(slab.outTicks, sim::kSlabLeadTicks + sim::kDoorStepTicks);
        EXPECT_GE(voxel::kTowerSlabPeriod - slab.outTicks, static_cast<int>(sim::kSlabLeadTicks + sim::kDoorStepTicks));
    }
    for (int i = 0; i < 40; ++i) yard.Tick(sim::PlayerInput{});
    for (size_t k = 0; k < yard.course.slabs.size(); ++k) EXPECT_NE(yard.Slab(k), nullptr) << "slab " << k;
}

// Each section from its start with its move (the guide's spell, or the slabs' timing) reaches its goal.
TEST(SummitTower, EveryStageIsPassedWithItsMove) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    for (size_t k = 0; k < yard.course.stages.size(); ++k) {
        const voxel::SummitTowerStage& s = yard.course.stages[k];
        std::string why;
        const int ticks = PassStage(yard, k, why);
        EXPECT_GT(ticks, 0) << "section " << k + 1 << " (" << voxel::TowerMoveSpell(s.move) << "): " << why;
        if (ticks > 0) std::printf("Tower: section %zu passed (%s x %zu, %d ticks)\n", k + 1, voxel::TowerMoveSpell(s.move), s.steps.size(), ticks);
    }
}

// Walking and running jumps alone never reach the goal of a section that asks for a spell.
TEST(SummitTower, NoStageIsPassedWithoutItsSpell) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    for (size_t k = 0; k < yard.course.stages.size(); ++k) {
        const voxel::SummitTowerStage& s = yard.course.stages[k];
        if (s.move == voxel::TowerMove::SlidingSlabs) continue;
        yard.Place(s.steps.front().from);
        const glm::vec3 goal = 0.5f * (s.goal.min + s.goal.max);
        bool reached = false;
        for (int t = 0; t < 600 && !reached; ++t) {
            yard.Tick(yard.WalkTo(goal, true, true));
            reached = yard.Reached(k);
        }
        EXPECT_FALSE(reached) << "section " << k + 1 << " (" << voxel::TowerMoveSpell(s.move) << ") passed with no spell";
    }
}

// The sliding slabs are a trap: walked onto as they slide back into the wall, the feet fall into the shaft.
TEST(SummitTower, TheSlabsDropALateWalker) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    for (size_t k = 0; k < yard.course.stages.size(); ++k) {
        const voxel::SummitTowerStage& s = yard.course.stages[k];
        if (s.move != voxel::TowerMove::SlidingSlabs) continue;
        const voxel::SummitTowerSlab& first = yard.course.slabs[k == 0 ? 0 : 3];
        std::string why;
        // The walk starts as the first slab begins to slide in: 8 ticks later the feet reach it.
        EXPECT_EQ(PassStage(yard, k, why, 0.0f, first.phaseTicks + first.outTicks - 8), 0) << "section " << k + 1;
        // Fallen to the shaft's floor, the walk climbs the bottom steps again; never back to the slabs' height.
        EXPECT_LT(yard.state.position.y, s.floor - 0.5f) << "section " << k + 1 << ": the feet stayed on the stair";
    }
}

// The slabs follow their cycle: out (maxPos) from the start of their slide out plus its 45 ticks until they slide in,
// in (minPos) from 20 ticks after that until the next cycle; each segment is given at least kMechanismLeadMax ticks
// ahead of its start (a client has it before it starts). The tower has more doors than one step builds: all are built first.
TEST(SummitTower, TheSlabsSlideOnTheirCycle) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.Place(yard.course.stages[0].steps.front().from);
    yard.BuildAll();
    int checked = 0;
    for (int i = 0; i < 2 * voxel::kTowerSlabPeriod; ++i) {
        yard.Tick(sim::PlayerInput{});
        const uint32_t tick = yard.simulation.Tick();
        for (size_t k = 0; k < yard.course.slabs.size(); ++k) {
            const voxel::SummitTowerSlab& slab = yard.course.slabs[k];
            const scene::Mechanism* m = yard.Slab(k);
            ASSERT_NE(m, nullptr) << "slab " << k;
            const int c = static_cast<int>((tick + voxel::kTowerSlabPeriod - slab.phaseTicks) % voxel::kTowerSlabPeriod);
            if (c >= voxel::kTowerSlabSlideOut && c < slab.outTicks) {
                EXPECT_EQ(sim::PositionAt(*m, tick), m->desc.maxPos) << "slab " << k << " at cycle tick " << c;
                ++checked;
            } else if (c >= slab.outTicks + voxel::kTowerSlabSlideIn) {
                EXPECT_EQ(sim::PositionAt(*m, tick), m->desc.minPos) << "slab " << k << " at cycle tick " << c;
                ++checked;
            }
        }
    }
    EXPECT_GT(checked, 2000);
    EXPECT_GE(yard.moves, 20);
    EXPECT_GE(yard.leadMin, static_cast<int64_t>(sim::kMechanismLeadMax));
}

// A fall into the shaft, from any section with a jump's height in, lands inside the tower and hurts at most
// fightRules.fallMaxDamage: never a kill from full health. From the first two sections it does not hurt at all (under the
// 8 m of fall damage, fight.md; sim::FightRules::fallSafeCmS).
TEST(SummitTower, FallsHurtButNeverKill) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::World& world = yard.simulation.World();
    const sim::FightRules rules;
    const sim::FighterState fresh;
    const float jump = yard.ctx.tuning.jumpSpeed * yard.ctx.tuning.jumpSpeed / (2.0f * 9.81f);   // 1.08 m
    int worst = 0;
    for (size_t k = 0; k < yard.course.stages.size(); ++k) {
        const voxel::SummitTowerStage& s = yard.course.stages[k];
        for (const voxel::TowerStep& step : s.steps) {
            // Over the gap: halfway from where the move starts to where it ends.
            const glm::vec3 p = 0.5f * (step.from + step.onto);
            const glm::ivec3 v(static_cast<int>(std::floor(p.x / kVoxel)), static_cast<int>(std::floor(std::max(step.from.y, step.onto.y) / kVoxel)),
                               static_cast<int>(std::floor(p.z / kVoxel)));
            int y = v.y;
            while (y > v.y - 400 && world.GetVoxel({v.x, y, v.z}) == 0) --y;
            ASSERT_GT(y, static_cast<int>(std::floor(kGround / kVoxel)) - 4) << "section " << k + 1 << ": a fall lands outside the tower";
            const float drop = std::max(step.from.y, step.onto.y) + jump - static_cast<float>(y + 1) * kVoxel;
            const int damage = sim::FallDamage(rules, -std::sqrt(2.0f * 9.81f * std::max(drop, 0.0f)));
            worst = std::max(worst, damage);
            EXPECT_LE(damage, rules.fallMaxDamage) << "section " << k + 1;
            EXPECT_LT(damage, fresh.health) << "section " << k + 1;
            if (k < 2) EXPECT_EQ(damage, 0) << "section " << k + 1 << ": a fall of " << drop << " m";
            std::printf("Tower: section %zu, a fall of %.2f m, %d damage\n", k + 1, drop, damage);
        }
    }
    EXPECT_GT(worst, 0) << "a fall from the second turn hurts";
}

// The knobs of puzzles.md "The Ascent: the summit tower as a quest of the right spells" (how the parkour gets harder),
// measured on the second turn: a Dash or Meteor Leap section still passes from a start moved back, in steps of 0.125 m, and its reach (the gap, the start's 0.35 m, the farthest move back)
// is 1.05-1.2 x the gap; the Updraft's hover under the walkway leaves at least 0.5 s to step off; the sliding stair's
// window (the cycle ticks a walk can start at) is at least 0.5 s.
TEST(SummitTower, TrialMarginsHold) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    for (size_t k = 0; k < yard.course.stages.size(); ++k) {
        const voxel::SummitTowerStage& s = yard.course.stages[k];
        std::string why;
        switch (s.move) {
        case voxel::TowerMove::Dash:
        case voxel::TowerMove::MeteorLeap: {
            if (!s.trial) break;
            float passed = -1.0f;
            for (float back = 0.0f; back <= 0.3f * s.gap; back += 0.125f) {
                if (PassStage(yard, k, why, back) == 0) break;
                passed = back;
            }
            EXPECT_GE(passed, 0.0f) << "section " << k + 1 << ": " << why;
            if (passed < 0.0f) break;
            const float margin = (s.gap + 0.35f + passed) / s.gap;
            std::printf("Tower: section %zu (%s) reaches %.2f x its gap of %.2f m\n", k + 1, voxel::TowerMoveSpell(s.move), margin, s.gap);
            EXPECT_GE(margin, 1.05f) << "section " << k + 1;
            EXPECT_LE(margin, 1.2f) << "section " << k + 1;
            break;
        }
        case voxel::TowerMove::Updraft: {
            // The hover's window: the most ticks over the ledge a rider may wait and still step onto it.
            if (!s.trial) break;
            int window = -1;
            for (int wait = 0; wait <= 90; wait += 6) {
                if (PassStage(yard, k, why, 0.0f, wait) == 0) break;
                window = wait;
            }
            std::printf("Tower: section %zu (Updraft, trial) leaves %d ticks of hover to step off\n", k + 1, window);
            EXPECT_GE(window, 30) << "section " << k + 1 << ": " << why;
            EXPECT_LT(window, 90) << "section " << k + 1 << ": the hover never ends under the walkway";
            break;
        }
        case voxel::TowerMove::SlidingSlabs: {
            // Every 6th cycle tick: the longest run of starts that pass.
            int run = 0, best = 0, first = -1;
            for (int c = 0; c < voxel::kTowerSlabPeriod; c += 6) {
                if (PassStage(yard, k, why, 0.0f, c) > 0) {
                    if (run == 0 && best == 0) first = c;
                    run += 6;
                    best = std::max(best, run);
                } else {
                    run = 0;
                }
            }
            std::printf("Tower: section %zu (Sliding Stair%s) leaves a window of %d ticks from cycle tick %d\n", k + 1, s.trial ? ", trial" : "", best,
                        first);
            EXPECT_GE(best, 30) << "section " << k + 1;
            EXPECT_LT(best, voxel::kTowerSlabPeriod / 2) << "section " << k + 1 << ": the slabs are no trap";
            break;
        }
        default: break;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// [trap-1] The tower's traps (traps.md): three swinging blades over the plain flights after the sliding stairs, and two
// corners of crumbling blocks (after the first flight, after the bridge).
// ---------------------------------------------------------------------------------------------------------------------

namespace {
    std::vector<const sim::BuildingDoor*> TrapsOf(const TowerYard& yard, sim::TrapKind kind) {
        std::vector<const sim::BuildingDoor*> out;
        for (const sim::BuildingDoor& d : *yard.plan)
            if (d.trap == kind) out.push_back(&d);
        return out;
    }

    const scene::Mechanism* MechanismOf(TowerYard& yard, uint32_t key) {
        const auto it = yard.doors.Doors().find(key);
        return it == yard.doors.Doors().end() ? nullptr : yard.simulation.Scene().TryGet<scene::Mechanism>(it->second);
    }

    /// The hazard line's middle in metres (its height the floor under the swing's bottom).
    glm::vec3 HazardMiddle(const sim::BuildingDoor& blade) {
        return glm::vec3(blade.hazardA + blade.hazardB) * (0.5f * kVoxel / 16.0f);
    }

    /// The top of the solid voxels under (x, z), scanning down from `from` metres.
    float GroundAt(const TowerYard& yard, float x, float z, float from) {
        const voxel::World& w = yard.simulation.World();
        const int vx = static_cast<int>(std::floor(x / kVoxel)), vz = static_cast<int>(std::floor(z / kVoxel));
        int y = static_cast<int>(std::floor(from / kVoxel));
        while (y > 0 && w.GetVoxel({vx, y, vz}) == 0) --y;
        return static_cast<float>(y + 1) * kVoxel;
    }

    /// A walk up a blade's flight from `start` to `end` that starts on the cycle tick `c` of the first blade: true when
    /// it reaches `end` on the stair and no blade struck it.
    bool CrossBlades(TowerYard& yard, const sim::BuildingDoor& first, const glm::vec3& start, const glm::vec3& end, int c) {
        yard.Place(start);
        const int period = first.periodTicks;
        for (int i = 0; i < 2 * period && static_cast<int>((yard.simulation.Tick() + period - first.phaseTicks) % period) != c; ++i)
            yard.Tick(sim::PlayerInput{});
        const int hits = yard.trapHits;
        for (int t = 0; t < 400; ++t) {
            const glm::vec3 d = end - yard.state.position;
            if (d.x * d.x + d.z * d.z < 0.3f * 0.3f && std::abs(d.y) < 0.4f) return yard.trapHits == hits;
            yard.Tick(yard.WalkTo(end, false));
            if (yard.state.position.y < start.y - 2.0f) return false;   // off the stair
        }
        return false;
    }
}

// The blades: three, built by the door set, each at the bottom of its swing (p 0) exactly on its BladeBottomTick and at
// an end (+-swing) where a swing starts; every segment given at least kMechanismLeadMax ahead, every zone kTrapZoneLeadTicks.
TEST(Traps, TheTowerBladesSwingOnTheirCycle) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.BuildAll();
    ASSERT_EQ(yard.course.traps.blades.size(), 3u);
    ASSERT_EQ(yard.course.traps.crumbles.size(), 8u);
    const std::vector<const sim::BuildingDoor*> blades = TrapsOf(yard, sim::TrapKind::Blade);
    ASSERT_EQ(blades.size(), 3u);
    EXPECT_EQ(TrapsOf(yard, sim::TrapKind::Crumble).size(), 8u);
    for (const sim::BuildingDoor* b : blades) {
        EXPECT_GE(b->outTicks, sim::kSlabLeadTicks + sim::kDoorStepTicks) << "the door set pushes one segment a step";
        EXPECT_EQ(b->periodTicks % 4, 0);
    }
    yard.Place(yard.course.stages[0].steps.front().from);
    int bottoms = 0, ends = 0;
    for (int i = 0; i < 600; ++i) {
        yard.Tick(sim::PlayerInput{});
        const uint32_t tick = yard.simulation.Tick();
        for (const sim::BuildingDoor* b : blades) {
            const scene::Mechanism* m = MechanismOf(yard, b->key);
            ASSERT_NE(m, nullptr) << "blade " << b->key - sim::kTrapKeyBase;
            if (tick < 240) continue;   // a blade built mid-swing waits at the swing's end for the next one
            if (sim::BladeSwingAt(*b, tick) >= 0) {
                EXPECT_EQ(sim::PositionAt(*m, tick), 0) << "blade " << b->key - sim::kTrapKeyBase << " at tick " << tick;
                ++bottoms;
            }
            if (tick >= b->phaseTicks && (tick - b->phaseTicks) % b->outTicks == 0) {
                EXPECT_EQ(std::abs(sim::PositionAt(*m, tick)), m->desc.maxPos) << "blade " << b->key - sim::kTrapKeyBase;
                ++ends;
            }
        }
    }
    std::printf("Trap: the tower's trap step (3 blades) took %.2f us a tick on average, at most %.2f us\n",
                yard.trapStepSeconds * 1.0e6 / std::max(yard.trapSteps, 1), yard.trapStepMax * 1.0e6);
    EXPECT_GE(bottoms, 10);
    EXPECT_GE(ends, 10);
    EXPECT_GE(yard.leadMin, static_cast<int64_t>(sim::kMechanismLeadMax));
    EXPECT_EQ(yard.zoneLeadMin, static_cast<int64_t>(sim::kTrapZoneLeadTicks));
}

// A player standing under a blade is struck once a swing: the Shove carries the feet off its line (the predicted push),
// the strike takes kBladeDamage; one strike, and a strike with the worst fall after it, never kills from full health.
TEST(Traps, ABladeStrikePushesAndNeverKills) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.BuildAll();
    const sim::FighterState fresh;
    const sim::FightRules rules;
    EXPECT_LT(sim::kBladeDamage + rules.fallMaxDamage, fresh.health);
    for (const sim::BuildingDoor* b : TrapsOf(yard, sim::TrapKind::Blade)) {
        // On the step under the line's middle (the higher one where the line lies on a step's edge).
        const glm::vec3 axis = glm::normalize(glm::vec3(yard.course.traps.blades[0].axis));
        const glm::vec3 at = HazardMiddle(*b) - axis * 0.1f;
        yard.Place(at);
        const int hits = yard.trapHits;
        glm::vec3 before = yard.state.position;
        int t = 0;
        for (; t < b->periodTicks && yard.trapHits == hits; ++t) {
            before = yard.state.position;
            yard.Tick(sim::PlayerInput{});
        }
        ASSERT_EQ(yard.trapHits, hits + 1) << "blade " << b->key - sim::kTrapKeyBase << " never struck the feet under it";
        for (int i = 0; i < 15; ++i) yard.Tick(sim::PlayerInput{});
        const glm::vec3 d = yard.state.position - before;
        const float moved = std::sqrt(d.x * d.x + d.z * d.z);
        std::printf("Trap: blade %u struck after %d ticks, the push carried the feet %.2f m\n", b->key - sim::kTrapKeyBase, t, moved);
        EXPECT_GT(moved, 0.75f) << "blade " << b->key - sim::kTrapKeyBase;
        EXPECT_EQ(yard.trapDamage % sim::kBladeDamage, 0);
    }
}

// The trial margins of the blades (puzzles.md "The Ascent: the summit tower as a quest of the right spells", the
// parkour's knobs: a timing window of 0.5 s or more, and a trap): a walk up the flight from 2 m before the first
// blade to past the last, started on every 6th cycle tick. The longest run of starts that pass untouched is at least
// 30 ticks, and some starts are struck.
TEST(Traps, TheBladesLeaveATimingWindow) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.BuildAll();
    const std::vector<const sim::BuildingDoor*> blades = TrapsOf(yard, sim::TrapKind::Blade);
    ASSERT_EQ(blades.size(), 3u);
    const glm::vec3 axis = glm::normalize(glm::vec3(yard.course.traps.blades[0].axis));   // +u: the walk goes -u, up
    // Turn 1: blade 0. Turn 2: blades 1 and 2 (the walk passes 1 first).
    const std::array<std::pair<size_t, size_t>, 2> groups = {{{0, 0}, {1, 2}}};
    for (const auto& [first, last] : groups) {
        const glm::vec3 a = HazardMiddle(*blades[first]) + axis * 2.1f;
        const glm::vec3 b = HazardMiddle(*blades[last]) - axis * 0.6f;
        const glm::vec3 start(a.x, GroundAt(yard, a.x, a.z, a.y + 1.0f), a.z);
        const glm::vec3 end(b.x, GroundAt(yard, b.x, b.z, b.y + 1.5f), b.z);
        const int period = blades[first]->periodTicks;
        int run = 0, best = 0, struck = 0;
        for (int c = 0; c < period; c += 6) {
            if (CrossBlades(yard, *blades[first], start, end, c)) {
                run += 6;
                best = std::max(best, run);
            } else {
                run = 0;
                ++struck;
            }
        }
        std::printf("Trap: blades %zu-%zu (period %d) leave a window of %d ticks; %d of %d starts fail\n", first, last, period, best, struck, period / 6);
        EXPECT_GE(best, 30) << "blades " << first << "-" << last;
        EXPECT_GT(struck, 0) << "blades " << first << "-" << last << ": no start was struck, they are no trap";
    }
}

// A player who stands on a crumbling block falls: it sags (the tell), then falls kCrumbleFallTicks later, and comes back
// to its place kCrumbleDownTicks after it landed; then it can fall again.
TEST(Traps, ACrumblingBlockDropsAStandingPlayerAndComesBack) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.BuildAll();
    yard.feetToDoors = true;
    const std::vector<const sim::BuildingDoor*> crumbles = TrapsOf(yard, sim::TrapKind::Crumble);
    ASSERT_EQ(crumbles.size(), 8u);
    const sim::BuildingDoor& c = *crumbles[0];
    const glm::vec3 top(0.5f * (c.topMin.x + c.topMax.x), c.topMax.y, 0.5f * (c.topMin.z + c.topMax.z));
    ASSERT_NE(MechanismOf(yard, c.key), nullptr);
    yard.Place(top);
    int fellAt = -1;
    for (int t = 0; t < 200 && fellAt < 0; ++t) {
        yard.Tick(sim::PlayerInput{});
        if (yard.state.position.y < top.y - 1.0f) fellAt = t + 20;
    }
    ASSERT_GE(fellAt, 0) << "the feet stayed on the block";
    std::printf("Trap: a crumbling block dropped the player %d ticks after it stood on it\n", fellAt);
    EXPECT_GE(fellAt, static_cast<int>(sim::kCrumbleLeadTicks + sim::kCrumbleSagTicks)) << "the tell comes first";
    EXPECT_GE(yard.crumbled, 1u);
    const scene::Mechanism* m = MechanismOf(yard, c.key);
    ASSERT_NE(m, nullptr);
    bool down = false, back = false;
    for (int t = 0; t < 500 && !back; ++t) {
        yard.Tick(sim::PlayerInput{});
        const int16_t p = sim::PositionAt(*m, yard.simulation.Tick());
        down = down || p == m->desc.maxPos;
        back = down && p == m->desc.minPos;
    }
    EXPECT_TRUE(down);
    EXPECT_TRUE(back) << "the block rose back into its place";
}

// A walk across a corner of crumbling blocks at walking speed never falls: each block it steps on falls only after the
// feet are on the next one.
TEST(Traps, CrumblingBlocksCarryAWalker) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.BuildAll();
    yard.feetToDoors = true;
    const std::vector<const sim::BuildingDoor*> crumbles = TrapsOf(yard, sim::TrapKind::Crumble);
    ASSERT_EQ(crumbles.size(), 8u);
    // The first corner: from the flight's last step (past block 2, the u side) to the first step up the west wall (past
    // block 1, the v side).
    const sim::BuildingDoor& from = *crumbles[2];
    const sim::BuildingDoor& to = *crumbles[1];
    const float top = from.topMax.y;
    const glm::vec3 start(from.topMax.x + 0.3f, top, 0.5f * (from.topMin.z + from.topMax.z));
    const glm::vec3 a(0.5f * (to.topMin.x + to.topMax.x), 0.0f, to.topMax.z + 0.4f);
    const glm::vec3 end(a.x, GroundAt(yard, a.x, a.z, top + 1.0f), a.z);
    ASSERT_NEAR(end.y, top + 0.25f, 0.01f) << "the west wall's first step";
    yard.Place(start);
    float lowest = yard.state.position.y;
    bool reached = false;
    const uint32_t before = yard.crumbled;
    for (int t = 0; t < 300 && !reached; ++t) {
        yard.Tick(yard.WalkTo(end, false));
        lowest = std::min(lowest, yard.state.position.y);
        const glm::vec3 d = end - yard.state.position;
        reached = d.x * d.x + d.z * d.z < 0.3f * 0.3f && std::abs(d.y) < 0.2f;
    }
    EXPECT_TRUE(reached);
    EXPECT_GT(lowest, top - 0.3f) << "the walker fell through the corner";
    EXPECT_GE(yard.crumbled, before + 1) << "the blocks under the walk crumbled behind it";
}

// [tower-5] The arena's answers to a fire over the whole floor (summit-tower.md "The charged attack"): every island is
// reached from the floor by 3 spells, the next one by a jump or a Dash, and the mana of a whole answer fits in the pool.
TEST(SummitTower, TheArenasIslandsAreReachedByMoves) {
    TowerYard yard(16);
    ASSERT_TRUE(yard.initialized);
    const voxel::TowerArena& arena = yard.course.arena;
    ASSERT_EQ(arena.islands.size(), 7u);
    const float F = arena.floor, I = arena.islands[0].max.y;
    const auto at = [&](float x, float y, float h) { return glm::vec3(arena.centre.x + x, h, arena.centre.z + y); };
    const auto run = [&](const char* name, const voxel::TowerStep& step) {
        std::string why;
        int t = 0;
        yard.Place(step.from);
        yard.overHeight = F + 2.0f;
        yard.overFrom = yard.simulation.Tick();
        yard.overTicks = -1;
        const bool ok = std::abs(yard.state.position.y - step.from.y) < 0.15f && RunStep(yard, step, nullptr, t, 600, why, 0);
        std::cout << "Arena: " << name << (ok ? " lands in " : " FAILS after ") << static_cast<float>(t) / 60.0f << " s, 2 m up after " << static_cast<float>(yard.overTicks) / 60.0f << " s " << why << "\n";
        EXPECT_TRUE(ok) << name << ": " << why;
        return ok;
    };
    // From the floor onto an island.
    run("Updraft, corner", {voxel::TowerMove::Updraft, at(8.75f, 10.5f, F), at(8.75f, 10.5f, F), at(11.0f, 10.5f, I)});
    run("Updraft, side", {voxel::TowerMove::Updraft, at(0.0f, 12.25f, F), at(0.0f, 12.25f, F), at(0.0f, 14.5f, I)});
    run("Updraft, gatehouse", {voxel::TowerMove::Updraft, at(-10.75f, 0.0f, F), at(-10.75f, 0.0f, F), at(-13.0f, 0.0f, I)});
    run("Meteor Leap, corner", {voxel::TowerMove::MeteorLeap, at(2.5f, 10.5f, F), at(11.25f, 10.5f, I), at(11.5f, 10.5f, I)});
    run("Meteor Leap, side", {voxel::TowerMove::MeteorLeap, at(0.0f, 5.5f, F), at(0.0f, 14.75f, I), at(0.0f, 15.0f, I)});
    run("Rising Spire stairs, corner", {voxel::TowerMove::SpireStairs, at(5.0f, 10.5f, F), at(10.0f, 10.5f, F + 1.62f), at(11.25f, 10.5f, I)});
    run("Rising Spire stairs, side", {voxel::TowerMove::SpireStairs, at(0.0f, 8.5f, F), at(0.0f, 13.5f, F + 1.62f), at(0.0f, 14.75f, I)});
    // From one island to the next.
    run("Dash, side to corner", {voxel::TowerMove::Dash, at(2.6f, 14.25f, I), at(11.0f, 12.0f, I + 3.5f), at(11.0f, 11.75f, I)});
    run("Dash, corner to side", {voxel::TowerMove::Dash, at(10.4f, 12.0f, I), at(2.0f, 14.25f, I + 3.5f), at(2.0f, 14.25f, I)});
    run("Rising Spire bridge, side to corner", {voxel::TowerMove::SpireBridge, at(2.6f, 14.0f, I), at(10.25f, 12.0f, I), at(11.25f, 11.5f, I)});
    // A running jump over the edge at `edge` metres along the way.
    const auto jump = [&](const char* name, const glm::vec3& from, const glm::vec3& to, float edge) {
        yard.Place(from);
        const glm::vec3 d = to - from;
        bool jumped = false;
        int t = 0;
        for (; t < 240; ++t) {
            const glm::vec3 p = yard.state.position - from;
            const bool press = !jumped && std::sqrt(p.x * p.x + p.z * p.z) >= edge;
            jumped = jumped || press;
            yard.Tick(yard.WalkTo(to + 2.0f * glm::normalize(glm::vec3(d.x, 0.0f, d.z)), press, true));
            if (jumped && yard.state.OnGround() && !press) break;
        }
        const bool ok = std::abs(yard.state.position.y - to.y) < 0.15f;
        std::cout << "Arena: " << name << (ok ? " lands" : " FAILS") << " at (" << yard.state.position.x - arena.centre.x << ", " << yard.state.position.z - arena.centre.z
                  << ", " << yard.state.position.y - F << ")\n";
        EXPECT_TRUE(ok) << name;
    };
    jump("running jump, corner to perch", at(14.0f - 1.9f, -11.0f, I), at(15.25f, -3.0f, arena.perch.y), 2.15f);
    jump("running jump, corner to gatehouse", at(-12.75f, -12.0f, I), at(-12.75f, -1.5f, arena.islands[6].max.y), 3.25f);

    // A step over a cling place's sill is caught 4.25 m lower, walking and running; the ledge's stair leads back up.
    const float L = arena.ledgeFloor;
    for (const bool fast : {false, true}) {
        yard.Place(at(7.5f, 18.5f, F));
        for (int t = 0; t < 180; ++t) yard.Tick(yard.WalkTo(at(7.5f, 40.0f, F), false, fast));
        std::cout << "Arena: off the sill " << (fast ? "running" : "walking") << ": " << F - yard.state.position.y << " m lower\n";
        EXPECT_NEAR(yard.state.position.y, L, 0.15f);
    }
    for (const float s : {1.0f, -1.0f}) {
        yard.Place(at(s * 5.25f, s * 22.5f, L));
        for (int t = 0; t < 400 && yard.state.position.y < F - 0.1f; ++t) yard.Tick(yard.WalkTo(at(s * -5.0f, s * 22.5f, F), false));
        for (int t = 0; t < 200; ++t) yard.Tick(yard.WalkTo(at(s * -5.0f, s * 18.5f, F), false));
        EXPECT_NEAR(yard.state.position.y, F, 0.15f);
        EXPECT_LT(std::abs(yard.state.position.z - arena.centre.z), 19.5f);
    }

    // The mana of an answer: onto an island and on to the next one.
    const auto mana = [&](sim::SpellId s) { return static_cast<double>(yard.table.spells[s].manaCost) / 60.0; };
    std::cout << "Arena: mana: Updraft " << mana(sim::kUpdraft) << ", Dash " << mana(sim::kDash) << ", Meteor Leap " << mana(sim::kMeteorLeap) << "\n";
    EXPECT_LE(mana(sim::kMeteorLeap) + 2.0 * mana(sim::kDash), static_cast<double>(yard.table.manaPool) / 60.0);
}

// [tower-5] The way onto the arena: from where the party gathers, by walking alone, through the portal, up the last stair
// and out of the gatehouse onto the floor; the drums beside a corner island are a way up by jumps.
TEST(SummitTower, TheLastStairLeadsToTheArena) {
    TowerYard yard(16);
    ASSERT_TRUE(yard.initialized);
    const voxel::TowerArena& arena = yard.course.arena;
    const float F = arena.floor, G = yard.course.topFloor;
    const auto at = [&](float x, float y, float h) { return glm::vec3(arena.centre.x + x, h, arena.centre.z + y); };
    const auto walk = [&](const glm::vec3& to, bool jump) {
        for (int t = 0; t < 900; ++t) {
            const glm::vec3 d = to - yard.state.position;
            if (d.x * d.x + d.z * d.z < 0.25f * 0.25f && std::abs(d.y) < 0.3f) return true;
            yard.Tick(yard.WalkTo(to, jump && yard.state.position.y < to.y - 0.15f));
        }
        return false;
    };
    yard.Place(arena.gather);
    ASSERT_NEAR(yard.state.position.y, G, 0.1f);
    const glm::vec3 portal = 0.5f * (arena.portal.min + arena.portal.max);
    EXPECT_TRUE(walk(at(-8.5f, -3.2f, G), false)) << "along the gallery";
    EXPECT_TRUE(walk(at(-5.75f, -2.6f, G), false)) << "onto the landing";
    EXPECT_TRUE(walk(glm::vec3(portal.x + 1.0f, G, portal.z), false)) << "before the portal, at (" << yard.state.position.x << ", " << yard.state.position.y << ", " << yard.state.position.z << ")";
    EXPECT_TRUE(walk(arena.entrance, false)) << "up the last stair, at (" << yard.state.position.x << ", " << yard.state.position.y << ", " << yard.state.position.z << ")";
    EXPECT_TRUE(walk(at(-20.0f, 4.5f, F), false)) << "out of the gatehouse";
    EXPECT_TRUE(walk(at(-19.5f, 6.5f, F), false) && walk(at(-12.0f, 6.5f, F), false)) << "round the fire bowl";
    EXPECT_TRUE(walk(at(-8.0f, 3.0f, F), false)) << "onto the landing floor";
    for (const glm::vec2 s : {glm::vec2(1.0f, 1.0f), glm::vec2(-1.0f, 1.0f), glm::vec2(1.0f, -1.0f), glm::vec2(-1.0f, -1.0f)}) {
        const auto drum = [&](float k, float h) { return at(s.x * 14.75f, s.y * (11.5f - k), h); };
        yard.Place(at(s.x * 16.5f, s.y * 11.5f, F));
        EXPECT_TRUE(walk(drum(0.0f, F + 0.875f), true) && walk(drum(1.0f, F + 1.75f), true) && walk(drum(2.0f, F + 2.625f), true) &&
                    walk(at(s.x * 12.0f, s.y * 9.1f, F + 3.5f), true))
            << "the drums at (" << s.x << ", " << s.y << "), stopped at (" << yard.state.position.x << ", " << yard.state.position.y - F << ", " << yard.state.position.z << ")";
    }
}

// [tower-5] With a seal in the portal nothing leads from the shaft or the gallery to the arena or the ledges, and no
// spell opens a way: a box of a player's width on the voxel grid (5 voxels for 0.6 m) and 1.75 m high (a player is 1.8 m)
// that may fly anywhere stays inside, with only the bedrock left standing. Without the seal the same box gets out.
TEST(SummitTower, TheSealIsTheOnlyWayUpFromInside) {
    TowerYard yard(16);
    ASSERT_TRUE(yard.initialized);
    const voxel::TowerArena& arena = yard.course.arena;
    const voxel::World& world = yard.simulation.World();
    const uint8_t bedrock = yard.simulation.WorldMaterialIds().bedrock;
    const auto V = [](float m) { return static_cast<int>(std::floor(m / kVoxel + 0.5f)); };
    // The keep and a rim of 2 m round it, from over the tower's door to 1 m over the arena's floor.
    const glm::ivec3 lo(V(arena.centre.x - 24.0f), V(kGround + 4.0f), V(arena.centre.z - 24.0f));
    const glm::ivec3 size(48 * 8, V(arena.floor + 3.0f) - lo.y, 48 * 8);
    const auto index = [&](int x, int y, int z) { return (static_cast<size_t>(y) * static_cast<size_t>(size.z) + static_cast<size_t>(z)) * static_cast<size_t>(size.x) + static_cast<size_t>(x); };
    const size_t total = static_cast<size_t>(size.x) * static_cast<size_t>(size.y) * static_cast<size_t>(size.z);
    constexpr int kWide = 5, kTall = 14;
    for (const bool sealed : {true, false}) {
        std::vector<uint8_t> blocked(total, 0);
        for (int y = 0; y < size.y; ++y)
            for (int z = 0; z < size.z; ++z)
                for (int x = 0; x < size.x; ++x) blocked[index(x, y, z)] = world.GetVoxel(lo + glm::ivec3(x, y, z)) == bedrock ? 1 : 0;
        if (sealed) {
            const voxel::TowerBox& p = arena.portal;
            for (int y = V(p.min.y); y < V(p.max.y); ++y)
                for (int z = V(p.min.z); z < V(p.max.z); ++z)
                    for (int x = V(p.min.x); x < V(p.max.x); ++x) blocked[index(x - lo.x, y - lo.y, z - lo.z)] = 1;
        }
        // Where the box's lowest corner may be: no blocked voxel in kWide x kTall x kWide from it.
        const auto grow = [&](int axis, int n) {
            const size_t step = axis == 0 ? 1 : axis == 1 ? static_cast<size_t>(size.x) * static_cast<size_t>(size.z) : static_cast<size_t>(size.x);
            for (int y = 0; y < size.y; ++y)
                for (int z = 0; z < size.z; ++z)
                    for (int x = 0; x < size.x; ++x) {
                        const int c = axis == 0 ? x : axis == 1 ? y : z;
                        if (c + n > size[axis]) {
                            blocked[index(x, y, z)] = 1;
                            continue;
                        }
                        for (int k = 1; k < n && !blocked[index(x, y, z)]; ++k) blocked[index(x, y, z)] = blocked[index(x, y, z) + static_cast<size_t>(k) * step];
                    }
        };
        grow(0, kWide);
        grow(1, kTall);
        grow(2, kWide);
        const glm::ivec3 from = glm::ivec3(V(arena.gather.x), V(arena.gather.y) + 1, V(arena.gather.z)) - lo;
        ASSERT_EQ(blocked[index(from.x, from.y, from.z)], 0);
        std::vector<glm::ivec3> open{from};
        blocked[index(from.x, from.y, from.z)] = 1;
        const int floorRow = V(arena.floor) - lo.y, keep = 12 * 8, middle = 24 * 8;
        glm::ivec3 out(-1);
        bool shaft = false;
        size_t seen = 0;
        while (!open.empty() && out.x < 0) {
            const glm::ivec3 p = open.back();
            open.pop_back();
            ++seen;
            shaft = shaft || p.y < V(yard.course.topFloor) - lo.y - 80;
            const int cx = p.x + kWide / 2 - middle, cz = p.z + kWide / 2 - middle;
            if (p.y >= floorRow || (sealed && (std::abs(cx) > keep + 8 || std::abs(cz) > keep + 8))) {
                out = p;
                break;
            }
            for (const glm::ivec3 d : {glm::ivec3(1, 0, 0), glm::ivec3(-1, 0, 0), glm::ivec3(0, 1, 0), glm::ivec3(0, -1, 0), glm::ivec3(0, 0, 1), glm::ivec3(0, 0, -1)}) {
                const glm::ivec3 q = p + d;
                if (q.x < 0 || q.y < 0 || q.z < 0 || q.x >= size.x || q.y >= size.y || q.z >= size.z || blocked[index(q.x, q.y, q.z)]) continue;
                blocked[index(q.x, q.y, q.z)] = 1;
                open.push_back(q);
            }
        }
        std::cout << "Arena: " << (sealed ? "sealed" : "open") << ": " << seen << " places, shaft " << shaft << "\n";
        if (sealed) {
            EXPECT_TRUE(shaft) << "the box reaches the shaft under the gallery";
            EXPECT_LT(out.x, 0) << "a way out at (" << (static_cast<float>(out.x - middle) * kVoxel) << ", " << (static_cast<float>(out.z - middle) * kVoxel) << "), "
                                << static_cast<float>(out.y - floorRow) * kVoxel << " m over the arena's floor";
        } else {
            EXPECT_GE(out.x, 0) << "the open portal is a way";
        }
    }
    // The seal's pocket is solid, stone that a seal's slot can be cut from, in a shell of bedrock on its sides and bottom.
    const voxel::TowerBox& k = arena.pocket;
    for (int y = V(k.min.y) - 1; y < V(k.max.y) - 4; ++y)
        for (int z = V(k.min.z) - 1; z <= V(k.max.z); ++z)
            for (int x = V(k.min.x) - 1; x <= V(k.max.x); ++x) {
                const bool inside = y >= V(k.min.y) && z >= V(k.min.z) && z < V(k.max.z) && x >= V(k.min.x) && x < V(k.max.x);
                const uint8_t id = world.GetVoxel({x, y, z});
                ASSERT_TRUE(inside ? id != 0 && id != bedrock : id == bedrock) << "pocket voxel " << x << " " << y << " " << z;
            }
}

// [tower-5] The dragon's landing box is empty, and what its claws hold is bedrock.
TEST(SummitTower, TheDragonsPlacesAreClear) {
    TowerYard yard(16);
    ASSERT_TRUE(yard.initialized);
    const voxel::TowerArena& arena = yard.course.arena;
    const voxel::World& world = yard.simulation.World();
    const uint8_t bedrock = yard.simulation.WorldMaterialIds().bedrock;
    const auto voxel = [&](float x, float h, float z) {
        return glm::ivec3(static_cast<int>(std::floor(x / kVoxel)), static_cast<int>(std::floor(h / kVoxel)), static_cast<int>(std::floor(z / kVoxel)));
    };
    int standing = 0, floorHoles = 0;
    const float e = 0.5f * kVoxel;
    for (float x = -arena.clear + e; x < arena.clear; x += kVoxel)
        for (float z = -arena.clear + e; z < arena.clear; z += kVoxel) {
            const float r2 = x * x + z * z;
            if (r2 > arena.clear * arena.clear) continue;
            for (float h = e; h < 12.0f; h += kVoxel) standing += world.GetVoxel(voxel(arena.centre.x + x, arena.floor + h, arena.centre.z + z)) != 0 ? 1 : 0;
            if (r2 < 3.5f * 3.5f) continue;   // the barred eye
            floorHoles += world.GetVoxel(voxel(arena.centre.x + x, arena.floor - 0.25f - e, arena.centre.z + z)) == 0 ? 1 : 0;
        }
    EXPECT_EQ(standing, 0) << "voxels in the landing box";
    EXPECT_EQ(floorHoles, 0);
    ASSERT_EQ(arena.clings.size(), 4u);
    for (const glm::vec3& c : arena.clings)
        for (float x = -2.9f; x < 3.0f; x += kVoxel) {
            // The sill follows the rim: bedrock somewhere in the 3 m inside the claws' line.
            const float in = c.z > arena.centre.z ? -1.0f : 1.0f;
            bool held = false;
            for (float d = e; d < 3.0f && !held; d += kVoxel) held = world.GetVoxel(voxel(c.x + x, c.y - e, c.z + in * d)) == bedrock;
            EXPECT_TRUE(held) << "the sill at " << x;
            for (float h = e; h < 8.0f; h += kVoxel) EXPECT_EQ(world.GetVoxel(voxel(c.x + x, c.y + h, c.z)), 0) << "over the sill at " << x;
        }
}

// [tower-5] The arena holds its load after blasts: a storm of the strongest blasts on the floor, its underside, the
// struts, the sills and the horns takes the granite skins and the walls on the islands, and the plate stays whole. No
// piece larger than a skin comes loose.
TEST(SummitTower, TheArenaHoldsAfterBlasts) {
    TowerYard yard(16);
    ASSERT_TRUE(yard.initialized);
    const voxel::TowerArena& arena = yard.course.arena;
    voxel::World& world = yard.simulation.World();
    const uint8_t bedrock = yard.simulation.WorldMaterialIds().bedrock;
    const auto at = [&](float x, float y, float h) { return glm::dvec3(arena.centre.x + x, arena.floor + h, arena.centre.z + y); };
    std::vector<glm::dvec3> hits;
    for (int k = 0; k < 24; ++k) {
        const float a = 0.2618f * static_cast<float>(k), r = 5.0f + 5.0f * static_cast<float>(k % 4);
        hits.push_back(at(r * std::cos(a), r * std::sin(a), 0.0f));
        hits.push_back(at(r * std::cos(a), r * std::sin(a), -1.5f));
    }
    for (const glm::vec3& c : arena.clings) {
        hits.push_back(glm::dvec3(c));
        hits.push_back(glm::dvec3(c) + glm::dvec3(0.0, -1.5, 0.0));
    }
    for (const float sx : {-1.0f, 1.0f})
        for (const float sy : {-1.0f, 1.0f}) {
            hits.push_back(at(sx * 15.0f, sy * 13.5f, 1.0f));
            hits.push_back(at(sx * 12.0f, sy * 12.0f, -6.0f));
            hits.push_back(at(sx * 8.25f, sy * 16.0f, -5.0f));
        }
    for (const voxel::TowerBox& i : arena.islands) hits.push_back(0.5 * glm::dvec3(i.min + i.max) + glm::dvec3(0.0, 1.75, 0.0));
    uint64_t carved = 0, loose = 0;
    size_t largest = 0, parts = 0;
    double slowest = 0.0;
    for (const glm::dvec3& h : hits) {
        const auto start = std::chrono::steady_clock::now();
        const sim::BlastResult r = sim::Blast(yard.simulation, sim::BlastDesc{.center = h, .radius = 3.0f, .power = 10.0f});
        slowest = std::max(slowest, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
        EXPECT_TRUE(r.islandsSearched);
        for (size_t k = 0; k < r.ops.size(); ++k) {
            if (k == 0) {
                carved += r.ops[k].edits.size();
                continue;
            }
            loose += r.ops[k].edits.size();
            largest = std::max(largest, r.ops[k].edits.size());
            ++parts;
        }
    }
    std::cout << "Arena: " << hits.size() << " blasts of 3 m: " << carved << " voxels carved, " << loose << " came loose in " << parts << " parts, the largest "
              << largest << " (" << static_cast<double>(largest) * kVoxel * kVoxel * kVoxel << " m3); the slowest " << 1000.0 * slowest << " ms\n";
    EXPECT_GT(carved, 10000u);
    EXPECT_LT(static_cast<double>(largest) * kVoxel * kVoxel * kVoxel, 4.0);
    // The plate and the islands' cores are whole.
    int holes = 0;
    for (float x = -21.0f; x <= 21.0f; x += 0.25f)
        for (float y = -21.0f; y <= 21.0f; y += 0.25f) {
            const float r2 = x * x + y * y;
            if (r2 > 21.0f * 21.0f || r2 < 4.0f * 4.0f || (x < -12.0f && std::abs(y) < 2.0f)) continue;   // the eye, the stair's well
            const glm::dvec3 p = at(x, y, -0.5f);
            holes += world.GetVoxel(glm::ivec3(glm::floor(p / static_cast<double>(kVoxel)))) == bedrock ? 0 : 1;
        }
    EXPECT_EQ(holes, 0) << "places of the floor without its bedrock plate";
    for (size_t k = 0; k < arena.islands.size(); ++k) {
        const voxel::TowerBox& i = arena.islands[k];
        EXPECT_EQ(world.GetVoxel(glm::ivec3(glm::floor(glm::dvec3(0.5f * (i.min.x + i.max.x), i.max.y - 0.5f, 0.5f * (i.min.z + i.max.z)) / static_cast<double>(kVoxel)))), bedrock)
            << "island " << k;
    }
    // A player still stands on the floor and on an island.
    for (const glm::dvec3& p : {at(8.0f, 2.0f, 0.0f), at(0.0f, 15.0f, 3.5f)}) {
        yard.Place(glm::vec3(p));
        for (int t = 0; t < 60; ++t) yard.Tick(sim::PlayerInput{});
        EXPECT_NEAR(yard.state.position.y, p.y, 0.35f);
    }
}
