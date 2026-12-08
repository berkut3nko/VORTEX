module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.voxel;
import vortex.scene;
import vortex.sim;
import :client;
import :siege;

namespace vortex::net {

    namespace {
        constexpr float kEye = 1.62f;
        /// What a breach takes out: voxels under this hardness (the blast below 6, Meltdown Beam's bore up to oak and iron);
        /// granite and basalt round a breach stay.
        constexpr float kBreakable = 8.0f;
        /// Mana (1/60 units) a Meltdown Beam costs, the margin over a price, and the ticks between spell presses: the mana
        /// the client sees is a snapshot some ticks old (a press on it was refused "no mana", which fails the bot's checks).
        constexpr uint32_t kBeamMana = 25 * 60, kManaMargin = 5 * 60, kSpellWaitTicks = 60;

        void Look(const glm::vec3& feet, const glm::vec3& target, sim::PlayerInput& in) {
            const glm::dvec3 d = glm::dvec3(target) - (glm::dvec3(feet) + glm::dvec3(0.0, kEye, 0.0));
            const double len = glm::length(d);
            if (len <= 1.0e-6) return;
            in.yaw = sim::QuantizeYaw(static_cast<float>(std::atan2(-d.x, -d.z)));
            in.pitch = sim::QuantizePitch(static_cast<float>(std::asin(std::clamp(d.y / len, -1.0, 1.0))));
        }

        void Face(const glm::vec3& feet, const glm::vec3& to, sim::PlayerInput& in) {
            const glm::vec2 d(to.x - feet.x, to.z - feet.z);
            if (glm::length(d) > 1.0e-4f) in.yaw = sim::QuantizeYaw(std::atan2(-d.x, -d.y));
        }

        voxel::FortBox FrameBox(const voxel::FortPlan& plan, glm::vec3 a, glm::vec3 b) {
            const glm::vec3 p = voxel::FortFramePoint(plan, a), q = voxel::FortFramePoint(plan, b);
            return {glm::min(p, q), glm::max(p, q)};
        }

        glm::vec3 Centre(const voxel::FortBox& b) { return 0.5f * (b.min + b.max); }

        bool Inside(const voxel::FortBox& b, const glm::vec3& p, float grow = 0.0f) {
            return glm::all(glm::greaterThanEqual(p, b.min - grow)) && glm::all(glm::lessThanEqual(p, b.max + grow));
        }

        /// Colliders in `box` (every `stride`-th voxel).
        uint32_t CollidersIn(const sim::Simulation& simulation, const voxel::FortBox& box, int stride) {
            const voxel::World& w = simulation.World();
            const glm::ivec3 a = w.WorldToVoxel(glm::dvec3(box.min)), b = w.WorldToVoxel(glm::dvec3(box.max) - glm::dvec3(0.01));
            const voxel::MaterialLibrary& m = *w.Materials();
            uint32_t n = 0;
            for (int y = a.y; y <= b.y; y += stride)
                for (int z = a.z; z <= b.z; z += stride)
                    for (int x = a.x; x <= b.x; x += stride) {
                        const uint8_t id = w.GetVoxel({x, y, z});
                        n += sim::WalkSolid(m, id) && m.Get(voxel::kWorldPalette, id).hardness < kBreakable ? 1u : 0u;
                    }
            return n;
        }

        /// The collider in `box` nearest to `eye` (every `stride`-th voxel), as a world point at its middle.
        std::optional<glm::vec3> NearestCollider(const sim::Simulation& simulation, const voxel::FortBox& box, const glm::vec3& eye, int stride,
                                                 float below, float minY = -1.0e9f) {
            const voxel::World& w = simulation.World();
            const glm::ivec3 a = w.WorldToVoxel(glm::dvec3(box.min)), b = w.WorldToVoxel(glm::dvec3(box.max) - glm::dvec3(0.01));
            const voxel::MaterialLibrary& m = *w.Materials();
            const double vs = static_cast<double>(w.VoxelSize());
            std::optional<glm::vec3> best;
            float bestD = 1.0e9f;
            for (int y = a.y; y <= b.y; y += stride)
                for (int z = a.z; z <= b.z; z += stride)
                    for (int x = a.x; x <= b.x; x += stride) {
                        const uint8_t id = w.GetVoxel({x, y, z});
                        if (!sim::WalkSolid(m, id) || m.Get(voxel::kWorldPalette, id).hardness >= below) continue;
                        const glm::vec3 p(w.VoxelToWorld({x, y, z}) + glm::dvec3(0.5 * vs));
                        if (p.y < minY) continue;
                        const float d = glm::length(p - eye);
                        if (d < bestD) {
                            bestD = d;
                            best = p;
                        }
                    }
            return best;
        }
    }

