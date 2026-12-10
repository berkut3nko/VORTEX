// The summit tower's course (engine/docs/design/summit-tower.md "Tests"): the tower stamped by the land stamper on flat
// ground, and a player stepped by the movement rule (sim::StepPlayer) through the server's cast pipeline
// (sim::CastSpell, sim::RunScheduled). Each stage is passed with the spell the guide names, and none with walking and
// jumping alone; every opening and pit lies over a deck, so a fall lands inside the tower.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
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

    /// The tower on flat ground at the origin (its front to +x), one player, the cast pipeline.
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
            table = sim::BuildSpellTable(kVoxel);
            ctx.walls = sim::WindowWalls(simulation.World());
            state.position = course.stages[0].start;
            character = simulation.Physics().CreateCharacter(sim::PlayerCharacterDesc(state.position, ctx.tuning));
        }

        /// One tick in the server's order: the step, the casts' follow-ups, physics.
        sim::PlayerStepResult Tick(const sim::PlayerInput& input) {
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(course.centre)};
            simulation.UpdateStreaming(focus);
            simulation.Terrain().FlushBox(sim::PlayerReach(state.position, ctx.tuning));
            const sim::PlayerZones zones{&simulation.Zones(), &simulation.World(), simulation.Tick(), static_cast<uint8_t>(1u << 1)};
            sim::PlayerStepResult r = sim::StepPlayer(simulation.Physics(), simulation.Terrain(), character, state, input, ctx.tuning, sim::PlayArea{},
                                                      zones, simulation.FixedTimeStep());
            const std::vector<sim::SpellTarget> targets = {{1, 1, state.position}};
            sim::RunScheduled(simulation, table, ctx, simulation.Tick(), targets);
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

        /// The goal of stage `k`: the next stage's zone, or the top's for the last, with the feet on the ground.
        bool Reached(size_t k) const {
            if (!state.OnGround()) return false;
            return k + 1 < course.stages.size() ? course.stages[k + 1].zone.Contains(state.position) : course.top.Contains(state.position);
        }

        sim::Simulation simulation;
        sim::SpellTable table;
        sim::CastContext ctx;
        sim::PlayerState state;
        physics::CharacterId character;
        voxel::SummitTowerCourse course;
        uint8_t lastButtons = 0;
        bool initialized = false;
    };

    /// The tops of the ice ledges Permafrost Climb laid in front of the stage's wall, lowest first (metres; x, z their middle).
    std::vector<glm::vec3> Ledges(TowerYard& yard, const glm::vec3& aim, float floor) {
        const uint8_t ice = yard.simulation.WorldMaterialIds().ice;
        std::map<int, std::pair<glm::dvec3, int>> tops;   // a ledge's top row -> the sum of its top cells and their count
        const glm::ivec3 c(static_cast<int>(std::floor(aim.x / kVoxel)), static_cast<int>(std::floor(floor / kVoxel)),
                           static_cast<int>(std::floor(aim.z / kVoxel)));
        for (int y = c.y; y < c.y + 48; ++y)
            for (int z = c.z - 16; z <= c.z + 16; ++z)
                for (int x = c.x - 16; x <= c.x + 16; ++x)
                    if (yard.simulation.World().GetVoxel({x, y, z}) == ice && yard.simulation.World().GetVoxel({x, y + 1, z}) != ice) {
                        auto& t = tops[y + 1];
                        t.first += glm::dvec3((x + 0.5) * kVoxel, (y + 1) * kVoxel, (z + 0.5) * kVoxel);
                        ++t.second;
                    }
        std::vector<glm::vec3> out;
        for (const auto& [row, t] : tops) out.push_back(glm::vec3(t.first / static_cast<double>(t.second)));
        return out;
    }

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

    /// Runs one step of a trial from where the feet are: its cast, then onto its `onto`. `next` is the step after it
    /// (null for the last): a Dash followed by a Dash chains at once, the feet still in the air. `wait` holds an
    /// Updraft's hover that many ticks before the walk off. False (with `why`) if the feet never stand on `onto`.
    bool RunStep(TowerYard& yard, const voxel::TowerStep& step, const voxel::TowerStep* next, int& t, int limit, std::string& why, int wait = 0) {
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
        case voxel::TowerMove::PermafrostClimb: {
            const float floorY = step.from.y;
            for (int i = 0; i < 120 && t < limit && !(yard.state.OnGround() && std::abs(yard.state.position.y - floorY) < 0.15f); ++i, ++t)
                yard.Tick(sim::PlayerInput{});
            const sim::CastSpellResult r = yard.Cast(sim::kPermafrostClimb, glm::dvec3(step.aim));
            if (r.refusal != sim::SpellRefusal::None) {
                why = std::string("Permafrost Climb refused: ") + sim::ToString(r.refusal);
                return false;
            }
            for (int i = 0; i < 40 && t < limit; ++i, ++t) yard.Tick(sim::PlayerInput{});
            const std::vector<glm::vec3> ledges = Ledges(yard, step.aim, floorY);
            if (ledges.size() != 2) {
                why = std::to_string(ledges.size()) + " ledges (2 expected)";
                return false;
            }
            size_t k = 0;
            for (; t < limit && k < ledges.size(); ++t) {
                const glm::vec3 d = ledges[k] - yard.state.position;
                if (yard.state.OnGround() && std::abs(d.y) < 0.15f) {
                    ++k;
                    continue;
                }
                yard.Tick(yard.WalkTo(ledges[k], d.y > 0.1f && d.x * d.x + d.z * d.z < 1.5f));
            }
            walkOnto(true);
            break;
        }
        case voxel::TowerMove::SpireStairs:
        case voxel::TowerMove::SpireBridge: why = "no trial step uses Rising Spire yet"; return false;
        }
        if (!on(step.move == voxel::TowerMove::Updraft ? 1.2f : 0.6f)) {
            why = std::string(voxel::TowerMoveSpell(step.move)) + " stopped at (" + std::to_string(yard.state.position.x) + ", " +
                  std::to_string(yard.state.position.y) + ", " + std::to_string(yard.state.position.z) + ")";
            return false;
        }
        return true;
    }

    /// Runs trial `k` from its first step's start, `back` metres behind it (away from that step's aim), `wait` ticks of
    /// hover before an Updraft's walk off. Returns the ticks to its goal, 0 if never.
    int PassTrial(TowerYard& yard, size_t k, std::string& why, float back = 0.0f, int wait = 0) {
        const voxel::SummitTowerTrial& trial = yard.course.trials[k];
        glm::vec3 from = trial.steps.front().from;
        if (back > 0.0f) {
            glm::vec3 d = trial.steps.front().aim - from;
            d.y = 0.0f;
            from -= glm::normalize(d) * back;
        }
        yard.Place(from);
        const int limit = 1500;
        int t = 0;
        for (size_t i = 0; i < trial.steps.size(); ++i)
            if (!RunStep(yard, trial.steps[i], i + 1 < trial.steps.size() ? &trial.steps[i + 1] : nullptr, t, limit, why, i == 0 ? wait : 0)) {
                why = "step " + std::to_string(i + 1) + ": " + why;
                return 0;
            }
        // From the last step's floor into the goal (a jump where it lies higher).
        const glm::vec3 goal = 0.5f * (trial.goal.min + trial.goal.max);
        const glm::vec3 g(goal.x, trial.goal.min.y + 0.3f, goal.z);
        const auto in = [&] { return yard.state.OnGround() && trial.goal.Contains(yard.state.position); };
        for (; t < limit && !in(); ++t) yard.Tick(yard.WalkTo(g, yard.state.position.y < g.y - 0.15f));
        if (!in()) {
            why = "short of the goal at (" + std::to_string(yard.state.position.x) + ", " + std::to_string(yard.state.position.y) + ", " +
                  std::to_string(yard.state.position.z) + ")";
            return 0;
        }
        return std::max(t, 1);
    }

    /// Runs stage `k` with its spell, as the guide says, from its start. Returns the ticks to its goal, 0 if never.
    int PassStage(TowerYard& yard, size_t k, std::string& why) {
        const voxel::SummitTowerStage& s = yard.course.stages[k];
        yard.Place(s.start);
        const int limit = 900;
        int t = 0;
        const auto settle = [&](int ticks) {
            for (int i = 0; i < ticks && !yard.Reached(k); ++i, ++t) yard.Tick(sim::PlayerInput{});
        };
        const auto walkOut = [&](bool jump) {
            for (; t < limit && !yard.Reached(k); ++t) yard.Tick(yard.WalkTo(s.exit, jump));
        };
        switch (s.move) {
        case voxel::TowerMove::Updraft: {
            const sim::CastSpellResult r = yard.Cast(sim::kUpdraft, glm::dvec3(s.aim));
            if (r.refusal != sim::SpellRefusal::None) {
                why = std::string("Updraft refused: ") + sim::ToString(r.refusal);
                return 0;
            }
            // Ride the Lift; once the feet are over the deck, walk off onto it.
            for (; t < limit && !yard.Reached(k); ++t)
                yard.Tick(yard.state.position.y > s.goalFloor + 0.4f ? yard.WalkTo(s.exit, false) : sim::PlayerInput{});
            break;
        }
        case voxel::TowerMove::Dash:
        case voxel::TowerMove::MeteorLeap: {
            sim::PlayerInput in;
            in.buttons = sim::PlayerButton_Spell;
            in.spell = s.move == voxel::TowerMove::Dash ? sim::kDash : sim::kMeteorLeap;
            const glm::vec3 aim = s.move == voxel::TowerMove::Dash ? glm::normalize(s.aim - (s.start + glm::vec3(0.0f, kEye, 0.0f)))
                                                                   : sim::LeapAimToward(yard.state.position, glm::dvec3(s.aim));
            sim::AimAngles(aim, in.yaw, in.pitch);
            const sim::PlayerStepResult r = yard.Tick(in);
            ++t;
            if (!r.spellMove) {
                why = "the spell edge started no move";
                return 0;
            }
            sim::PlayerInput held = in;
            held.buttons = sim::PlayerButton_Spell;   // held: no new edge
            for (int i = 0; i < 240 && t < limit && !(yard.state.OnGround() && yard.state.dashLeft == 0 && i > 2); ++i, ++t) yard.Tick(held);
            settle(30);
            walkOut(false);
            break;
        }
        case voxel::TowerMove::PermafrostClimb: {
            // Two walls of 2 m: cast at the shelf's face, up its 2 ledges onto the shelf; cast at the wall's face, up its
            // 2 ledges onto the deck.
            const std::array<std::pair<glm::vec3, glm::vec3>, 2> walls = {{{s.aim, s.shelf}, {s.aim2, s.exit}}};
            for (size_t w = 0; w < walls.size(); ++w) {
                const glm::vec3 aim = walls[w].first, onto = walls[w].second;
                const float floorY = w == 0 ? s.floor : s.shelf.y;
                for (int i = 0; i < 120 && t < limit && !(yard.state.OnGround() && std::abs(yard.state.position.y - floorY) < 0.15f); ++i, ++t)
                    yard.Tick(sim::PlayerInput{});
                const sim::CastSpellResult r = yard.Cast(sim::kPermafrostClimb, glm::dvec3(aim));
                if (r.refusal != sim::SpellRefusal::None) {
                    why = "Permafrost Climb refused at wall " + std::to_string(w + 1) + ": " + sim::ToString(r.refusal);
                    return 0;
                }
                settle(40);
                const std::vector<glm::vec3> ledges = Ledges(yard, aim, floorY);
                if (ledges.size() != 2) {
                    why = std::to_string(ledges.size()) + " ledges at wall " + std::to_string(w + 1) + " (2 expected)";
                    return 0;
                }
                // From ledge to ledge: on the ice (slick) never stop; jump for the next ledge as soon as the feet stand on
                // one, then for the wall's top.
                size_t next = 0;
                for (; t < limit && next < ledges.size(); ++t) {
                    const glm::vec3& ledge = ledges[next];
                    const glm::vec3 d = ledge - yard.state.position;
                    if (yard.state.OnGround() && std::abs(d.y) < 0.15f) {
                        ++next;
                        continue;
                    }
                    yard.Tick(yard.WalkTo(ledge, d.y > 0.1f && d.x * d.x + d.z * d.z < 1.5f));
                }
                // Onto the wall's top: the feet on it, not on its edge (the capsule's round foot stands on a corner too).
                const auto on = [&] {
                    const glm::vec3 d = onto - yard.state.position;
                    return yard.state.OnGround() && std::abs(d.y) < 0.15f && d.x * d.x + d.z * d.z < 0.36f;
                };
                for (; t < limit && !on(); ++t) yard.Tick(yard.WalkTo(onto, yard.state.position.y < onto.y - 0.15f));
            }
            walkOut(true);
            break;
        }
        case voxel::TowerMove::SpireStairs: {
            const sim::CastSpellResult r = yard.Cast(sim::kRisingSpire, glm::dvec3(s.aim));
            if (r.refusal != sim::SpellRefusal::None || r.stats.riseShape != static_cast<uint8_t>(sim::RiseKind::Stairs)) {
                why = std::string("Rising Spire made no stairs: ") + sim::ToString(r.refusal);
                return 0;
            }
            settle(90);
            walkOut(true);
            break;
        }
        case voxel::TowerMove::SpireBridge: {
            sim::SpellGesture g;
            g.kind = sim::GestureKind::Rise;
            const glm::vec3 a = s.from, b = s.aim;
            const int pieces = static_cast<int>(std::ceil(glm::length(b - a) / 1.5f));
            for (int i = 0; i <= pieces; ++i) g.pointsQ.push_back(yard.Q(a + (b - a) * (static_cast<float>(i) / static_cast<float>(pieces))));
            const sim::CastSpellResult r = yard.Cast(sim::kRisingSpire, glm::dvec3(a), g);
            if (r.refusal != sim::SpellRefusal::None || r.stats.riseShape != static_cast<uint8_t>(sim::RiseKind::Bridge)) {
                why = std::string("Rising Spire made no bridge: ") + sim::ToString(r.refusal) + " shape " + std::to_string(r.stats.riseShape);
                return 0;
            }
            settle(90);
            walkOut(false);
            break;
        }
        }
        if (!yard.Reached(k)) {
            why = "stopped at (" + std::to_string(yard.state.position.x) + ", " + std::to_string(yard.state.position.y) + ", " +
                  std::to_string(yard.state.position.z) + ")";
            return 0;
        }
        return std::max(t, 1);
    }
}

