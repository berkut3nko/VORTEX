// The summit tower's course (engine/docs/design/summit-tower.md "Tests"): the tower stamped by the land stamper on flat
// ground, its sliding slabs built and driven by the door set (sim::DoorSet), and a player stepped by the movement rule
// (sim::StepPlayer) through the server's cast pipeline (sim::CastSpell, sim::RunScheduled) and the mechanisms' pose and
// step. Each section of the spiral stair is passed with its move, and none of the spells' with walking and jumping
// alone; a fall into the shaft hurts but never kills.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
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

    sim::SimulationConfig TowerConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 6144;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVoxel;
        config.world.windowSize = {10, 6, 10};
        config.world.fullHeight = true;   // the whole tower, ground to top, stays loaded
        config.physics.maxBodies = 1024;
        config.physics.maxBodyPairs = 2048;
        config.physics.maxContactConstraints = 2048;
        config.physics.threads = 1;
        return config;
    }

    /// The tower on flat ground at the origin (its front to +x), its sliding slabs, one player, the cast pipeline.
    struct TowerYard {
        TowerYard() : simulation(sim::ServerConfig(TowerConfig())) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            voxel::LandStructures structures;
            structures.sites.push_back(voxel::PlanSummitTower(ids, kVoxel, {0.0f, 0.0f}, 0, kGround, kGround - 1.5f));
            voxel::IndexLandStructures(structures, kVoxel);
            course = voxel::SummitTowerCourseOf(structures.sites[0]);
            initialized = simulation.Initialize(std::make_shared<TowerGround>(structures, ids));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(course.centre) + glm::dvec3(0.0, 16.0, 0.0));
            doors = sim::DoorSet(std::make_shared<const std::vector<sim::BuildingDoor>>(
                sim::PlanBuildingDoors(structures, kVoxel, simulation.WorldMaterialIds())));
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
                const sim::DoorStepResult r = doors.Step(simulation, focus);
                for (const sim::MechanismChange& c : r.moves) {
                    leadMin = std::min(leadMin, static_cast<int64_t>(c.segment.startTick) - static_cast<int64_t>(tick));
                    ++moves;
                }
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
            lastButtons = input.buttons;
            return r;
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
        sim::DoorSet doors;
        int64_t leadMin = 1 << 30;   ///< the fewest ticks a slab's segment was given ahead of its start
        int moves = 0;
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
// ahead of its start (a client has it before it starts).
TEST(SummitTower, TheSlabsSlideOnTheirCycle) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    yard.Place(yard.course.stages[0].steps.front().from);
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