    std::vector<SiegeRoute> MakeSiegeRoutes(const voxel::FortPlan& plan) {
        std::vector<SiegeRoute> out;
        if (!plan.placed || plan.wards.size() < 4) return out;
        const glm::vec3 sanctum = plan.wards[3], core = plan.wards[2], ward = plan.wards[0];
        const voxel::FortBox sanctumBox{sanctum - glm::vec3(4.5f, 0.25f, 4.5f), sanctum + glm::vec3(4.5f, 4.0f, 4.5f)};
        // The notches beside the portcullises (castle-siege.md R1: "bore G2's jamb beside each portcullis"): the ashlar
        // jambs, 1.25 m into the passage's north wall at each groove, 2.25 m high.
        const voxel::FortBox g2Outer = FrameBox(plan, {14.0f, 0.0f, 1.75f}, {16.0f, 2.25f, 3.0f});
        const voxel::FortBox g2Inner = FrameBox(plan, {20.0f, 0.0f, 1.75f}, {22.0f, 2.25f, 3.0f});
        const voxel::FortBox g3 = FrameBox(plan, {84.0f, 4.0f, 22.25f}, {86.0f, 6.25f, 23.5f});
        std::vector<voxel::FortBox> doors;
        for (size_t k = 0; k < plan.closed.size(); ++k)
            if (k >= 4) doors.push_back(plan.closed[k]);   // G1 has no leaves yet ([castle-5]); the portcullises stand
        const SiegeStep toSanctum{SiegeStep::Kind::Walk, "sanctum", sanctum, {}, {}};
        const SiegeStep g3Breach{SiegeStep::Kind::Breach, "G3", core, g3, {}};
        {
            SiegeRoute r{"R1", {}, sanctumBox, voxel::FortFramePoint(plan, {-12.0f, 0.0f, 36.0f})};
            r.steps.push_back({SiegeStep::Kind::Breach, "G2 outer", voxel::FortFramePoint(plan, {18.0f, 0.0f, 5.0f}), g2Outer, {}});
            r.steps.push_back({SiegeStep::Kind::Breach, "G2 inner", voxel::FortFramePoint(plan, {24.0f, 0.0f, 5.0f}), g2Inner, {}});
            r.steps.push_back({SiegeStep::Kind::Walk, "outer ward", ward, {}, {}});
            r.steps.push_back(g3Breach);
            r.steps.push_back(toSanctum);
            r.closed = doors;
            out.push_back(std::move(r));
        }
        for (const voxel::FortRoute& route : plan.routes) {
            const std::string full = route.name;
            const std::string name = full.substr(0, full.find(' '));
            if (name == "R1") continue;
            // Each route starts at its side's attacker point (castle-siege.md "Spawn points"): the north slope (R2, R4), the
            // east strip under the repair patch (R3), the camp at the road's foot (R5).
            const glm::vec2 start = name == "R2" ? glm::vec2(62.0f, -12.0f) : name == "R3" ? glm::vec2(116.0f, 8.0f) : name == "R4" ? glm::vec2(40.0f, -12.0f)
                                                                                                                         : glm::vec2(-1.0e9f);
            const glm::vec3 camp = plan.camp;
            SiegeRoute r{name, {}, sanctumBox, start.x > -1.0e8f ? voxel::FortFramePoint(plan, {start.x, 0.0f, start.y}) : camp};
            std::optional<SiegeStep> stairs;
            if (!route.build.empty()) {
                const auto top = std::max_element(route.build.begin(), route.build.end(), [](const voxel::FortBox& a, const voxel::FortBox& b) { return a.max.y < b.max.y; });
                const auto low = std::min_element(route.build.begin(), route.build.end(), [](const voxel::FortBox& a, const voxel::FortBox& b) { return a.max.y < b.max.y; });
                voxel::FortBox all = route.build.front();
                for (const voxel::FortBox& b : route.build) all = {glm::min(all.min, b.min), glm::max(all.max, b.max)};
                const glm::vec3 t = Centre(*top), l = Centre(*low);
                stairs = SiegeStep{SiegeStep::Kind::Stairs, "stairs", {t.x, top->max.y, t.z}, all, {l.x, low->max.y, l.z}};
            }
            const bool stairsFirst = stairs && !route.open.empty() && route.open.front().min.y >= stairs->at.y - 1.0f;
            if (stairsFirst) r.steps.push_back(*stairs);
            for (size_t i = 0; i < route.open.size(); ++i) {
                const glm::vec3 behind = i + 1 < route.open.size() ? Centre(route.open[i + 1]) : route.to;
                voxel::FortBox box = route.open[i];
                std::string what = std::format("breach {}", i + 1);
                // The mine's bay is not dug out: its 2 wood props are cut, and the bay falls (castle-siege.md R4).
                if (name == "R4" && i == 1) {
                    box = {plan.shoredBay - glm::vec3(1.5f, 3.0f, 1.25f), plan.shoredBay + glm::vec3(1.5f, 0.25f, 1.25f)};
                    what = "props";
                }
                r.steps.push_back({SiegeStep::Kind::Breach, what, behind, box, {}});
            }
            if (stairs && !stairsFirst) r.steps.push_back(*stairs);
            if (glm::length(route.to - sanctum) > 1.0f) {
                r.steps.push_back({SiegeStep::Kind::Walk, "ward", route.to, {}, {}});
                // A ward under the core (the outer ward) leads on through G3; the core's own floor walks on.
                if (route.to.y < core.y - 1.0f) r.steps.push_back(g3Breach);
            }
            r.steps.push_back(toSanctum);
            r.closed = doors;
            out.push_back(std::move(r));
        }
        return out;
    }