// Each stage from its start with the spell the guide names reaches the next stage's zone on its floor.
TEST(SummitTower, EveryStageIsPassedWithItsSpell) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    ASSERT_EQ(yard.course.stages.size(), 8u);
    for (size_t k = 0; k < yard.course.stages.size(); ++k) {
        const voxel::SummitTowerStage& s = yard.course.stages[k];
        ASSERT_EQ(yard.course.StageAt(s.start), static_cast<int>(k)) << "stage " << k + 1 << "'s start lies in its own zone";
        std::string why;
        const int ticks = PassStage(yard, k, why);
        EXPECT_GT(ticks, 0) << "stage " << k + 1 << " (" << voxel::TowerMoveSpell(s.move) << "): " << why;
        if (ticks > 0) std::printf("Tower: stage %zu passed (%s, %d ticks)\n", k + 1, voxel::TowerMoveSpell(s.move), ticks);
    }
}

// Walking and running jumps alone never reach a stage's goal: each stage needs its spell.
TEST(SummitTower, NoStageIsPassedWithoutItsSpell) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    for (size_t k = 0; k < yard.course.stages.size(); ++k) {
        const voxel::SummitTowerStage& s = yard.course.stages[k];
        yard.Place(s.start);
        bool reached = false;
        for (int t = 0; t < 600 && !reached; ++t) {
            yard.Tick(yard.WalkTo(s.exit, true, true));
            reached = yard.Reached(k);
        }
        EXPECT_FALSE(reached) << "stage " << k + 1 << " (" << voxel::TowerMoveSpell(s.move) << ") passed with no spell";
    }
}

