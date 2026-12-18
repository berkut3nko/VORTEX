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
#include <utility>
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
        /// What a breach takes out: voxels under this hardness (the blast below 6, the overcharged Fireball up to oak and hot
        /// iron); granite and basalt (7.5) round a breach stay. At 8 the granite lintel over R1's notch counted as left to open.
        constexpr float kBreakable = 7.0f;
        /// Mana (1/60 units) a Fireball costs (the overcharge costs no more), the margin over a price, and the ticks between spell presses: the mana
        /// the client sees is a snapshot some ticks old (a press on it was refused "no mana", which fails the bot's checks).
        constexpr uint32_t kFireballMana = 5 * 60, kManaMargin = 5 * 60, kSpellWaitTicks = 60;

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

        /// No gate's or door's body (`blocks`) on the line from `eye` to `p`: a blast that meets a portcullis carves nothing.
        bool ClearOfBlocks(const voxel::World& w, const std::vector<sim::WalkBlock>& blocks, const glm::vec3& eye, const glm::vec3& p) {
            const glm::vec3 seg = p - eye;
            for (const sim::WalkBlock& b : blocks) {
                const glm::vec3 lo = glm::vec3(w.VoxelToWorld(b.min)), hi = glm::vec3(w.VoxelToWorld(b.max));
                for (int k = 1; k < 16; ++k) {
                    const glm::vec3 q = eye + seg * (static_cast<float>(k) / 16.0f);
                    if (glm::all(glm::greaterThan(q, lo)) && glm::all(glm::lessThan(q, hi))) return false;
                }
            }
            return true;
        }

        /// The `count` colliders in `box` nearest to `eye` (every `stride`-th voxel, softer than `below`, middles at `minY` or
        /// higher), nearest first, as world points at their middles.
        std::vector<glm::vec3> NearestColliders(const sim::Simulation& simulation, const voxel::FortBox& box, const glm::vec3& eye, int stride, float below,
                                                float minY, size_t count) {
            const voxel::World& w = simulation.World();
            const glm::ivec3 a = w.WorldToVoxel(glm::dvec3(box.min)), b = w.WorldToVoxel(glm::dvec3(box.max) - glm::dvec3(0.01));
            const voxel::MaterialLibrary& m = *w.Materials();
            const double vs = static_cast<double>(w.VoxelSize());
            std::vector<std::pair<float, glm::vec3>> all;
            for (int y = a.y; y <= b.y; y += stride)
                for (int z = a.z; z <= b.z; z += stride)
                    for (int x = a.x; x <= b.x; x += stride) {
                        const uint8_t id = w.GetVoxel({x, y, z});
                        if (!sim::WalkSolid(m, id) || m.Get(voxel::kWorldPalette, id).hardness >= below) continue;
                        const glm::vec3 p(w.VoxelToWorld({x, y, z}) + glm::dvec3(0.5 * vs));
                        if (p.y >= minY) all.emplace_back(glm::length(p - eye), p);
                    }
            const auto less = [](const auto& l, const auto& r) { return l.first < r.first || (l.first == r.first && (l.second.y < r.second.y || (l.second.y == r.second.y && (l.second.z < r.second.z || (l.second.z == r.second.z && l.second.x < r.second.x))))); };
            if (all.size() > count) {
                std::nth_element(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(count), all.end(), less);
                all.resize(count);
            }
            std::sort(all.begin(), all.end(), less);
            std::vector<glm::vec3> out;
            out.reserve(all.size());
            for (const auto& [d, p] : all) out.push_back(p);
            return out;
        }
    }

    std::vector<SiegeRoute> MakeSiegeRoutes(const voxel::FortPlan& plan) {
        std::vector<SiegeRoute> out;
        if (!plan.placed || plan.wards.size() < 4) return out;
        const glm::vec3 sanctum = plan.wards[3], core = plan.wards[2], ward = plan.wards[0];
        const voxel::FortBox sanctumBox{sanctum - glm::vec3(4.5f, 0.25f, 4.5f), sanctum + glm::vec3(4.5f, 4.0f, 4.5f)};
        // The notches beside the portcullises (castle-siege.md R1: "bore G2's jamb beside each portcullis"): the ashlar
        // jambs, 1.25 m into the passage's north wall at each groove and 2.5 m along it, 2.25 m high.
        if (plan.jambs.size() < 3 || plan.wards.size() < 5) return out;
        std::vector<voxel::FortBox> doors;
        for (size_t k = 0; k < plan.closed.size(); ++k)
            if (k >= 4) doors.push_back(plan.closed[k]);   // the outer gate stands open; the portcullises are mechanisms
        const SiegeStep toSanctum{SiegeStep::Kind::Walk, "sanctum", sanctum, {}, {}};
        const SiegeStep g3Breach{SiegeStep::Kind::Breach, "G3", plan.jambs[2].behind, plan.jambs[2].box, {}};
        // The ways up from the lower ward: round G2's 2 portcullises, then round G3's.
        const auto throughG2 = [&](SiegeRoute& r) {
            r.steps.push_back({SiegeStep::Kind::Breach, "G2 outer", plan.jambs[0].behind, plan.jambs[0].box, {}});
            r.steps.push_back({SiegeStep::Kind::Breach, "G2 inner", plan.jambs[1].behind, plan.jambs[1].box, {}});
            // Out of the inner notch between the bars and the open door's leaf: a short walk, on the fine grid.
            r.steps.push_back({SiegeStep::Kind::Walk, "G2 doors", plan.jambs[1].behind, {}, {}});
            r.steps.push_back({SiegeStep::Kind::Walk, "middle ward", plan.wards[4], {}, {}});
        };
        {
            SiegeRoute r{"R1", {}, sanctumBox, plan.routes.front().start};
            r.steps.push_back({SiegeStep::Kind::Walk, "lower ward", ward, {}, {}});
            throughG2(r);
            r.steps.push_back(g3Breach);
            r.steps.push_back(toSanctum);
            r.closed = doors;
            out.push_back(std::move(r));
        }
        for (const voxel::FortRoute& route : plan.routes) {
            const std::string full = route.name;
            const std::string name = full.substr(0, full.find(' '));
            if (name == "R1") continue;
            SiegeRoute r{name, {}, sanctumBox, route.start};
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
            // R4's bore starts in the outcrop's face over the north slope (the bench walks it from inside the bore): one
            // flight of Rising Spire stairs up to its floor, out north from the face.
            if (name == "R4" && !route.open.empty()) {
                const glm::vec3 top = route.via.front(), out = route.via.back();
                r.steps.push_back({SiegeStep::Kind::Stairs, "mouth stairs", {top.x, route.open.front().min.y, top.z}, route.open.front(), out});
            }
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
            // R5's tunnel and the spirals are 1 m wide: walks under 30 m take the fine grid, so the way to the sanctum goes by
            // the plan's points in them.
            if (name == "R5")
                for (const glm::vec3& at : route.via) r.steps.push_back({SiegeStep::Kind::Walk, &at == &route.via.back() ? "undercroft" : "tunnel", at, {}, {}});
            if (glm::length(route.to - sanctum) > 1.0f) {
                r.steps.push_back({SiegeStep::Kind::Walk, "ward", route.to, {}, {}});
                // A ward under the middle one leads on through G2, one under the upper ward through G3.
                if (route.to.y < plan.wards[4].y - 1.0f) throughG2(r);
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
        Log::Info("SiegeSim: bot {} route {}: {} at {:.1f} s (mana {}, blasts {}, fireballs {}, stairs {}, deaths {}) feet ({:.1f}, {:.1f}, {:.1f})", m_Id,
                  m_Route.name, what, static_cast<double>(m_Tick - m_StartTick) / 60.0, client.Magic().mana / 60, m_Counters.blasts, m_Counters.fireballs,
                  m_Counters.stairs, m_Counters.deaths, feet.x, feet.y, feet.z);
    }

    std::vector<sim::WalkBlock> SiegePilot::Blocks(sim::Simulation& simulation, bool props) const {
        // Closed gates and doors are solid for the walk: the voxels do not hold them.
        std::vector<sim::WalkBlock> out;
        const voxel::World& w = simulation.World();
        for (const auto [e, m, t, v] : simulation.Scene().Registry().view<const scene::Mechanism, const scene::Transform, const scene::VoxelBody>().each()) {
            // Levers too: a door's bar stands in the way in (G1's held R1's body for 70 s).
            if (m.desc.kind != scene::MechanismKind::Portcullis && m.desc.kind != scene::MechanismKind::Door && m.desc.kind != scene::MechanismKind::Lever) continue;
            if (!v.model) continue;
            const glm::vec3 size = glm::vec3(v.model->Volume().Size()) * w.VoxelSize();
            const glm::vec3 a = t.current.position, b = t.current.position + t.current.rotation * size;
            out.push_back({w.WorldToVoxel(glm::dvec3(glm::min(a, b))), w.WorldToVoxel(glm::dvec3(glm::max(a, b))) + glm::ivec3(1)});
        }
        // The movable props too, half a metre and more across (the outer ward's crates held R1's body for 65 s); not rubble,
        // which has a lifetime. For the walk only: a blast that meets a crate moves it.
        for (const auto [e, t, v] : simulation.Scene().Registry().view<const scene::Transform, const scene::VoxelBody>().each()) {
            if (!props) break;
            if (!v.model || simulation.Scene().Registry().any_of<scene::Mechanism, scene::Lifetime>(e)) continue;
            const glm::ivec3 n = v.model->Volume().Size();
            if (std::max(n.x, n.z) * w.VoxelSize() < 0.5f) continue;
            glm::vec3 lo(1.0e9f), hi(-1.0e9f);
            for (int k = 0; k < 8; ++k) {
                const glm::vec3 corner = glm::vec3(k & 1 ? n.x : 0, k & 2 ? n.y : 0, k & 4 ? n.z : 0) * w.VoxelSize();
                const glm::vec3 p = t.current.position + t.current.rotation * corner;
                lo = glm::min(lo, p);
                hi = glm::max(hi, p);
            }
            out.push_back({w.WorldToVoxel(glm::dvec3(lo)), w.WorldToVoxel(glm::dvec3(hi)) + glm::ivec3(1)});
        }
        for (const voxel::FortBox& b : m_Route.closed) out.push_back({w.WorldToVoxel(glm::dvec3(b.min)), w.WorldToVoxel(glm::dvec3(b.max)) + glm::ivec3(1)});
        // A voxel wider on x and z: the walk's places are 0.5 m across and a body 0.6 m, so a path along a portcullis's end
        // pinned the body against its bars (G3's notch); more closes the notch's 1 m beside them.
        // A shot meets the bars themselves: with the margin the eye of a body beside them stands in it, and no shot is clear.
        for (sim::WalkBlock& b : out) {
            if (!props) break;
            b.min -= glm::ivec3(1, 0, 1);
            b.max += glm::ivec3(1, 0, 1);
        }
        return out;
    }

    sim::PlayerInput SiegePilot::Follow(Client& client, sim::Simulation& simulation, const glm::vec3& goal, float reach, bool& arrived, bool toNearest) {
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
            // Narrow ways (a spiral stair, a 1 m tunnel) need a finer grid: a walk under 40 m that failed is tried with cells of 0.25 m.
            // So is one that goes a long way round: past a gate's bars the cells of 0.5 m miss the notch broken beside them.
            const bool round = m_Path.found && m_Path.length > 3.0f * distance + 20.0f;
            if ((!m_Path.found || round) && distance < 40.0f) {
                sim::WalkPathSettings fine = s;
                fine.cell = 2;
                fine.climb = 4;
                fine.maxNodes = 120000;
                const glm::ivec3 c = simulation.World().WorldToVoxel(glm::dvec3(feet));
                fine.boxMin = c - glm::ivec3(320);
                fine.boxMax = c + glm::ivec3(320);
                sim::WalkPath narrow = sim::FindWalkPath(simulation.World(), *simulation.World().Materials(), feet, goal, fine, blocks);
                if (!round || (narrow.found && narrow.length < m_Path.length)) m_Path = std::move(narrow);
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
        // No way to the goal: straight at it (a fresh stair the walk does not stand on yet), or with `toNearest` (a goal in
        // the wall) to the nearest place the search reached.
        glm::vec3 next = toNearest && !m_Path.found && m_Path.expanded > 0 ? m_Path.nearest : goal;
        bool jump = false;
        // The search has no place to start from (a corner between a stair and its parapet): out of it, each way in turn.
        if (!m_Path.found && m_Path.expanded == 0 && m_Tick - m_PathTick > 30) {
            const float a = static_cast<float>((m_Tick / 30) % 8) * 0.78539816f;
            next = feet + glm::vec3(std::cos(a), 0.0f, std::sin(a)) * 2.0f;
            jump = true;
        }
        if (m_Path.found && !m_Path.points.empty()) {
            while (m_PathIndex + 1 < m_Path.points.size()) {
                const glm::vec3 p = m_Path.points[m_PathIndex];
                // Reached: under 0.45 m away in plan, or the edge of a drop it fell down (1.5 m or more above, within 1.5 m in
                // plan). A landing still under it is not: over R5's cleft that skipped the way down into the tunnel. A far
                // point on another level stays the next one: skipping those sent R3's bot from the wall walk straight at the
                // ward's floor 9 m below, into the parapet.
                const float plan = glm::length(glm::vec2(p.x - feet.x, p.z - feet.z));
                if (plan > 0.45f && (p.y - feet.y < 1.5f || plan > 1.5f)) break;
                ++m_PathIndex;
            }
            next = m_Path.points[m_PathIndex];
            jump = next.y - feet.y > 0.25f;
            // Off the walls: the walk's places are 0.5 m across and a body 0.6 m, so a path point 0.25 m from a wall or a
            // corner pinned the body there (R1's notch). Each solid voxel 0.375 m from the point, at the knees or the chest,
            // pushes it 0.1 m away (0.2 m at most); a wall on both sides pushes nothing.
            const voxel::World& w = simulation.World();
            glm::vec2 push(0.0f);
            for (int k = 0; k < 8; ++k) {
                const float a = static_cast<float>(k) * 0.78539816f;
                const glm::vec2 d(std::cos(a), std::sin(a));
                for (const float h : {0.5f, 1.25f}) {
                    const glm::vec3 probe(next.x + d.x * 0.375f, next.y + h, next.z + d.y * 0.375f);
                    if (sim::WalkSolid(*w.Materials(), w.GetVoxel(w.WorldToVoxel(glm::dvec3(probe))))) {
                        push -= d * 0.1f;
                        break;
                    }
                }
            }
            if (glm::length(push) > 0.2f) push = glm::normalize(push) * 0.2f;
            next += glm::vec3(push.x, 0.0f, push.y);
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
            // A gate's jamb names its own point: R4 comes to G3 from the side, and away from there is the gate's front.
            const bool named = glm::length(glm::vec2(step.at.x - c.x, step.at.z - c.z)) < 4.0f;
            const glm::vec3 behind = named ? step.at : glm::vec3(c.x + away.x * push, step.box.min.y, c.z + away.y * push);
            // Through the breach, not round the castle by another gate: a short walk; past a gate's bars on the fine grid.
            sim::WalkPathSettings narrow = s;
            narrow.cell = 2;
            narrow.climb = 4;
            narrow.boxMin = simulation.World().WorldToVoxel(glm::dvec3(feet)) - glm::ivec3(120);
            narrow.boxMax = narrow.boxMin + glm::ivec3(240);
            const auto walk = [&](const glm::vec3& to) {
                const float longest = 2.0f * glm::length(to - feet) + 8.0f;
                for (const sim::WalkPathSettings& grid : {s, narrow}) {
                    sim::WalkPath p = sim::FindWalkPath(simulation.World(), *simulation.World().Materials(), feet, to, grid, blocks);
                    if (p.found && p.length <= longest) return p;
                }
                return sim::WalkPath{};
            };
            const sim::WalkPath through = walk(behind);
            const bool atFound = !through.found && walk(step.at).found;
            // Back at a breach the body did not pass (the walk's 0.5 m cells pass a slot a body does not): open at half of
            // what was left, a walk through it is not enough.
            const bool walkable = !m_Rework && (through.found || atFound);
            // With no walk through it, the last tenth too, as long as a shot finds some of it.
            const bool spent = m_Rework || m_Tick - std::max(m_ShotTick, m_StepTick) > 240;
            if (left == 0 || (left * (m_Rework ? 2u : 10u) <= m_BreachStart && spent) || walkable) {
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
            m_StairsFoot.reset();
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
        // The nearest target the ray reaches: its first voxel in the box (not the wall beside it) and softer than the
        // spell's reach, with no portcullis on the line (R1's notch beside one is blasted from the passage, its far half past
        // the bars from the near half's hole). Of the 48 nearest of each kind, the blast's (under 6) from the waist up first,
        // then lower, then the bore's. With none in sight, the nearest one: the bot walks closer to it.
        // Back at a breach the body did not pass, down to 0.25 m: a stub of 0.375 m is over the body's step of 0.35 m (R1's
        // notch kept one along the passage's face).
        const float waist = feet.y + 0.75f, sill = step.box.min.y + (m_Rework ? 0.25f : 0.375f);
        const std::vector<sim::WalkBlock> blocks = Blocks(simulation, false);
        const voxel::World& world = simulation.World();
        const auto seen = [&](const glm::vec3& p, float below) {
            if (!ClearOfBlocks(world, blocks, eye, p)) return false;
            const float d = glm::length(p - eye);
            const voxel::WorldRayHit h = world.Raycast(glm::dvec3(eye), (p - eye) / d, d + 0.25f);
            if (!h.hit) return false;
            const glm::vec3 mid(world.VoxelToWorld(h.voxel) + glm::dvec3(0.5 * static_cast<double>(world.VoxelSize())));
            return Inside(step.box, mid) && world.Materials()->Get(voxel::kWorldPalette, world.GetVoxel(h.voxel)).hardness < below;
        };
        std::optional<glm::vec3> target, nearest;
        bool soft = false;
        const std::pair<float, float> kinds[] = {{6.0f, std::max(waist, sill)}, {6.0f, sill}, {kBreakable, std::max(waist, sill)}, {kBreakable, sill}};
        for (const auto& [below, minY] : kinds) {
            const std::vector<glm::vec3> near48 = NearestColliders(simulation, step.box, eye, stride, below, minY, 48);
            if (!nearest && !near48.empty()) {
                nearest = near48.front();
                soft = below < kBreakable;
            }
            for (const glm::vec3& p : near48)
                if (seen(p, below)) {
                    target = p;
                    soft = below < kBreakable;
                    break;
                }
            if (target) break;
        }
        // Nothing left over the sill, or no shot for 3 s (the nearest ones stand past a gate's bars): any that it sees, and last
        // the stub along the floor, which holds the body out of the hole.
        if (!target && (!nearest || m_Tick - std::max(m_ShotTick, m_StepTick) > 180))
            for (const float minY : {sill, step.box.min.y + 0.125f}) {
                for (const glm::vec3& p : NearestColliders(simulation, step.box, eye, stride, 6.0f, minY, 4096))
                    if (seen(p, 6.0f)) {
                        target = p;
                        soft = true;
                        break;
                    }
                if (target) break;
            }
        if (!target) target = nearest;
        // Nothing left that a blast or the bore takes over the sill (granite, a stub under it): waiting the 120 s out helps
        // no one (R4's props and its rework of breach 1 lost 360 s so).
        if (!target && m_Tick - m_StepTick > 60) {
            Log::Info("SiegeSim: bot {} route {}: '{}' has nothing left a spell takes", m_Id, m_Route.name, step.name);
            done = true;
            return {};
        }
        const float near = target ? glm::length(*target - eye) : 1.0e9f;
        // At the breach and no shot that carves for 10 s: the rest is out of reach.
        if (target && near <= 5.0f && feet.y >= step.box.min.y - 0.75f && m_Tick - std::max(m_ShotTick, m_StepTick) > 600 && !seen(*target, kBreakable)) {
            Log::Info("SiegeSim: bot {} route {}: '{}' has nothing left in reach", m_Id, m_Route.name, step.name);
            done = true;
            return {};
        }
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
        const uint8_t id = w.GetVoxel(hit.voxel);
        const float hardness = w.Materials()->Get(voxel::kWorldPalette, id).hardness;
        // A hard voxel the ray meets beside the box (the voxel of slack) is the wall round the breach, not the breach: from
        // just short of G2's inner notch the ray grazed its granite corner, and the same blast carved nothing 450 times.
        const bool wallBeside = hardness >= 6.0f && !Inside(step.box, at);
        const bool behindGate = !ClearOfBlocks(w, blocks, eye, *target);
        const bool clearShot = Inside(step.box, at, 0.125f) && !wallBeside && !behindGate;
        if (!clearShot) {
            bool arrived = false;
            const glm::vec3 closer(target->x, step.box.min.y, target->z);
            // The walk's heading, not the target's: run at a target round a corner and the body runs into the wall (R1, out
            // of G2's outer notch towards the inner one). Past a wall beside the box or round a gate, up to the target's own
            // column.
            const sim::PlayerInput move = Follow(client, simulation, closer, wallBeside || behindGate ? 0.5f : 1.25f, arrived, true);
            const bool atNearest = m_HasPath && !m_Path.found && glm::length(glm::vec2(feet.x - m_Path.nearest.x, feet.z - m_Path.nearest.z)) < 0.5f;
            if (!arrived && !atNearest) return move;
            // Standing as close as it gets: shoot whatever the ray meets first, if a blast takes it; never through a gate's
            // body (a blast on a portcullis carves nothing: 1350 of them at G2's inner bars).
            if (behindGate) return move;
        }
        const bool fresh = (m_LastButtons & (sim::PlayerButton_Cast | sim::PlayerButton_Spell)) == 0;
        const FightView& f = client.Fight();
        if (hardness < 6.0f || soft) {
            if (fresh && (f.charges > 0 || f.maxCharges == 0) && client.Player().cooldownTicks == 0) {
                in.buttons |= sim::PlayerButton_Cast;
                if (hardness < 6.0f) m_ShotTick = m_Tick;   // one at granite carves nothing
                ++m_Counters.blasts;
            }
        } else if (fresh && client.Magic().spellGap == 0 && client.Magic().mana >= kFireballMana + kManaMargin && m_Tick - m_CastTick > kSpellWaitTicks) {
            // The overcharged Fireball (spell 9 held 2 s, magic.md "The overcharge"): hold Charge, then the Spell edge. Two
            // ticks over the full charge cover a prediction a tick ahead of the server.
            static const uint32_t kOverchargeTicks = sim::SpellTable{}.chargeFullTicks + 2u;
            if (client.Player().spellCharge < kOverchargeTicks) {
                in.buttons |= sim::PlayerButton_Charge;
            } else {
                in.buttons |= sim::PlayerButton_Spell;
                in.spell = sim::kFireball;
                m_CastTick = m_Tick;
                ++m_Counters.fireballs;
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
        if (m_CheckTick == 0) {
            m_FootUnreached = false;
            m_SlantTick = 0;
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
        // Not up it in 15 s: Rising Spire's matter is gone, so from the start.
        if (m_Casts > 0 && m_Tick - m_CastTick > 900) {
            m_Casts = 0;
            m_SlantTick = 0;
            m_StairsEnd.reset();
            m_StairsFoot.reset();
            m_HasPath = false;
            return {};
        }
        // A single flight at a slant (R3's): its steps are jagged on the walk's 0.5 m places, so the walk finds no way up
        // it. The body climbs it straight: from its foot up its line, a metre ahead of where it stands on it.
        if (m_StairsFoot && m_StairsEnd && feet.y < m_StairsEnd->y - 1.0f) {
            const glm::vec3 f = m_StairsFoot->first;
            const glm::vec2 up = -m_StairsFoot->second, rel(feet.x - f.x, feet.z - f.z);
            const float along = glm::dot(rel, up), across = glm::dot(rel, glm::vec2(-up.y, up.x));
            // On it: on its line and no more than a step under its surface there. Else back to a metre before its foot.
            const bool onIt = along > -1.25f && std::abs(across) < 0.6f && feet.y > f.y + 0.75f * std::max(along, 0.0f) - 0.5f;
            if (onIt) {
                sim::PlayerInput in;
                const glm::vec2 aim = glm::vec2(f.x, f.z) + up * (std::max(along, 0.0f) + 1.0f);
                Face(feet, {aim.x, feet.y, aim.y}, in);
                in.moveZ = 127;
                return in;
            }
            const glm::vec2 before = glm::vec2(f.x, f.z) - up * 1.0f;
            if (glm::length(glm::vec2(feet.x, feet.z) - before) > 0.3f) {
                sim::PlayerInput in;
                bool arrived = false;
                // Short and in the open: straight to it when the walk finds no way (the flight beside it is jagged).
                in = Follow(client, simulation, {before.x, f.y, before.y}, 0.3f, arrived, true);
                if (!m_Path.found) {
                    in = {};
                    Face(feet, {before.x, feet.y, before.y}, in);
                    in.moveZ = 64;
                }
                if (!arrived) return in;
            }
            sim::PlayerInput in;
            Face(feet, {f.x + up.x * 2.0f, feet.y, f.z + up.y * 2.0f}, in);
            in.moveZ = 127;
            return in;
        }
        if (m_StairsEnd && feet.y < m_StairsEnd->y - 1.0f) {
            bool arrived = false;
            const sim::PlayerInput in = Follow(client, simulation, *m_StairsEnd + glm::vec3(0.0f, 2.0f, 0.0f), 0.75f, arrived);
            if (!arrived && !(m_HasPath && !m_Path.found && m_Tick - m_CastTick > 180)) return in;
            if (!arrived) m_StairsEnd.reset();
        }
        // The foot: out from the top along the bench's stair, where the ground lies a stair's run under it (0.375 m up a
        // 0.5 m step: 4 / 3 of the rise out); one cast rises at most 6 m (16 steps), the next goes on from its top.
        glm::vec2 dir = glm::normalize(glm::vec2(step.from.x - step.at.x, step.from.z - step.at.z));
        sim::WalkPathSettings fs;
        fs.drop = 120;
        glm::vec3 foot = feet;
        bool footFound = false;
        // Start from where it stands when it already climbed part of the way (a second cast from the first's top).
        const float startD = m_Casts > 0 ? std::max(0.0f, glm::dot(glm::vec2(feet.x - step.at.x, feet.z - step.at.z), dir)) : 30.0f;
        for (float d = 0.5f; d <= 30.0f && !footFound && !m_StairsFoot; d += 0.25f) {
            const glm::vec3 p(step.at.x + dir.x * d, step.at.y, step.at.z + dir.y * d);
            const std::optional<int> f = sim::StandingFloor(w, m, p, fs);
            if (!f) continue;
            const float fy = static_cast<float>(*f) * w.VoxelSize();
            // The whole rise's run and 0.5 m more for each flight of 6 m, so that the flights, climbed in turn, end at the top.
            const float rise = step.at.y - fy;
            const float flights = std::ceil(std::max(rise, 0.0f) / 6.0f);
            // The first foot was on a ledge (over R4's cellar): one on the bot's own floor, as close as the steps allow.
            if (m_FootUnreached && fy > feet.y + 1.0f) continue;
            const float spare = m_FootUnreached ? 0.25f : 0.5f * flights + 0.5f;
            if (d >= rise * 4.0f / 3.0f + spare || d >= startD) {
                foot = {p.x, fy, p.z};
                footFound = true;
            }
        }
        // No room straight out (R3's strip under the east wall is 3 m wide and the wall walk 8.8 m over it): one flight of
        // up to 9.375 m (25 steps, 15.6 m along its slope; Rising Spire draws 16 m) from a foot round the top, with ground
        // under its first step and its whole run clear (1 m wide, 2 m of head room over each step).
        // So too where the hill falls away from the wall: straight out the flights are more than 2 and the first is gone
        // before the last stands, while the ground at the wall's foot lies one flight under the top.
        float most = 6.0f;
        const bool manyFlights = footFound && step.at.y - foot.y > 9.0f;
        // Once in 2 s: a search that finds none tries every degree.
        if ((!footFound || manyFlights) && m_Casts == 0 && !m_StairsFoot && (m_SlantTick == 0 || m_Tick - m_SlantTick > 120)) {
            m_SlantTick = m_Tick;
            const auto clear = [&](const glm::vec3& f, const glm::vec2& d, float rise) {
                const glm::vec2 across(-d.y, d.x);
                const int steps = static_cast<int>(std::ceil(rise / 0.375f));
                // The body's way onto it too: a metre before its foot up to its first step, on the ground (R3's first
                // flight met the tower's plinth beside its foot and held the body there for 90 s).
                for (float b = -0.75f; b <= 0.5f; b += 0.25f)
                    for (const float a : {-0.25f, 0.0f, 0.25f})   // the body is 0.6 m wide
                        for (float y = 0.3125f; y < 1.875f; y += 0.125f) {   // over a step's height: the ground may rise a voxel
                            const glm::vec2 q = glm::vec2(f.x, f.z) - d * b + across * a;
                            if (sim::WalkSolid(m, w.GetVoxel(w.WorldToVoxel(glm::dvec3(q.x, f.y + y, q.y))))) return false;
                        }
                for (int i = 0; i < steps; ++i)
                    for (const float a : {-0.2f, 0.0f, 0.2f})
                        for (float y = 0.0625f; y < 2.0f; y += 0.125f) {
                            const glm::vec2 q = glm::vec2(f.x, f.z) - d * (0.5f * static_cast<float>(i) + 0.75f) + across * a;
                            const glm::vec3 p(q.x, f.y + 0.375f * static_cast<float>(i + 1) + y, q.y);
                            if (sim::WalkSolid(m, w.GetVoxel(w.WorldToVoxel(glm::dvec3(p))))) return false;
                        }
                return true;
            };
            // Every degree, from the bench's heading out; the top anywhere along 1 m either side of the bench's (R3's flight
            // passes G5's tower by centimetres). The foot must be one the bot walks to: not in a ward over the wall.
            const float base = std::atan2(dir.y, dir.x);
            const glm::vec2 side(-dir.y, dir.x);
            sim::WalkPathSettings ws;
            ws.reach = 1.0f;
            ws.maxNodes = 20000;
            const std::vector<sim::WalkBlock> walkBlocks = Blocks(simulation);
            for (int k = 0; k <= 360 && !m_StairsFoot; ++k) {
                const float turn = static_cast<float>((k + 1) / 2) * (k % 2 == 1 ? 1.0f : -1.0f) * (glm::pi<float>() / 180.0f);
                const glm::vec2 d(std::cos(base + turn), std::sin(base + turn));
                for (const float shift : {0.0f, -0.5f, 0.5f, -1.0f, 1.0f}) {
                    const glm::vec3 top(step.at.x + side.x * shift, step.at.y, step.at.z + side.y * shift);
                    for (float r = 6.0f; r <= 14.0f && !m_StairsFoot; r += 0.125f) {
                        const glm::vec3 p(top.x + d.x * r, top.y, top.z + d.y * r);
                        const std::optional<int> f = sim::StandingFloor(w, m, p, fs);
                        if (!f) continue;
                        const float fy = static_cast<float>(*f) * w.VoxelSize();
                        const float rise = top.y + 0.25f - fy;
                        if (rise < 1.0f || rise > 9.375f) continue;
                        // The run's 0.5 m steps from 0.5 m ahead of the foot to the top's edge.
                        const float need = std::ceil(rise / 0.375f) * 0.5f + 0.5f;
                        if (r < need || r > need + 0.5f) continue;
                        if (!clear({p.x, fy, p.z}, d, rise)) continue;
                        if (!sim::FindWalkPath(w, m, feet, {p.x, fy, p.z}, ws, walkBlocks).found) continue;
                        m_StairsFoot = std::pair{glm::vec3(p.x, fy, p.z), d};
                    }
                    if (m_StairsFoot) break;
                }
            }
            if (m_StairsFoot)
                Log::Info("SiegeSim: bot {} route {}: one flight to ({:.1f}, {:.1f}, {:.1f}) from ({:.1f}, {:.1f}, {:.1f})", m_Id, m_Route.name, step.at.x,
                          step.at.y, step.at.z, m_StairsFoot->first.x, m_StairsFoot->first.y, m_StairsFoot->first.z);
        }
        if (m_StairsFoot) {
            foot = m_StairsFoot->first;
            dir = m_StairsFoot->second;
            most = 9.375f;
            footFound = true;
        }
        if (!footFound) {
            done = true;
            return {};
        }
        bool arrived = false;
        sim::PlayerInput in = Follow(client, simulation, foot, 0.75f, arrived);
        // No way to the foot straight out (a ledge over R4's cellar): another foot.
        if (!arrived && m_Casts == 0 && !m_StairsFoot && !m_FootUnreached && m_HasPath && !m_Path.found && m_Tick - m_PathTick > 60) {
            m_FootUnreached = true;
            m_HasPath = false;
            return {};
        }
        // A foot found on the last stairs, which are gone since: another one.
        if (!arrived && m_Casts == 0 && m_StairsFoot && !m_Path.found && m_Tick - m_PathTick > 60) {
            m_StairsFoot.reset();
            m_HasPath = false;
            return {};
        }
        if (!arrived) return in;
        // At the foot: a Rise gesture from the ground ahead up to the top (16 steps at most), points 1.5 m apart.
        in = {};
        Face(feet, step.at, in);
        // A first flight starts 0.5 m ahead on the ground; a later one on the step it stands on (0.5 m ahead of the last
        // flight's top is air: the server refuses a stair with no ground under its start).
        const float ahead = m_Casts == 0 ? 0.5f : 0.0f;
        const glm::vec3 s(foot.x - dir.x * ahead, foot.y + 0.0625f, foot.z - dir.y * ahead);
        const float rise = std::min(step.at.y + 0.25f - s.y, most);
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
                // No step closer for 10 s and no cast just past a breach (a walk, or the walk to the next breach): its slot passes
                // the walk's cells but not the body (R1's notch beside G2's outer portcullis). Back to it, at most 3 times
                // (castle-siege.md "As built", the bots).
                if (step.kind != SiegeStep::Kind::Stairs && m_Step > 0 && m_Route.steps[m_Step - 1].kind == SiegeStep::Kind::Breach) {
                    const glm::vec3 feet = client.Player().position;
                    const float left = glm::length(feet - (step.kind == SiegeStep::Kind::Walk ? step.at : Centre(step.box)));
                    if (m_AdvanceTick < m_StepTick || left < m_AdvanceBest - 0.5f || (m_LastButtons & (sim::PlayerButton_Cast | sim::PlayerButton_Spell)) != 0) {
                        m_AdvanceTick = m_Tick;
                        m_AdvanceBest = left;
                    }
                    m_Reworks.resize(m_Route.steps.size(), 0);
                    const voxel::FortBox& box = m_Route.steps[m_Step - 1].box;
                    const glm::vec3 nearest = glm::clamp(feet, box.min, box.max);
                    if (m_Tick - m_AdvanceTick > 600 && m_Reworks[m_Step - 1] < 3 && glm::length(feet - nearest) < 3.0f) {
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
                switch (step.kind) {
                case SiegeStep::Kind::Walk: {
                    in = Follow(client, simulation, step.at, 1.5f, done);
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
                            m_StairsFoot.reset();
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
                    m_StairsFoot.reset();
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
        // Pinned: a press to move and the feet less than 10 cm on in a second (a corner of a stair, a portcullis's groove). The
        // walk's own replan finds the same way from there, so the body tries to get free: a step to one side, the side
        // changed each second, and a jump. Which corner pins a body follows from centimetres of its way there, and those
        // differ from one machine to the next.
        const glm::vec3 feet = client.Player().position;
        if (m_Defend || dead || (in.moveX == 0 && in.moveZ == 0)) {
            m_MoveTick = m_Tick;
            m_MoveFeet = feet;
            m_Pinned = 0;
        } else if (m_Tick - m_MoveTick >= 60) {
            m_Pinned = glm::length(feet - m_MoveFeet) < 0.1f ? m_Pinned + 1 : 0;
            m_MoveTick = m_Tick;
            m_MoveFeet = feet;
        }
        if (m_Pinned > 0 && (in.moveX != 0 || in.moveZ != 0)) {
            in.moveX = m_Pinned % 2 == 1 ? 127 : -127;
            if (client.Player().OnGround() && (m_LastButtons & sim::PlayerButton_Jump) == 0) in.buttons |= sim::PlayerButton_Jump;
        }
        m_LastButtons = in.buttons;
        return in;
    }
}