    SiegePilot::SiegePilot(uint32_t id, SiegeRoute route) : m_Id(id), m_Route(std::move(route)) {}

    SiegePilot::SiegePilot(uint32_t id, std::string defenceName, const glm::vec3& at, bool leave)
        : m_Id(id), m_Defend(true), m_Leave(leave), m_DefenceName(std::move(defenceName)), m_DefendAt(at) {}

    std::string SiegePilot::StepName() const {
        if (m_Defend) return m_DefenceName;
        if (m_ReachedTick != 0) return "sanctum";
        return m_Step < m_Route.steps.size() ? m_Route.steps[m_Step].name : std::string("sanctum");
    }

    void SiegePilot::Checkpoint(const Client& client, const std::string& what) {
        const glm::vec3 feet = client.Player().position;
        Log::Info("SiegeSim: bot {} route {}: {} at {:.1f} s (mana {}, blasts {}, beams {}, stairs {}, deaths {}) feet ({:.1f}, {:.1f}, {:.1f})", m_Id,
                  m_Route.name, what, static_cast<double>(m_Tick - m_StartTick) / 60.0, client.Magic().mana / 60, m_Counters.blasts, m_Counters.beams,
                  m_Counters.stairs, m_Counters.deaths, feet.x, feet.y, feet.z);
    }

    std::vector<sim::WalkBlock> SiegePilot::Blocks(sim::Simulation& simulation) const {
        // Closed gates and doors are solid for the walk: the voxels do not hold them.
        std::vector<sim::WalkBlock> out;
        const voxel::World& w = simulation.World();
        for (const auto [e, m, t, v] : simulation.Scene().Registry().view<const scene::Mechanism, const scene::Transform, const scene::VoxelBody>().each()) {
            if (m.desc.kind != scene::MechanismKind::Portcullis && m.desc.kind != scene::MechanismKind::Door) continue;
            if (!v.model) continue;
            const glm::vec3 size = glm::vec3(v.model->Volume().Size()) * w.VoxelSize();
            const glm::vec3 a = t.current.position, b = t.current.position + t.current.rotation * size;
            out.push_back({w.WorldToVoxel(glm::dvec3(glm::min(a, b))), w.WorldToVoxel(glm::dvec3(glm::max(a, b))) + glm::ivec3(1)});
        }
        for (const voxel::FortBox& b : m_Route.closed) out.push_back({w.WorldToVoxel(glm::dvec3(b.min)), w.WorldToVoxel(glm::dvec3(b.max)) + glm::ivec3(1)});
        // A voxel wider on x and z: the walk's places are 0.5 m across and a body 0.6 m, so a path along a portcullis's end
        // pinned the body against its bars (G3's notch); more closes the notch's 1 m beside them.
        for (sim::WalkBlock& b : out) {
            b.min -= glm::ivec3(1, 0, 1);
            b.max += glm::ivec3(1, 0, 1);
        }
        return out;
    }

    sim::PlayerInput SiegePilot::Follow(Client& client, sim::Simulation& simulation, const glm::vec3& goal, float reach, bool& arrived) {
        sim::PlayerInput in;
        const glm::vec3 feet = client.Player().position;
        const glm::vec2 off(goal.x - feet.x, goal.z - feet.z);
        arrived = glm::length(off) <= reach && std::abs(goal.y - feet.y) <= 2.5f;
        if (arrived) return in;
        const float distance = glm::length(glm::vec3(off.x, goal.y - feet.y, off.y));
        if (distance < m_BestDistance - 0.5f) {
            m_BestDistance = distance;
            m_ProgressTick = m_Tick;
        }
        const bool stuck = m_Tick - m_ProgressTick > 120;
        if (!m_HasPath || glm::length(goal - m_PathGoal) > 0.5f || (stuck && m_Tick - m_PathTick > 120) || m_Tick - m_PathTick > 600) {
            sim::WalkPathSettings s;
            s.reach = std::max(reach - 0.25f, 0.5f);
            s.maxNodes = 250000;
            s.greed = 1.5f;
            const std::vector<sim::WalkBlock> blocks = Blocks(simulation);
            m_Path = sim::FindWalkPath(simulation.World(), *simulation.World().Materials(), feet, goal, s, blocks);
            // Narrow ways (a spiral stair, a 1 m tunnel) need a finer grid: a short walk that failed is tried with cells of 0.25 m.
            if (!m_Path.found && distance < 30.0f) {
                sim::WalkPathSettings fine = s;
                fine.cell = 2;
                fine.climb = 4;
                fine.maxNodes = 120000;
                const glm::ivec3 c = simulation.World().WorldToVoxel(glm::dvec3(feet));
                fine.boxMin = c - glm::ivec3(320);
                fine.boxMax = c + glm::ivec3(320);
                m_Path = sim::FindWalkPath(simulation.World(), *simulation.World().Materials(), feet, goal, fine, blocks);
            }
            m_HasPath = true;
            m_PathGoal = goal;
            m_PathTick = m_Tick;
            m_PathIndex = 0;
            if (stuck) {
                m_ProgressTick = m_Tick;
                m_BestDistance = distance;
            }
            ++m_Counters.replans;
            if (m_Counters.replans % 8 == 1)
                Log::Info("SiegeSim: bot {} route {}: walk {} from ({:.1f}, {:.1f}, {:.1f}) to ({:.1f}, {:.1f}, {:.1f}): {} ({} places, {:.1f} m, nearest ({:.1f}, {:.1f}, {:.1f})) at {:.1f} s",
                          m_Id, m_Route.name, m_Counters.replans, feet.x, feet.y, feet.z, goal.x, goal.y, goal.z, m_Path.found ? "found" : "none",
                          m_Path.expanded, m_Path.length, m_Path.nearest.x, m_Path.nearest.y, m_Path.nearest.z, static_cast<double>(m_Tick) / 60.0);
        }
        glm::vec3 next = goal;
        bool jump = false;
        if (m_Path.found && !m_Path.points.empty()) {
            while (m_PathIndex + 1 < m_Path.points.size()) {
                const glm::vec3 p = m_Path.points[m_PathIndex];
                if (glm::length(glm::vec2(p.x - feet.x, p.z - feet.z)) > 0.45f && std::abs(p.y - feet.y) < 1.5f) break;
                ++m_PathIndex;
            }
            next = m_Path.points[m_PathIndex];
            jump = next.y - feet.y > 0.25f;
        }
        Face(feet, next, in);
        in.moveZ = 127;
        in.buttons = sim::PlayerButton_Run;
        // A jump at a step up, and now and then while held.
        if ((jump || (stuck && m_Tick % 40 == 0)) && client.Player().OnGround() && (m_LastButtons & sim::PlayerButton_Jump) == 0)
            in.buttons |= sim::PlayerButton_Jump;
        return in;
    }