// Every opening and pit of a deck lies over a deck of the tower: a fall lands inside the tower, and with a jump's height
// in (a running jump into a pit) it stays under the 8 m of fall damage (fight.md; sim::FightRules::fallSafeCmS).
TEST(SummitTower, FallsLandInsideTheTower) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::World& world = yard.simulation.World();
    const glm::vec3 c = yard.course.centre;
    const float jump = yard.ctx.tuning.jumpSpeed * yard.ctx.tuning.jumpSpeed / (2.0f * 9.81f);   // 1.08 m
    int openings = 0;
    for (const voxel::SummitTowerStage& s : yard.course.stages) {
        const int deck = static_cast<int>(std::floor((s.goalFloor - 0.5f) / kVoxel));
        for (float dz = -9.75f; dz <= 9.75f; dz += 0.5f)
            for (float dx = -9.75f; dx <= 9.75f; dx += 0.5f) {
                const glm::ivec3 v(static_cast<int>(std::floor((c.x + dx) / kVoxel)), deck, static_cast<int>(std::floor((c.z + dz) / kVoxel)));
                if (world.GetVoxel(v) != 0) continue;
                ++openings;
                int y = deck;
                while (y > deck - 120 && world.GetVoxel({v.x, y, v.z}) == 0) --y;
                const float drop = s.goalFloor - static_cast<float>(y + 1) * kVoxel;
                EXPECT_LT(drop + jump, 8.0f) << "a fall through the deck at " << s.goalFloor << " m, (" << c.x + dx << ", " << c.z + dz << ")";
            }
    }
    EXPECT_GT(openings, 100);
}