    sim::PlayerInput SiegePilot::Breach(Client& client, sim::Simulation& simulation, const SiegeStep& step, std::optional<sim::SpellGesture>& gesture,
                                        bool& done) {
        (void)gesture;
        const glm::vec3 feet = client.Player().position, eye = feet + glm::vec3(0.0f, kEye, 0.0f);
        const glm::vec3 c = Centre(step.box);
        const glm::vec2 half = 0.5f * glm::vec2(step.box.max.x - step.box.min.x, step.box.max.z - step.box.min.z);
        const int stride = (step.box.max.y - step.box.min.y) * (step.box.max.x - step.box.min.x) * (step.box.max.z - step.box.min.z) > 30.0f ? 2 : 1;
        if (m_Casts == 0 && m_CheckTick == 0) {
            m_CheckTick = m_Tick;
            m_BreachFrom = feet;
            m_BreachStart = CollidersIn(simulation, step.box, stride);
            // What the breach holds (ids and counts), for the log: a breach of rock only is a plan that cannot open.
            std::map<int, int> ids;
            const voxel::World& w = simulation.World();
            const glm::ivec3 a = w.WorldToVoxel(glm::dvec3(step.box.min)), b = w.WorldToVoxel(glm::dvec3(step.box.max) - glm::dvec3(0.01));
            for (int y = a.y; y <= b.y; ++y)
                for (int z = a.z; z <= b.z; ++z)
                    for (int x = a.x; x <= b.x; ++x) ++ids[w.GetVoxel({x, y, z})];
            std::string text;
            for (const auto& [id, n] : ids) text += std::format(" {}x{}", id, n);
            Log::Info("SiegeSim: bot {} route {}: breach '{}' from ({:.1f}, {:.1f}, {:.1f}) to ({:.1f}, {:.1f}, {:.1f}):{}", m_Id, m_Route.name, step.name,
                      step.box.min.x, step.box.min.y, step.box.min.z, step.box.max.x, step.box.max.y, step.box.max.z, text);
        }
        // Open: a walk to the point behind it, or the box down to a fifth of its colliders (checked every 2 s).
        if (m_Tick - m_CheckTick >= 120) {
            m_CheckTick = m_Tick;
            const uint32_t left = CollidersIn(simulation, step.box, stride);
            sim::WalkPathSettings s;
            s.reach = 1.5f;
            s.maxNodes = 30000;
            const std::vector<sim::WalkBlock> blocks = Blocks(simulation);
            // Behind the breach: its middle pushed on away from where the bot stood when it began.
            const glm::vec2 away = glm::length(glm::vec2(c.x - m_BreachFrom.x, c.z - m_BreachFrom.z)) > 0.1f
                                       ? glm::normalize(glm::vec2(c.x - m_BreachFrom.x, c.z - m_BreachFrom.z))
                                       : glm::vec2(0.0f);
            const float push = std::max(half.x, half.y) + 1.5f;
            const glm::vec3 behind(c.x + away.x * push, step.box.min.y, c.z + away.y * push);
            const sim::WalkPath through = sim::FindWalkPath(simulation.World(), *simulation.World().Materials(), feet, behind, s, blocks);
            const bool atFound = !through.found && sim::FindWalkPath(simulation.World(), *simulation.World().Materials(), feet, step.at, s, blocks).found;
            // Back at a breach the body did not pass (the walk's 0.5 m cells pass a slot a body does not): open at half of
            // what was left, a walk through it is not enough.
            const bool walkable = !m_Rework && (through.found || atFound);
            if (left == 0 || left * (m_Rework ? 2u : 10u) <= m_BreachStart || walkable) {
                std::string way;
                for (size_t i = 0; i < through.points.size(); i += 8)
                    way += std::format(" ({:.0f},{:.1f},{:.0f})", through.points[i].x, through.points[i].y, through.points[i].z);
                Log::Info("SiegeSim: bot {} route {}: '{}' open ({} colliders left); the walk:{}", m_Id, m_Route.name, step.name, left, way);
                done = true;
                return {};
            }
        }
        if (m_Tick - m_StepTick > 120 * 60) {
            Log::Warn("SiegeSim: bot {} route {}: gave up the breach '{}' after 120 s", m_Id, m_Route.name, step.name);
            done = true;
            return {};
        }
        // Its stairs gone (Rising Spire's matter lasts 15 s): back to the stairs step, which casts them again.
        const auto stairsAgain = [&]() -> sim::PlayerInput {
            Log::Info("SiegeSim: bot {} route {}: no way up to '{}': the stairs again", m_Id, m_Route.name, step.name);
            --m_Step;
            m_StepTick = m_Tick;
            m_CheckTick = 0;
            m_Casts = 0;
            m_StairsEnd.reset();
            m_HasPath = false;
            return {};
        };
        // After its stairs, up them first: a shot from the ground under a high breach carves only its lip.
        if (m_Step > 0 && m_Route.steps[m_Step - 1].kind == SiegeStep::Kind::Stairs && feet.y < step.box.min.y - 0.75f) {
            const SiegeStep& up = m_Route.steps[m_Step - 1];
            bool arrived = false;
            // The goal 2 m over the top, as in Stairs: the walk then ends on the top, not on the ground under it.
            const sim::PlayerInput in = Follow(client, simulation, up.at + glm::vec3(0.0f, 2.0f, 0.0f), 0.75f, arrived);
            if (!arrived && m_HasPath && !m_Path.found && m_Tick - m_StepTick > 300) return stairsAgain();
            if (!arrived) return in;
        }
        // What the blast takes first; the bore only when nothing softer is left in the breach. Aimed from the waist up
        // first: a shot down at its feet from its stairs meets the stairs (knit, harder than a blast) before the breach.
        // Never the breach's lowest 0.375 m: a stub there is a step, and a blast on it digs the floor out under the breach.
        const float waist = feet.y + 0.75f, sill = step.box.min.y + 0.375f;
        std::optional<glm::vec3> target = NearestCollider(simulation, step.box, eye, stride, 6.0f, std::max(waist, sill));
        if (!target) target = NearestCollider(simulation, step.box, eye, stride, 6.0f, sill);
        const bool soft = target.has_value();
        if (!target) target = NearestCollider(simulation, step.box, eye, stride, kBreakable, std::max(waist, sill));
        if (!target) target = NearestCollider(simulation, step.box, eye, stride, kBreakable, sill);
        const float near = target ? glm::length(*target - eye) : 1.0e9f;
        // From the breach's own floor only: a shot from a landing under it opens a hole no one can climb into. The goal 2 m
        // over that floor: a walk ends within 2.5 m on y, so on the floor, not on the landing.
        const bool low = feet.y < step.box.min.y - 0.75f;
        if (!target || near > 5.0f || low) {
            bool arrived = false;
            sim::PlayerInput in = Follow(client, simulation, {c.x, step.box.min.y + (low ? 2.0f : 0.0f), c.z}, std::max(half.x, half.y) + 1.5f, arrived);
            if (!arrived && !m_Path.found && m_Tick - m_StepTick > 300 && m_Step > 0 && m_Route.steps[m_Step - 1].kind == SiegeStep::Kind::Stairs) {
                return stairsAgain();
            }
            if (!arrived) return in;
            if (!target) return in;
        }
        sim::PlayerInput in;
        Look(feet, *target, in);
        const voxel::World& w = simulation.World();
        const glm::dvec3 dir = glm::normalize(glm::dvec3(*target - eye));
        const voxel::WorldRayHit hit = w.Raycast(glm::dvec3(eye), glm::vec3(dir), 8.0f);
        if (!hit.hit) return in;
        // A clear shot only: the ray's first voxel in the breach, and no gate's body on the way (a blast on a portcullis or
        // on fresh knit, the bot's own stairs, carves nothing). Else a step closer to the target.
        const glm::vec3 at(hit.position);
        // In the breach itself (a voxel's width of slack): a hit on the stairs beside it carves nothing.
        bool clearShot = Inside(step.box, at, 0.125f);
        const glm::vec3 seg = *target - eye;
        for (const sim::WalkBlock& b : Blocks(simulation)) {
            const glm::vec3 lo = glm::vec3(w.VoxelToWorld(b.min)), hi = glm::vec3(w.VoxelToWorld(b.max));
            for (int k = 1; k < 16 && clearShot; ++k) {
                const glm::vec3 p = eye + seg * (static_cast<float>(k) / 16.0f);
                if (glm::all(glm::greaterThan(p, lo)) && glm::all(glm::lessThan(p, hi))) clearShot = false;
            }
        }
        if (!clearShot) {
            bool arrived = false;
            const glm::vec3 closer(target->x, step.box.min.y, target->z);
            sim::PlayerInput move = Follow(client, simulation, closer, 1.25f, arrived);
            if (!arrived) {
                Look(feet, *target, move);
                return move;
            }
            // Standing as close as it gets: shoot whatever the ray meets first, if a blast takes it.
        }
        const uint8_t id = w.GetVoxel(hit.voxel);
        const float hardness = w.Materials()->Get(voxel::kWorldPalette, id).hardness;
        const bool fresh = (m_LastButtons & (sim::PlayerButton_Cast | sim::PlayerButton_Spell)) == 0;
        const FightView& f = client.Fight();
        if (hardness < 6.0f || soft) {
            if (fresh && (f.charges > 0 || f.maxCharges == 0) && client.Player().cooldownTicks == 0) {
                in.buttons |= sim::PlayerButton_Cast;
                ++m_Counters.blasts;
            }
        } else if (fresh && client.Magic().spellGap == 0 && client.Magic().mana >= kBeamMana + kManaMargin && m_Tick - m_CastTick > kSpellWaitTicks) {
            // Meltdown Beam is spell 9 at a full charge (under it spell 9 is the Fireball): hold Charge, then the Spell
            // edge. Two ticks over the full charge cover a prediction a tick ahead of the server.
            static const uint32_t kBeamCharge = sim::SpellTable{}.chargeFullTicks + 2u;
            if (client.Player().spellCharge < kBeamCharge) {
                in.buttons |= sim::PlayerButton_Charge;
            } else {
                in.buttons |= sim::PlayerButton_Spell;
                in.spell = sim::kMeltdownBeam;
                m_CastTick = m_Tick;
                ++m_Counters.beams;
            }
        }
        return in;
    }

    sim::PlayerInput SiegePilot::Stairs(Client& client, sim::Simulation& simulation, const SiegeStep& step, std::optional<sim::SpellGesture>& gesture,
                                        bool& done) {
        const glm::vec3 feet = client.Player().position;
        const voxel::World& w = simulation.World();
        const voxel::MaterialLibrary& m = *w.Materials();
        // On the top already (its reach stops at a wall's face short of the point): done.
        if (glm::length(glm::vec2(feet.x - step.at.x, feet.z - step.at.z)) <= 1.75f && feet.y >= step.at.y - 0.5f && feet.y <= step.at.y + 1.5f) {
            done = true;
            return {};
        }
        if (m_Tick - m_CheckTick >= 90 || m_CheckTick == 0) {
            m_CheckTick = m_Tick;
            sim::WalkPathSettings s;
            s.reach = 1.25f;
            s.maxNodes = 20000;
            // The goal 2 m over the top: a walk ends within 2.5 m on y, so only a walk onto the top counts, not one to the
            // ground under it.
            if (sim::FindWalkPath(w, m, feet, step.at + glm::vec3(0.0f, 2.0f, 0.0f), s, Blocks(simulation)).found) {
                done = true;
                return {};
            }
        }
        if (m_Casts >= 4 || m_Tick - m_StepTick > 90 * 60) {
            Log::Warn("SiegeSim: bot {} route {}: the stairs to ({:.1f}, {:.1f}, {:.1f}) not walkable after {} casts", m_Id, m_Route.name, step.at.x,
                      step.at.y, step.at.z, m_Casts);
            done = true;
            return {};
        }
        // Wait for the last cast to stand, then climb what it made (the goal 2 m over its top, as in the check above);
        // with no way up it in 3 s, the next cast goes from where it stands.
        if (m_Casts > 0 && m_Tick - m_CastTick < 45) return {};
        if (m_StairsEnd && feet.y < m_StairsEnd->y - 1.0f) {
            bool arrived = false;
            const sim::PlayerInput in = Follow(client, simulation, *m_StairsEnd + glm::vec3(0.0f, 2.0f, 0.0f), 0.75f, arrived);
            if (!arrived && !(m_HasPath && !m_Path.found && m_Tick - m_CastTick > 180)) return in;
            if (!arrived) m_StairsEnd.reset();
        }
        // The foot: out from the top along the bench's stair, where the ground lies a stair's run under it (0.375 m up a
        // 0.5 m step: 4 / 3 of the rise out); one cast rises at most 6 m (16 steps), the next goes on from its top.
        const glm::vec2 dir = glm::normalize(glm::vec2(step.from.x - step.at.x, step.from.z - step.at.z));
        sim::WalkPathSettings fs;
        fs.drop = 120;
        glm::vec3 foot = feet;
        bool footFound = false;
        // Start from where it stands when it already climbed part of the way (a second cast from the first's top).
        const float startD = m_Casts > 0 ? std::max(0.0f, glm::dot(glm::vec2(feet.x - step.at.x, feet.z - step.at.z), dir)) : 30.0f;
        for (float d = 0.5f; d <= 30.0f && !footFound; d += 0.25f) {
            const glm::vec3 p(step.at.x + dir.x * d, step.at.y, step.at.z + dir.y * d);
            const std::optional<int> f = sim::StandingFloor(w, m, p, fs);
            if (!f) continue;
            const float fy = static_cast<float>(*f) * w.VoxelSize();
            // The whole rise's run and 0.5 m more for each flight of 6 m, so that the flights, climbed in turn, end at the top.
            const float rise = step.at.y - fy;
            const float flights = std::ceil(std::max(rise, 0.0f) / 6.0f);
            if (d >= rise * 4.0f / 3.0f + 0.5f * flights + 0.5f || d >= startD) {
                foot = {p.x, fy, p.z};
                footFound = true;
            }
        }
        if (!footFound) {
            done = true;
            return {};
        }
        bool arrived = false;
        sim::PlayerInput in = Follow(client, simulation, foot, 0.75f, arrived);
        if (!arrived) return in;
        // At the foot: a Rise gesture from the ground ahead up to the top (16 steps at most), points 1.5 m apart.
        in = {};
        Face(feet, step.at, in);
        // A first flight starts 0.5 m ahead on the ground; a later one on the step it stands on (0.5 m ahead of the last
        // flight's top is air: the server refuses a stair with no ground under its start).
        const float ahead = m_Casts == 0 ? 0.5f : 0.0f;
        const glm::vec3 s(foot.x - dir.x * ahead, foot.y + 0.0625f, foot.z - dir.y * ahead);
        const float rise = std::min(step.at.y + 0.25f - s.y, 6.0f);
        const float run = rise * 4.0f / 3.0f;
        const glm::vec3 e(s.x - dir.x * run, s.y + rise, s.z - dir.y * run);
        sim::SpellGesture g;
        g.kind = sim::GestureKind::Rise;
        const float length = glm::length(e - s);
        const int n = std::max(2, static_cast<int>(std::ceil(length / 1.5f)) + 1);
        for (int i = 0; i < n; ++i) {
            const glm::vec3 p = s + (e - s) * (static_cast<float>(i) / static_cast<float>(n - 1));
            g.pointsQ.push_back(glm::ivec3(glm::round(glm::dvec3(p) / static_cast<double>(w.VoxelSize()) * 16.0)));
        }
        Look(feet, e, in);
        const bool fresh = (m_LastButtons & sim::PlayerButton_Spell) == 0;
        // The stairs' price is the drawn shape's (its length); the mana seen is a snapshot some ticks old, so a margin and a
        // wait after the last press keep the server from refusing the cast for its mana.
        const uint32_t cost = sim::SpellManaCostOn(w, sim::WindowWalls(w), sim::BuildSpellTable(w.VoxelSize()), sim::kRisingSpire, g);
        if (fresh && client.Magic().spellGap == 0 && client.Magic().mana >= cost + kManaMargin && m_Tick - m_CastTick > kSpellWaitTicks) {
            gesture = g;
            m_StairsEnd = e;
            in.buttons |= sim::PlayerButton_Spell;
            in.spell = sim::kRisingSpire;
            m_CastTick = m_Tick;
            ++m_Casts;
            ++m_Counters.stairs;
        }
        return in;
    }