// Each trial line from its start with its floor's spell, cast after cast as its steps say, reaches its goal.
TEST(SummitTower, EveryTrialIsPassedWithItsSpell) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    ASSERT_EQ(yard.course.trials.size(), 4u);
    for (size_t k = 0; k < yard.course.trials.size(); ++k) {
        const voxel::SummitTowerTrial& trial = yard.course.trials[k];
        ASSERT_FALSE(trial.steps.empty());
        ASSERT_LE(trial.steps.size(), voxel::kTowerStepsMax);
        ASSERT_EQ(yard.course.TrialAt(trial.steps.front().from), static_cast<int>(k)) << "trial " << trial.floor << "'s start lies in its zone";
        std::string why;
        const int ticks = PassTrial(yard, k, why);
        EXPECT_GT(ticks, 0) << "trial of floor " << trial.floor << " (" << voxel::TowerMoveSpell(trial.move) << "): " << why;
        if (ticks > 0)
            std::printf("Tower: trial %d passed (%s x %zu, %d ticks)\n", trial.floor, voxel::TowerMoveSpell(trial.move), trial.steps.size(), ticks);
    }
}

// Walking and running jumps alone never reach a trial's goal.
TEST(SummitTower, NoTrialIsPassedWithoutItsSpell) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    for (const voxel::SummitTowerTrial& trial : yard.course.trials) {
        yard.Place(trial.steps.front().from);
        const glm::vec3 goal = 0.5f * (trial.goal.min + trial.goal.max);
        bool reached = false;
        for (int t = 0; t < 600 && !reached; ++t) {
            yard.Tick(yard.WalkTo(goal, true, true));
            reached = yard.state.OnGround() && trial.goal.Contains(yard.state.position);
        }
        EXPECT_FALSE(reached) << "the trial of floor " << trial.floor << " passed with no spell";
    }
}