    sim::PlayerInput SiegePilot::Defend(Client& client, sim::Simulation& simulation) {
        bool arrived = false;
        sim::PlayerInput in = Follow(client, simulation, m_DefendAt, 1.5f, arrived);
        const glm::vec3 feet = client.Player().position, eye = feet + glm::vec3(0.0f, kEye, 0.0f);
        const sim::TeamId own = client.TeamOf(client.Slot());
        const RemotePlayerView* best = nullptr;
        float bestD = 30.0f;
        for (const RemotePlayerView& o : client.RemotePlayers()) {
            const sim::TeamId team = client.TeamOf(o.slot);
            if (team == sim::kNoTeam || team == own || o.Dead()) continue;
            const glm::vec3 chest = o.position + glm::vec3(0.0f, 1.0f, 0.0f);
            const float d = glm::length(chest - eye);
            if (d >= bestD) continue;
            const voxel::WorldRayHit hit = simulation.World().Raycast(glm::dvec3(eye), glm::normalize(chest - eye), d);
            if (hit.hit) continue;
            best = &o;
            bestD = d;
        }
        if (best == nullptr) return in;
        if (arrived) in = {};
        Look(feet, best->position, in);
        const FightView& f = client.Fight();
        if ((m_LastButtons & sim::PlayerButton_Cast) == 0 && (f.charges > 0 || f.maxCharges == 0) && client.Player().cooldownTicks == 0) {
            in.buttons |= sim::PlayerButton_Cast;
            ++m_Counters.blasts;
        }
        return in;
    }

    sim::PlayerInput SiegePilot::Next(Client& client, sim::Simulation& simulation, std::optional<sim::SpellGesture>& gesture) {
        ++m_Tick;
        const bool dead = client.Fight().dead;
        if (dead && !m_Dead) ++m_Counters.deaths;
        m_Dead = dead;
        sim::PlayerInput in;
        if (dead) {
            m_HasPath = false;
            m_LastButtons = 0;
            return in;
        }
        // In Hollowkeep's event (castle-siege.md "The event") a route begins with Live: an attacker waits at its point
        // through Open and Muster (its casts in the castle box are held), so the defenders' claim is never contested.
        const RoundUpdate& round = client.RoundOf();
        const bool event = round.castle.Active();
        const bool live = round.phase == sim::RoundPhase::Live || round.phase == sim::RoundPhase::Ended;
        if (m_Defend) {
            if (m_Tick == 1) Log::Info("SiegeSim: defender {} at {} from {:.1f} s", m_Id, m_DefenceName, 0.0);
            // In Open it stands in the hall for the claim (the siege sim puts it there); a leaver stands still from Live on
            // (the siege sim moves it out of the dome).
            const bool claiming = event && round.phase == sim::RoundPhase::Warmup;
            if (!claiming && !(m_Leave && event && live)) in = Defend(client, simulation);
        } else if (event && !live) {
            m_StartTick = m_StepTick = m_ProgressTick = m_Tick;
        } else if (m_ReachedTick == 0) {
            if (Inside(m_Route.sanctum, client.Player().position, 0.25f)) {
                m_ReachedTick = std::max(1u, m_Tick - m_StartTick);
                Checkpoint(client, "sanctum");
            } else if (m_Step < m_Route.steps.size()) {
                const SiegeStep& step = m_Route.steps[m_Step];
                bool done = false;
                switch (step.kind) {
                case SiegeStep::Kind::Walk: {
                    in = Follow(client, simulation, step.at, 1.5f, done);
                    // No step closer for 10 s just past a breach: its slot passes the walk's cells but not the body. Back to
                    // it, at most 3 times (castle-siege.md "As built", the bots).
                    const float left = glm::length(client.Player().position - step.at);
                    if (m_AdvanceTick < m_StepTick || left < m_AdvanceBest - 0.5f) {
                        m_AdvanceTick = m_Tick;
                        m_AdvanceBest = left;
                    }
                    if (!done && m_Step > 0 && m_Route.steps[m_Step - 1].kind == SiegeStep::Kind::Breach && m_Tick - m_AdvanceTick > 600) {
                        m_Reworks.resize(m_Route.steps.size(), 0);
                        const voxel::FortBox& box = m_Route.steps[m_Step - 1].box;
                        const glm::vec3 feet = client.Player().position;
                        const glm::vec3 nearest = glm::clamp(feet, box.min, box.max);
                        if (m_Reworks[m_Step - 1] < 3 && glm::length(feet - nearest) < 3.0f) {
                            ++m_Reworks[m_Step - 1];
                            Log::Info("SiegeSim: bot {} route {}: stuck past '{}': back to it", m_Id, m_Route.name, m_Route.steps[m_Step - 1].name);
                            --m_Step;
                            m_Rework = true;
                            m_StepTick = m_ProgressTick = m_Tick;
                            m_CheckTick = 0;
                            m_Casts = 0;
                            m_HasPath = false;
                            m_BestDistance = 1.0e9f;
                            m_LastButtons = 0;
                            return {};
                        }
                    }
                    // No way on for 5 s after a stairs step: its stairs are gone (Rising Spire's matter lasts 15 s) and the bot
                    // fell. Back to the stairs; the breaches after them are open already, so they pass at their first check.
                    if (!done && m_HasPath && !m_Path.found && m_Tick - m_StepTick > 300) {
                        size_t back = m_Step;
                        while (back > 0 && m_Route.steps[back - 1].kind != SiegeStep::Kind::Stairs) --back;
                        // Only fallen under them: up past them, a walk with no way is not the stairs' doing. At most 3
                        // times per stairs step (its count in m_Reworks), or a walk that fails below the stairs' top for
                        // another reason would go back and forth until the round ends.
                        m_Reworks.resize(m_Route.steps.size(), 0);
                        if (back > 0 && m_Reworks[back - 1] < 3 && client.Player().position.y < m_Route.steps[back - 1].at.y - 1.0f) {
                            ++m_Reworks[back - 1];
                            Log::Info("SiegeSim: bot {} route {}: no way to '{}': back to the stairs", m_Id, m_Route.name, step.name);
                            m_Step = back - 1;
                            m_StepTick = m_ProgressTick = m_Tick;
                            m_CheckTick = 0;
                            m_Casts = 0;
                            m_StairsEnd.reset();
                            m_HasPath = false;
                            m_BestDistance = 1.0e9f;
                            m_LastButtons = 0;
                            return {};
                        }
                    }
                    break;
                }
                case SiegeStep::Kind::Breach: in = Breach(client, simulation, step, gesture, done); break;
                case SiegeStep::Kind::Stairs: in = Stairs(client, simulation, step, gesture, done); break;
                }
                if (done) {
                    Checkpoint(client, step.name);
                    ++m_Step;
                    m_StepTick = m_Tick;
                    m_CheckTick = 0;
                    m_Casts = 0;
                    m_StairsEnd.reset();
                    m_Rework = false;
                    m_HasPath = false;
                    m_BestDistance = 1.0e9f;
                    m_ProgressTick = m_Tick;
                }
            } else {
                bool arrived = false;
                in = Follow(client, simulation, Centre(m_Route.sanctum), 1.5f, arrived);
            }
        }
        m_LastButtons = in.buttons;
        return in;
    }
}