// The knobs of puzzles.md "How the parkour gets harder", measured: a Dash or Meteor Leap trial still passes from a start
// moved back, in steps of 0.125 m, and its reach (the gap, the start's 0.35 m, the farthest move back) is 1.05-1.2 x
// the gap; a Permafrost Climb wall is 1.08-1.15 x under the 2.25 m the climb stands on; an Updraft's hover leaves at
// least 0.5 s to step off onto the next floor.
TEST(SummitTower, TrialMarginsHold) {
    TowerYard yard;
    ASSERT_TRUE(yard.initialized);
    for (size_t k = 0; k < yard.course.trials.size(); ++k) {
        const voxel::SummitTowerTrial& trial = yard.course.trials[k];
        std::string why;
        switch (trial.move) {
        case voxel::TowerMove::Dash:
        case voxel::TowerMove::MeteorLeap: {
            // The step's own start is 0.35 m behind the edge: the reach is the gap, that, and the farthest move back.
            float passed = -1.0f;
            for (float back = 0.0f; back <= 0.3f * trial.gap; back += 0.125f) {
                if (PassTrial(yard, k, why, back) == 0) break;
                passed = back;
            }
            EXPECT_GE(passed, 0.0f) << "trial of floor " << trial.floor << ": " << why;
            if (passed < 0.0f) break;
            const float margin = (trial.gap + 0.35f + passed) / trial.gap;
            std::printf("Tower: trial %d (%s) reaches %.2f x its gap of %.2f m\n", trial.floor, voxel::TowerMoveSpell(trial.move), margin, trial.gap);
            EXPECT_GE(margin, 1.05f) << "trial of floor " << trial.floor;
            EXPECT_LE(margin, 1.2f) << "trial of floor " << trial.floor;
            break;
        }
        case voxel::TowerMove::PermafrostClimb: {
            const float margin = 2.25f / trial.gap;
            EXPECT_GE(margin, 1.08f);
            EXPECT_LE(margin, 1.15f);
            break;
        }
        case voxel::TowerMove::Updraft: {
            int window = -1;
            for (int wait = 0; wait <= 90; wait += 6) {
                if (PassTrial(yard, k, why, 0.0f, wait) == 0) break;
                window = wait;
            }
            std::printf("Tower: trial %d (Updraft) leaves %d ticks of hover to step off\n", trial.floor, window);
            EXPECT_GE(window, 30) << "trial of floor " << trial.floor << ": " << why;
            break;
        }
        default: break;
        }
    }
}
