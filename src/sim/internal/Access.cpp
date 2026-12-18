module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstdint>
#include <deque>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.math;
import vortex.physics;
import vortex.voxel;
import vortex.scene;

// The access check (docs/design/mechanisms.md "The access check").
namespace vortex::sim {

    const char* ToString(AccessFaultKind kind) {
        switch (kind) {
            case AccessFaultKind::NoWay: return "no way to it";
            case AccessFaultKind::NotPicked: return "the look ray does not pick it";
            case AccessFaultKind::Refused: return "its use is refused";
            case AccessFaultKind::NotMoved: return "its use does not move what it should";
            case AccessFaultKind::WayShut: return "open, and no body walks through";
            case AccessFaultKind::WayOpen: return "shut, and a body walks through";
            case AccessFaultKind::LockedOut: return "shut, and one side has no way to open it";
            case AccessFaultKind::ShutIn: return "no way out with everything shut";
            case AccessFaultKind::RoomUnreached: return "no way into it";
            case AccessFaultKind::Stuck: return "a player does not walk the way to it";
            case AccessFaultKind::StaleException: return "an exception that excuses nothing";
        }
        return "unknown";
    }

    namespace {
        constexpr std::string_view kLeverOf = "lever of the ";
        constexpr int kOtherWays = 60;           // steps banned for one place before the check gives up
        constexpr uint32_t kSettleTicks = 600;   // longer than any gate's travel and every busy rule

        /// A body's voxels where they stand now: a walk meets them.
        struct PosedBlock {
            MechanismPose pose;
            const voxel::VoxelVolume* volume = nullptr;
            glm::ivec3 min{0}, max{0};   ///< its world bounds, voxels
        };

        glm::vec3 Corner(const glm::ivec3& size, int k) {
            return glm::vec3((k & 1) != 0 ? size.x : 0, (k & 2) != 0 ? size.y : 0, (k & 4) != 0 ? size.z : 0);
        }

        constexpr float kThinner = 0.05f;   // metres
        constexpr int kPart = 8;   ///< a place's height counts in eighths of a voxel

        constexpr int kCell = 2;   ///< voxels between two places over open ground

        /// A standing place: the voxel corner under the player's axis, and the height at which the feet rest there.
        struct Place {
            int x = 0, z = 0, h = 0;
            uint64_t from = 0;   ///< the key of the place that the walk came from (its own: a start)
        };
        uint64_t PlaceKey(const Place& p) {
            return (static_cast<uint64_t>(static_cast<uint32_t>(p.x) & 0x1fffffu) << 43) |
                   (static_cast<uint64_t>(static_cast<uint32_t>(p.z) & 0x1fffffu) << 22) | static_cast<uint64_t>(static_cast<uint32_t>(p.h) & 0x3fffffu);
        }
        int CellOf(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

        using Places = std::unordered_map<uint64_t, Place>;

        /// The ground of the check: the terrain's standing places are kept, the bodies are asked on every flood.
        class Ground {
        public:
            Ground(const Simulation& simulation, const AccessSettings& settings)
                : m_World(simulation.World()), m_Materials(*simulation.World().Materials()), m_S(settings),
                  m_Vs(static_cast<double>(simulation.World().VoxelSize())) {
                // The flood is a little thinner than the player: on a narrow spiral stair the free band is about 1 voxel, and a
                // cell of the grid must meet it. AccessChecker::Arrives walks every way with the real player.
                const double r = static_cast<double>(settings.tuning.radius - kThinner) / m_Vs;
                m_Height = static_cast<double>(settings.tuning.height) / m_Vs;
                m_Step = static_cast<double>(settings.tuning.stepHeight) / m_Vs;
                const int n = static_cast<int>(std::ceil(r));
                for (int z = -n - 1; z <= n; ++z)
                    for (int x = -n - 1; x <= n; ++x) {
                        const auto gap = [](int v) { return std::max({v, -v - 1, 0}) * 1.0; };
                        const double d = std::sqrt(gap(x) * gap(x) + gap(z) * gap(z));
                        if (d < r) m_Foot.push_back({x, z, r - std::sqrt(r * r - d * d), d < 0.01});
                    }
                m_Reach = n + 1;
            }

            /// The bodies, and for each column of kBucket voxels the bodies that a place in it can meet.
            void SetBlocks(std::vector<PosedBlock> blocks) {
                m_Blocks = std::move(blocks);
                m_Buckets.clear();
                for (size_t i = 0; i < m_Blocks.size(); ++i) {
                    const PosedBlock& b = m_Blocks[i];
                    // A place's neighbours are at most a cell away: a place whose bucket holds no body has none near them.
                    const int margin = m_Reach + kCell;
                    for (int bz = CellOf(b.min.z - margin, kBucket); bz <= CellOf(b.max.z + margin, kBucket); ++bz)
                        for (int bx = CellOf(b.min.x - margin, kBucket); bx <= CellOf(b.max.x + margin, kBucket); ++bx)
                            m_Buckets[BucketKey(bx, bz)].push_back(static_cast<uint32_t>(i));
                }
            }

            glm::vec3 Feet(const Place& p) const {
                return glm::vec3(glm::dvec3(p.x, static_cast<double>(p.h) / kPart, p.z) * m_Vs);
            }

            /// The places within `radius` cells of `at` at about its height.
            std::vector<Place> Near(const glm::vec3& at, int radius) {
                const glm::ivec3 v = m_World.WorldToVoxel(glm::dvec3(at));
                std::vector<Place> out;
                for (int dz = -radius; dz <= radius; ++dz)
                    for (int dx = -radius; dx <= radius; ++dx) {
                        const int x = (CellOf(v.x + 1, kCell) + dx) * kCell, z = (CellOf(v.z + 1, kCell) + dz) * kCell;
                        if (const std::optional<int> h = Rest(x, z, (v.y + 1) * kPart); h) out.push_back({x, z, *h});
                    }
                return out;
            }

            /// Every place that a walk reaches from `starts`, inside the box [lo, hi) of voxels.
            Places Flood(std::span<const Place> starts, const glm::ivec3& lo, const glm::ivec3& hi) {
                Places out;
                // A flood of the whole box comes back to about the same size: no rehash on the way.
                if (glm::all(glm::equal(lo, m_LargestLo)) && glm::all(glm::equal(hi, m_LargestHi))) out.reserve(m_Largest);
                std::deque<Place> open;
                for (Place p : starts) {
                    p.from = PlaceKey(p);
                    if (out.emplace(p.from, p).second) open.push_back(p);
                }
                constexpr int kDx[8] = {1, -1, 0, 0, 1, 1, -1, -1}, kDz[8] = {0, 0, 1, -1, 1, -1, 1, -1};
                while (!open.empty()) {
                    const Place n = open.front();
                    open.pop_front();
                    // Where no body is near, the rest heights round the place are the terrain's alone, and are kept.
                    Around* around = m_Buckets.contains(BucketKey(CellOf(n.x, kBucket), CellOf(n.z, kBucket))) ? nullptr : &m_Around[PlaceKey({n.x, n.z, n.h})];
                    // Over open ground the walk takes steps of a whole cell; beside a wall it takes single voxels too, so it finds
                    // the middle of a narrow stair.
                    const bool onGrid = (n.x % kCell) == 0 && (n.z % kCell) == 0;
                    bool narrow = false;
                    const auto steps = [&](int length) {
                        bool side[4] = {};
                        for (int k = 0; k < 8; ++k) {
                            const int x = n.x + kDx[k] * length, z = n.z + kDz[k] * length;
                            if (x < lo.x || z < lo.z || x >= hi.x || z >= hi.z) continue;
                            // A diagonal only past a standing orthogonal.
                            if (k >= 4 && !side[kDx[k] > 0 ? 0 : 1] && !side[kDz[k] > 0 ? 2 : 3]) continue;
                            const int j = k + (length == 1 ? 8 : 0);
                            std::optional<int> h;
                            if (!around) h = Rest(x, z, n.h);
                            else if ((around->known & (1u << j)) != 0) {
                                if (around->h[j] != kNoRest) h = around->h[j];
                            } else {
                                h = Rest(x, z, n.h);
                                around->known |= 1u << j;
                                around->h[j] = h.value_or(kNoRest);
                            }
                            if (k < 4) {
                                side[k] = h.has_value();
                                narrow = narrow || !h;
                            }
                            if (!h || *h < lo.y * kPart || *h >= hi.y * kPart) continue;
                            if (!onGrid && (length > 1 || (!narrow && ((x % kCell) != 0 || (z % kCell) != 0)))) continue;
                            const Place p{x, z, *h, PlaceKey(n)};
                            const uint64_t key = PlaceKey(p);
                            if (m_Banned.contains({p.from, key}) || (*h > n.h + kPart / 2 && m_NoClimb.contains(key))) continue;
                            if (out.emplace(key, p).second) open.push_back(p);
                        }
                    };
                    steps(kCell);
                    if (!onGrid || narrow) steps(1);
                }
                if (out.size() > m_Largest) {
                    m_Largest = out.size();
                    m_LargestLo = lo;
                    m_LargestHi = hi;
                }
                return out;
            }

            /// A real player did not get from `a` to `b`: no later flood goes there that way.
            void Ban(const Place& a, const Place& b) {
                if (b.h > a.h + kPart / 2) m_NoClimb.insert(PlaceKey(b));
                else m_Banned.insert({PlaceKey(a), PlaceKey(b)});
            }

        private:
            bool SolidBlock(const glm::ivec3& v) const {
                for (const PosedBlock* b : m_Close) {
                    if (glm::any(glm::lessThan(v, b->min)) || glm::any(glm::greaterThanEqual(v, b->max))) continue;
                    const glm::dvec3 p = (glm::dvec3(v) + 0.5) * m_Vs - b->pose.position;
                    const glm::vec3 local = glm::conjugate(b->pose.rotation) * glm::vec3(p / m_Vs);
                    if (b->volume->Get(glm::ivec3(glm::floor(local))) != 0) return true;
                }
                return false;
            }

            /// The height at which a capsule that comes from the height `from` rests over a voxel corner: the highest point
            /// that its round end meets, at most a step up and `drop` down. No value: a wall, a low ceiling or no floor.
            template <typename Solid>
            std::optional<int> RestOn(int x0, int z0, int from, const Solid& solid) const {
                const double start = static_cast<double>(from) / kPart;
                double rest = start - m_S.drop - 1.0, middle = rest;
                for (const Foot& f : m_Foot) {
                    const int top = static_cast<int>(std::floor(start + m_Step + f.round + 1.0e-6));   // a floor up to here is a step
                    if (solid(glm::ivec3(x0 + f.x, top, z0 + f.z))) return std::nullopt;
                    for (int y = top - 1; y >= start - m_S.drop - 2.0 && y + 1 > (f.middle ? middle : rest + f.round); --y) {
                        if (!solid(glm::ivec3(x0 + f.x, y, z0 + f.z))) continue;
                        rest = std::max(rest, y + 1 - f.round);
                        if (f.middle) middle = std::max(middle, y + 1.0);
                        break;
                    }
                }
                if (rest < start - m_S.drop) return std::nullopt;
                // Only its rim holds it (it stands on an edge): it may go down from there, not up to there.
                if (middle < rest - m_Step - 0.5 && rest > start + 0.5) return std::nullopt;
                for (const Foot& f : m_Foot)
                    for (int y = static_cast<int>(std::floor(start + m_Step + f.round + 1.0e-6)); y < rest + m_Height - f.round - 1.0e-6; ++y)
                        if (solid(glm::ivec3(x0 + f.x, y, z0 + f.z))) return std::nullopt;
                return static_cast<int>(std::lround(rest * kPart));
            }

            std::optional<int> Rest(int x0, int z0, int from) {
                const auto terrain = [this](const glm::ivec3& v) { return WalkSolid(m_Materials, m_World.GetVoxel(v)); };
                const double y = static_cast<double>(from) / kPart;
                m_Close.clear();
                const auto bucket = m_Buckets.find(BucketKey(CellOf(x0, kBucket), CellOf(z0, kBucket)));
                for (const uint32_t i : bucket != m_Buckets.end() ? std::span<const uint32_t>(bucket->second) : std::span<const uint32_t>())
                    if (const PosedBlock& b = m_Blocks[i]; b.min.x < x0 + m_Reach && b.max.x > x0 - m_Reach && b.min.z < z0 + m_Reach && b.max.z > z0 - m_Reach &&
                        b.min.y < y + m_Step + m_Height + 1.0 && b.max.y > y - m_S.drop - 2.0)
                        m_Close.push_back(&b);
                if (!m_Close.empty()) return RestOn(x0, z0, from, [&](const glm::ivec3& v) { return SolidBlock(v) || terrain(v); });
                const uint64_t key = PlaceKey({x0, z0, from});
                if (const auto it = m_Rest.find(key); it != m_Rest.end()) return it->second;
                return m_Rest[key] = RestOn(x0, z0, from, terrain);
            }

            static constexpr int kBucket = 16;   ///< voxels
            static constexpr int32_t kNoRest = INT32_MIN;
            /// A place's 16 neighbours (8 directions, a cell and a voxel away) where no body is near: their rest heights.
            struct Around {
                uint32_t known = 0;
                std::array<int32_t, 16> h{};
            };
            static uint64_t BucketKey(int bx, int bz) { return (static_cast<uint64_t>(static_cast<uint32_t>(bx)) << 32) | static_cast<uint32_t>(bz); }

            struct Foot {
                int x, z;       ///< a voxel of the footprint
                double round;   ///< voxels that the capsule's round end is higher there than its lowest point
                bool middle;    ///< under its axis
            };
            const voxel::World& m_World;
            const voxel::MaterialLibrary& m_Materials;
            AccessSettings m_S;
            std::vector<Foot> m_Foot;
            int m_Reach = 0;
            double m_Vs, m_Height = 0.0, m_Step = 0.0;
            std::vector<PosedBlock> m_Blocks;
            std::unordered_map<uint64_t, std::vector<uint32_t>> m_Buckets;
            std::unordered_map<uint64_t, Around> m_Around;
            size_t m_Largest = 0;
            glm::ivec3 m_LargestLo{0}, m_LargestHi{0};
            std::vector<const PosedBlock*> m_Close;
            std::unordered_map<uint64_t, std::optional<int>> m_Rest;
            std::set<std::pair<uint64_t, uint64_t>> m_Banned;
            std::set<uint64_t> m_NoClimb;
        };

        class AccessChecker {
        public:
            AccessChecker(Simulation& simulation, std::span<const AccessDevice> devices, std::span<const glm::vec3> publicPlaces,
                          std::span<const AccessPlace> rooms, const AccessSettings& settings)
                : m_Sim(simulation), m_Devices(devices), m_Public(publicPlaces), m_Rooms(rooms), m_S(settings), m_Ground(simulation, settings),
                  m_Vs(static_cast<double>(simulation.World().VoxelSize())), m_Tick(simulation.Tick() + 3 * kSettleTicks) {}

            AccessReport Run() {
                m_Report.devices = static_cast<uint32_t>(m_Devices.size());
                m_Report.places = static_cast<uint32_t>(m_Rooms.size());
                AsItStands();
                ShutOneByOne();
                EverythingShut();
                m_Report.banned = m_Banned;
                return std::move(m_Report);
            }

        private:
            struct Pick {
                uint32_t places = 0;   ///< standing places from which the look ray picks the device
                uint32_t near = 0;     ///< standing places with the device in reach
                bool found = false;
                Place place;           ///< the nearest one that picks it
                glm::dvec3 eye{0.0};
                std::string other;     ///< what the ray picks instead
            };
            struct Sides {
                std::vector<Place> a, b;
                glm::ivec3 lo{0}, hi{0};
                glm::vec3 middle{0.0f};
            };
            using State = std::vector<std::pair<scene::Entity, scene::MechanismTrack>>;

            const scene::Mechanism* Get(scene::Entity e) const {
                return e != scene::kNoEntity && m_Sim.Scene().IsValid(e) ? m_Sim.Scene().TryGet<scene::Mechanism>(e) : nullptr;
            }

            std::string NameOf(scene::Entity e) const {
                for (const AccessDevice& d : m_Devices)
                    if (d.entity == e) return d.name;
                // A gate is named by the lever that runs it.
                for (const AccessDevice& d : m_Devices)
                    if (const scene::Mechanism* m = Get(d.entity); m && m->linked == e) return d.name.rfind(kLeverOf, 0) == 0 ? d.name.substr(kLeverOf.size()) : "the gate of " + d.name;
                return "a body";
            }

            void Fault(AccessFaultKind kind, const std::string& device, std::string detail, const glm::vec3& at) {
                for (const AccessFault& f : m_Report.faults)
                    if (f.kind == kind && f.device == device && glm::length(f.at - at) < 1.0f) return;
                m_Report.faults.push_back({kind, device, std::move(detail), at});
            }

            /// Every voxel body where it stands at m_Tick.
            void Pose() {
                std::vector<PosedBlock> blocks;
                for (const auto [e, voxels, transform] : m_Sim.Scene().Registry().view<const scene::VoxelBody, const scene::Transform>().each()) {
                    if (!voxels.model) continue;
                    PosedBlock b;
                    b.volume = &voxels.model->Volume();
                    if (const scene::Mechanism* m = Get(e); m && m->track.count > 0) b.pose = PoseAt(*m, PositionAt(*m, m_Tick), static_cast<float>(m_Vs));
                    else b.pose = {glm::dvec3(transform.current.position), transform.current.rotation};
                    glm::dvec3 lo(1.0e30), hi(-1.0e30);
                    for (int k = 0; k < 8; ++k) {
                        const glm::dvec3 p = b.pose.position + glm::dvec3(b.pose.rotation * (Corner(b.volume->Size(), k) * static_cast<float>(m_Vs)));
                        lo = glm::min(lo, p);
                        hi = glm::max(hi, p);
                    }
                    b.min = glm::ivec3(glm::floor(lo / m_Vs + 1.0e-3));
                    b.max = glm::ivec3(glm::ceil(hi / m_Vs - 1.0e-3));
                    blocks.push_back(b);
                }
                m_Ground.SetBlocks(std::move(blocks));
            }

            Places FromPublic() {
                std::vector<Place> starts;
                for (const glm::vec3& p : m_Public)
                    for (const Place& s : m_Ground.Near(p, 1)) starts.push_back(s);
                return m_Ground.Flood(starts, m_S.boxMin, m_S.boxMax);
            }

            std::string Nearest(const Places& places, const glm::vec3& at) const {
                glm::vec3 best(0.0f);
                float nearest = 1.0e30f;
                for (const auto& [key, p] : places) {
                    const glm::vec3 f = m_Ground.Feet(p);
                    const float d = glm::length(f - at);
                    if (d < nearest || (d == nearest && (f.x < best.x || (f.x == best.x && f.z < best.z)))) {
                        nearest = d;
                        best = f;
                    }
                }
                return std::format("({:.1f}, {:.1f}, {:.1f})", best.x, best.y, best.z);
            }

            /// The length of the flood's way to `goal` and a point of it every 12 m.
            std::string WayOfWalk(const Places& places, const Place& goal) const {
                std::vector<glm::vec3> way;
                for (uint64_t key = PlaceKey(goal);;) {
                    const auto it = places.find(key);
                    if (it == places.end()) break;
                    way.push_back(m_Ground.Feet(it->second));
                    if (it->second.from == key) break;
                    key = it->second.from;
                }
                std::reverse(way.begin(), way.end());
                float length = 0.0f, next = 0.0f;
                std::string points;
                for (size_t i = 0; i < way.size(); ++i) {
                    if (i > 0) length += glm::length(way[i] - way[i - 1]);
                    if (length < next && i + 1 < way.size()) continue;
                    points += std::format(" ({:.0f}, {:.0f}, {:.0f})", way[i].x, way[i].y, way[i].z);
                    next += 12.0f;
                }
                return std::format("{:.0f} m:{}", length, points);
            }

            /// A real player (StepPlayer, no jump) goes the way to `goal` that the flood found. Where it stops, the step is banned
            /// and `detail` says where; the caller floods again. The first steps of a way that a player walked before are left out.
            bool Walk(const Places& places, const Place& goal, std::string& detail) {
                std::vector<glm::vec3> way;
                std::vector<Place> steps;
                for (uint64_t key = PlaceKey(goal);;) {
                    const auto it = places.find(key);
                    if (it == places.end()) break;
                    way.push_back(m_Ground.Feet(it->second));
                    steps.push_back(it->second);
                    if (it->second.from == key) break;
                    key = it->second.from;
                }
                std::reverse(way.begin(), way.end());
                std::reverse(steps.begin(), steps.end());
                const auto step = [&steps](size_t i) { return std::pair(PlaceKey(steps[i]), PlaceKey(steps[i + 1])); };
                size_t known = 0;
                while (known + 1 < steps.size() && m_Walked.contains(step(known))) ++known;
                if (known + 1 >= steps.size()) return true;
                constexpr size_t kAgain = 8;   // it comes to the first new step at a run
                known -= std::min(known, kAgain);
                steps.erase(steps.begin(), steps.begin() + static_cast<std::ptrdiff_t>(known));
                way.erase(way.begin(), way.begin() + static_cast<std::ptrdiff_t>(known));
                PlayerState state;
                state.position = way.front() + glm::vec3(0.0f, 0.05f, 0.0f);
                const physics::CharacterId body = m_Sim.Physics().CreateCharacter(PlayerCharacterDesc(state.position, m_S.tuning));
                constexpr float kNear = 0.25f;
                constexpr int kStuckTicks = 240;
                size_t at = 0;
                for (int still = 0; at < way.size() && still < kStuckTicks; ++still) {
                    glm::vec3 d = way[at] - state.position;
                    float flat = std::sqrt(d.x * d.x + d.z * d.z);
                    if (flat < kNear && std::abs(d.y) < 0.6f) {
                        ++at;
                        still = 0;
                        continue;
                    }
                    // As a player does, it looks a little ahead and runs; where that fails, it goes from point to point.
                    if (still < kStuckTicks / 2) {
                        d = way[std::min(at + 2, way.size() - 1)] - state.position;
                        flat = std::sqrt(d.x * d.x + d.z * d.z);
                    }
                    PlayerInput input;
                    input.yaw = QuantizeYaw(std::atan2(-d.x, -d.z));
                    input.moveZ = static_cast<int8_t>(std::clamp(flat * 256.0f, 24.0f, 127.0f));
                    const math::AABB reach = PlayerReach(state.position, m_S.tuning);
                    m_Sim.Terrain().FlushBox(reach);
                    PoseMechanisms(m_Sim, m_Tick, reach);
                    PushOutOfMechanisms(m_Sim, m_Tick, state, body, m_S.tuning);
                    StepPlayer(m_Sim.Physics(), m_Sim.Terrain(), body, state, input, m_S.tuning, PlayArea{}, m_Sim.FixedTimeStep());
                }
                m_Sim.Physics().DestroyCharacter(body);
                for (size_t i = 0; i + 1 < at; ++i) m_Walked.insert(step(i));
                if (at == way.size()) return true;
                const glm::vec3 p = state.position;
                detail = std::format("{} of {} steps, then ({:.2f}, {:.2f}, {:.2f}) and not ({:.2f}, {:.2f}, {:.2f})", at, way.size(), p.x, p.y, p.z, way[at].x,
                                     way[at].y, way[at].z);
                m_Ground.Ban(steps[at > 0 ? at - 1 : 0], steps[at]);
                ++m_Banned;
                return false;
            }

            /// Walks to `goal`; after each stop the ways are found anew (`all`), and `find` chooses the goal again.
            template <typename Find>
            bool Arrives(Places& all, Place& goal, const Find& find, std::string& detail) {
                for (int k = 0; k < kOtherWays; ++k) {
                    if (Walk(all, goal, detail)) return true;
                    all = FromPublic();
                    if (!find(goal)) return false;
                }
                return false;
            }

            /// The points of a device's use box that a look may aim at, its middle first.
            std::vector<glm::dvec3> AimPoints(scene::Entity e) const {
                std::vector<glm::dvec3> out;
                if (!m_Sim.Scene().IsValid(e)) return out;
                if (const scene::Rope* rope = m_Sim.Scene().TryGet<scene::Rope>(e)) {
                    out.push_back(RopeAnchorPoint(m_Sim.World(), rope->anchorVoxel));
                    return out;
                }
                const scene::Mechanism* m = Get(e);
                if (!m || m->track.count == 0) return out;
                const MechanismPose pose = PoseAt(*m, PositionAt(*m, m_Tick), static_cast<float>(m_Vs));
                const glm::vec3 lo(m->desc.useBox.min - m->modelOffset), hi(m->desc.useBox.max - m->modelOffset);
                for (const glm::vec3& f : {glm::vec3(0.5f), glm::vec3(0.5f, 0.25f, 0.5f), glm::vec3(0.5f, 0.75f, 0.5f), glm::vec3(0.25f, 0.5f, 0.25f),
                                           glm::vec3(0.75f, 0.5f, 0.75f)})
                    out.push_back(pose.position + glm::dvec3(pose.rotation * ((lo + (hi - lo) * f) * static_cast<float>(m_Vs))));
                return out;
            }

            Pick FindPick(scene::Entity e, const Places& places) const {
                Pick out;
                const std::vector<glm::dvec3> aims = AimPoints(e);
                if (aims.empty()) return out;
                double best = 1.0e30;
                // In key order: the report is the same on every run.
                std::vector<std::pair<uint64_t, Place>> close;
                for (const auto& [key, p] : places) {
                    const glm::dvec3 d = aims.front() - glm::dvec3(m_Ground.Feet(p));
                    if (d.x * d.x + d.z * d.z <= 12.0 && d.y > -2.0 && d.y < 5.0) close.emplace_back(key, p);
                }
                std::sort(close.begin(), close.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
                for (const auto& [key, p] : close) {
                    const glm::dvec3 eye = glm::dvec3(m_Ground.Feet(p)) + glm::dvec3(0.0, static_cast<double>(m_S.tuning.eyeHeight), 0.0);
                    bool near = false, picked = false;
                    for (const glm::dvec3& aim : aims) {
                        const double distance = glm::length(aim - eye);
                        if (distance > static_cast<double>(kUseReach) || distance < 0.05) continue;
                        near = true;
                        UseTarget target;
                        const bool hit = FindUseTarget(m_Sim, eye, glm::vec3((aim - eye) / distance), m_Tick, target);
                        if (hit && target.entity == e && !target.info) {
                            picked = true;
                            if (distance < best) {
                                best = distance;
                                out.found = true;
                                out.place = p;
                                out.eye = eye;
                            }
                            break;
                        }
                        if (out.other.empty()) out.other = hit ? NameOf(target.entity) : std::string("a wall");
                    }
                    out.near += near ? 1u : 0u;
                    out.places += picked ? 1u : 0u;
                }
                return out;
            }

            /// Uses `e` from the eye of `pick`; the clock goes on until everything rests.
            UseResult Use(scene::Entity e, const Pick& pick) {
                std::vector<MechanismChange> changes;
                const UseResult r = ApplyUse(m_Sim, {e, false, 1.0f, UseTargetKind::Mechanism}, pick.eye, m_Tick, kOfflineMechanismLead, changes);
                m_Tick += kSettleTicks;
                return r;
            }

            /// What a use of `e` moves out of a way: a door itself, the gate of a lever.
            scene::Entity WayOf(scene::Entity e) const {
                const scene::Mechanism* m = Get(e);
                if (!m) return scene::kNoEntity;
                if (m->desc.kind == MechanismKind::Door) return e;
                return Get(m->linked) ? m->linked : scene::kNoEntity;
            }
            bool IsShut(scene::Entity way) const {
                const scene::Mechanism* m = Get(way);
                if (!m) return false;
                const int16_t p = TargetAt(*m, m_Tick);
                return m->desc.kind == MechanismKind::Door ? p == 0 : p == m->desc.minPos;
            }
            bool IsBar(scene::Entity e) const { return m_Sim.Scene().TryGet<BarLever>(e) != nullptr; }
            bool IsThrown(scene::Entity e) const {
                const scene::Mechanism* m = Get(e);
                return m && TargetAt(*m, m_Tick) == m->desc.maxPos;
            }

            /// The standing places on both sides of a way, inside its own width.
            Sides SidesOf(scene::Entity way) {
                Sides out;
                const scene::Mechanism* m = Get(way);
                if (!m) return out;
                const float vs = static_cast<float>(m_Vs);
                const MechanismPose pose = PoseAt(*m, m->desc.kind == MechanismKind::Door ? int16_t{0} : m->desc.minPos, vs);
                const glm::vec3 lo(m->desc.blockBox.min - m->modelOffset), hi(m->desc.blockBox.max - m->modelOffset);
                const glm::vec3 c = 0.5f * (lo + hi), s = hi - lo;
                // Along the leaf: from its hinge to its middle; a gate's longer side.
                glm::vec3 along = s.x >= s.z ? glm::vec3(1.0f, 0.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
                float half = 0.5f * std::max(s.x, s.z);
                if (m->desc.kind == MechanismKind::Door) {
                    glm::vec3 d = c - (glm::vec3(m->desc.pivotQ) / 16.0f - glm::vec3(m->modelOffset));
                    d.y = 0.0f;
                    if (glm::length(d) > 0.5f) {
                        half = glm::length(d);
                        along = d / half;
                    }
                }
                const glm::vec3 u = pose.rotation * along, n(-u.z, 0.0f, u.x);
                const glm::vec3 foot = glm::vec3(pose.position) + pose.rotation * (glm::vec3(c.x, lo.y, c.z) * vs);
                half *= vs;
                out.middle = foot;
                const int radius = static_cast<int>(std::ceil((half + 2.75f) / (static_cast<float>(kCell) * vs)));
                std::vector<Place> near = m_Ground.Near(foot, radius);
                for (const Place& p : m_Ground.Near(foot + glm::vec3(0.0f, 0.75f, 0.0f), radius)) near.push_back(p);   // a bank before the sill
                for (const Place& p : near) {
                    const glm::vec3 d = m_Ground.Feet(p) - foot;
                    if (std::abs(glm::dot(d, u)) > half || std::abs(d.y) > 1.1f) continue;
                    const float q = glm::dot(d, n);
                    if (q > 0.9f && q < 2.5f) out.a.push_back(p);
                    if (q < -0.9f && q > -2.5f) out.b.push_back(p);
                }
                const glm::vec3 reach = glm::abs(u) * (half - 0.06f) + glm::abs(n) * 2.6f;
                out.lo = glm::ivec3(glm::floor((foot - reach) / vs));
                out.hi = glm::ivec3(glm::ceil((foot + reach) / vs));
                out.lo.y = static_cast<int>(std::floor(foot.y / vs)) - 16;
                out.hi.y = static_cast<int>(std::floor(foot.y / vs)) + 16;
                return out;
            }
            /// A body gets from one side to the other. `walked`: a real player does it, not the flood alone.
            bool Through(const Sides& s, bool walked) {
                std::string detail;
                for (int k = 0; k < kOtherWays; ++k) {
                    const Places from = m_Ground.Flood(s.a, s.lo, s.hi);
                    const auto it = std::find_if(s.b.begin(), s.b.end(), [&](const Place& p) { return from.contains(PlaceKey(p)); });
                    if (it == s.b.end()) return false;
                    if (!walked || Walk(from, *it, detail)) return true;
                }
                return false;
            }

            /// The standing places round `at` with no wall between, the nearest first.
            std::vector<Place> Beside(const glm::vec3& at) {
                std::vector<Place> near = m_Ground.Near(at, 4);
                const voxel::World& world = m_Sim.World();
                std::erase_if(near, [&](const Place& p) {
                    const glm::vec3 a = at + glm::vec3(0.0f, 1.0f, 0.0f), d = m_Ground.Feet(p) + glm::vec3(0.0f, 1.0f, 0.0f) - a;
                    const int n = 1 + static_cast<int>(glm::length(d) / (0.5f * static_cast<float>(m_Vs)));
                    for (int k = 0; k <= n; ++k)
                        if (WalkSolid(*world.Materials(), world.GetVoxel(world.WorldToVoxel(glm::dvec3(a + d * (static_cast<float>(k) / static_cast<float>(n))))))) return true;
                    return false;
                });
                const auto far = [&](const Place& p) { return glm::length(m_Ground.Feet(p) - at); };
                std::stable_sort(near.begin(), near.end(), [&](const Place& a, const Place& b) { return far(a) < far(b); });
                return near;
            }

            /// 1. As the world stands: the rooms, then each device.
            void AsItStands() {
                Pose();
                Places all = FromPublic();
                m_Report.standing = static_cast<uint32_t>(all.size());
                for (const AccessPlace& room : m_Rooms) {
                    const std::vector<Place> near = Beside(room.feet);
                    const auto find = [&](Place& goal) {
                        const auto it = std::find_if(near.begin(), near.end(), [&](const Place& p) { return all.contains(PlaceKey(p)); });
                        if (it != near.end()) goal = *it;
                        return it != near.end();
                    };
                    Place goal;
                    std::string detail;
                    if (!find(goal)) Fault(AccessFaultKind::RoomUnreached, room.name, "the walk comes no nearer than " + Nearest(all, room.feet), room.feet);
                    else if (!Arrives(all, goal, find, detail)) Fault(AccessFaultKind::Stuck, room.name, detail, room.feet);
                }
                for (const AccessDevice& d : m_Devices) {
                    if (!m_Sim.Scene().IsValid(d.entity)) {
                        Fault(AccessFaultKind::NoWay, d.name, "the world did not make it", glm::vec3(0.0f));
                        continue;
                    }
                    Pose();
                    const std::vector<glm::dvec3> aims = AimPoints(d.entity);
                    const glm::vec3 at = aims.empty() ? glm::vec3(0.0f) : glm::vec3(aims.front());
                    Pick pick = FindPick(d.entity, all);
                    const bool rope = m_Sim.Scene().TryGet<scene::Rope>(d.entity) != nullptr;
                    bool greyed = false;
                    const std::string prompt = UsePrompt(m_Sim, {d.entity, false, 1.0f, rope ? UseTargetKind::Rope : UseTargetKind::Mechanism}, m_Tick, greyed, &m_S.labels);
                    m_Report.lines.push_back(std::format("{} at ({:.1f}, {:.1f}, {:.1f}): {} of {} places pick it, prompt '{}'", d.name, at.x, at.y, at.z, pick.places,
                                                         pick.near, prompt));
                    if (pick.near == 0) {
                        Fault(AccessFaultKind::NoWay, d.name, "the walk comes no nearer than " + Nearest(all, at), at);
                        continue;
                    }
                    if (pick.places < m_S.minPlaces) {
                        Fault(AccessFaultKind::NotPicked, d.name, std::format("{} of {} places; the ray meets {}", pick.places, pick.near, pick.other), at);
                        if (!pick.found) continue;
                    }
                    std::string detail;
                    const auto find = [&](Place& goal) {
                        pick = FindPick(d.entity, all);
                        goal = pick.place;
                        return pick.found;
                    };
                    Place goal = pick.place;
                    if (!Arrives(all, goal, find, detail)) {
                        Fault(AccessFaultKind::Stuck, d.name, detail, at);
                        continue;
                    }
                    ++m_Report.reached;
                    const scene::Mechanism* m = Get(d.entity);
                    if (!m || m->desc.kind == MechanismKind::Winch) continue;   // a rope's cleat; a winch is held, not pressed
                    Try(d, pick, at);
                }
            }

            /// Uses a device twice (there and back) and looks at what it moves.
            void Try(const AccessDevice& d, const Pick& first, const glm::vec3& at) {
                const scene::Entity way = WayOf(d.entity);
                const bool once = Get(d.entity)->desc.kind == MechanismKind::Button;
                Pick pick = first;
                for (int k = 0; k < (once ? 1 : 2); ++k) {
                    const scene::Mechanism* g = Get(way);
                    const int16_t before = g ? TargetAt(*g, m_Tick) : int16_t{0};
                    const bool raises = !IsThrown(d.entity);
                    const UseResult r = Use(d.entity, pick);
                    if (r != UseResult::None) {
                        Fault(AccessFaultKind::Refused, d.name, ToString(r), at);
                        return;
                    }
                    if (g && !once) {
                        const int16_t now = TargetAt(*g, m_Tick);
                        const bool right = Get(d.entity)->desc.kind == MechanismKind::Door || (now > before) == raises;
                        if (now == before || !right) Fault(AccessFaultKind::NotMoved, d.name, std::format("{} went from {} to {}", NameOf(way), before, now), at);
                        CheckWay(way);
                    }
                    if (k == 0) ++m_Report.used;
                    // The device must still be in reach of a place beside the user: a leaf that swung away is shut again.
                    Pose();
                    const glm::ivec3 v(first.place.x, first.place.h / kPart, first.place.z), around(48, 24, 48);
                    pick = FindPick(d.entity, m_Ground.Flood(std::span<const Place>(&first.place, 1), glm::max(m_S.boxMin, v - around), glm::min(m_S.boxMax, v + around)));
                    if (!pick.found) {
                        Fault(AccessFaultKind::NotPicked, d.name, "after its use", at);
                        return;
                    }
                }
            }

            void CheckWay(scene::Entity way) {
                Pose();
                const Sides s = SidesOf(way);
                const std::string name = NameOf(way);
                if (m_Ways.insert(way).second) ++m_Report.ways;
                if (s.a.empty() || s.b.empty()) {
                    Fault(AccessFaultKind::WayShut, name, "no floor to stand on at one side", s.middle);
                    return;
                }
                const bool shut = IsShut(way), through = Through(s, !shut);
                if (shut && through) Fault(AccessFaultKind::WayOpen, name, "", s.middle);
                if (!shut && !through) Fault(AccessFaultKind::WayShut, name, "", s.middle);
            }

            /// Every place that a player gets to from `starts`: it uses each device that it meets to open what is shut.
            /// `done`: the answer is known, so the rest stays untried.
            template <typename Done>
            Places Explore(std::span<const Place> starts, const Done& done) {
                std::set<scene::Entity> tried;
                int blocked = 0;
                for (;;) {
                    Pose();
                    Places places = m_Ground.Flood(starts, m_S.boxMin, m_S.boxMax);
                    if (done(places)) return places;
                    bool opened = false;
                    for (const AccessDevice& d : m_Devices) {
                        if (!Get(d.entity) || tried.contains(d.entity)) continue;
                        const scene::Entity way = WayOf(d.entity);
                        const bool useful = IsBar(d.entity) ? IsThrown(d.entity) : way != scene::kNoEntity && IsShut(way);
                        if (!useful) continue;
                        const Pick pick = FindPick(d.entity, places);
                        if (!pick.found) continue;
                        std::string detail;
                        if (!Walk(places, pick.place, detail)) {
                            if (++blocked > kOtherWays) return places;
                            opened = true;   // the step is banned: look for another way
                            break;
                        }
                        if (Use(d.entity, pick) != UseResult::None) continue;   // barred from this side: later, perhaps
                        if (way != scene::kNoEntity && Get(way)->desc.kind == MechanismKind::Portcullis) m_LastWay = WayOfWalk(places, pick.place);
                        tried.insert(d.entity);
                        opened = true;
                        if (done(places)) return places;
                    }
                    if (!opened && m_S.keeper && m_S.keeper(m_Sim, m_Tick)) {
                        opened = true;
                        m_Tick += kSettleTicks;
                    }
                    if (!opened) return places;
                }
            }

            State Save() const {
                State s;
                for (const auto [e, m] : m_Sim.Scene().Registry().view<const scene::Mechanism>().each()) s.emplace_back(e, m.track);
                return s;
            }
            void Restore(const State& s) {
                for (const auto& [e, track] : s)
                    if (scene::Mechanism* m = m_Sim.Scene().TryGet<scene::Mechanism>(e)) m->track = track;
            }
            void Put(scene::Entity e, int16_t p) {
                if (scene::Mechanism* m = m_Sim.Scene().TryGet<scene::Mechanism>(e)) PushSegment(m->track, {m_Tick, p, p, 0, m->track.Newest().flags});
            }
            /// Shuts a way and sets the levers that run it to match.
            void Shut(scene::Entity way) {
                const scene::Mechanism* m = Get(way);
                if (!m) return;
                Put(way, m->desc.kind == MechanismKind::Door ? int16_t{0} : m->desc.minPos);
                for (const AccessDevice& d : m_Devices)
                    if (const scene::Mechanism* l = Get(d.entity); l && l->linked == way && l->desc.kind != MechanismKind::Winch) Put(d.entity, l->desc.minPos);
            }

            std::vector<scene::Entity> AllWays() const {
                std::vector<scene::Entity> out;
                for (const AccessDevice& d : m_Devices)
                    if (const scene::Entity way = WayOf(d.entity); way != scene::kNoEntity && std::find(out.begin(), out.end(), way) == out.end()) out.push_back(way);
                return out;
            }
            /// `way` and the other leaf of its double door: they shut together.
            std::vector<scene::Entity> PairOf(scene::Entity way, const std::vector<scene::Entity>& ways) {
                std::vector<scene::Entity> out = {way};
                const scene::Mechanism* m = Get(way);
                if (!m || m->desc.kind != MechanismKind::Door) return out;
                const glm::vec3 at = SidesOf(way).middle;
                for (const scene::Entity o : ways)
                    if (o != way && Get(o)->desc.kind == MechanismKind::Door && glm::length(SidesOf(o).middle - at) < 3.0f &&
                        Get(o)->desc.blockBox.max.y == m->desc.blockBox.max.y)
                        out.push_back(o);
                return out;
            }

            /// 2. Each way shut alone: both its sides have a way to open it.
            void ShutOneByOne() {
                const State open = Save();
                const std::vector<scene::Entity> ways = AllWays();
                for (const scene::Entity way : ways)
                    for (int side = 0; side < 2; ++side) {
                        Restore(open);
                        for (const scene::Entity e : PairOf(way, ways)) Shut(e);
                        m_Tick += kSettleTicks;
                        Pose();
                        const Sides s = SidesOf(way);
                        const std::vector<Place>& from = side == 0 ? s.a : s.b;
                        if (from.empty()) continue;
                        const Places outside = FromPublic();
                        const bool isOutside = std::any_of(from.begin(), from.end(), [&](const Place& p) { return outside.contains(PlaceKey(p)); });
                        m_LastWay.clear();
                        Explore(from, [&](const Places&) { return !IsShut(way); });
                        if (!IsShut(way)) {
                            if (!m_LastWay.empty()) m_Report.lines.push_back(std::format("{} {}: opened over {}", NameOf(way), isOutside ? "from outside" : "from inside", m_LastWay));
                            continue;
                        }
                        const glm::vec3 f = m_Ground.Feet(from.front());
                        Fault(AccessFaultKind::LockedOut, NameOf(way) + (isOutside ? " from outside" : " from inside"), std::format("from ({:.1f}, {:.1f}, {:.1f})", f.x, f.y, f.z), s.middle);
                    }
                Restore(open);
                m_Tick += kSettleTicks;
            }

            /// 3. Everything shut and barred: nobody is shut in.
            void EverythingShut() {
                const State open = Save();
                std::vector<AccessPlace> from(m_Rooms.begin(), m_Rooms.end());
                Pose();
                const Places all = FromPublic();
                for (const AccessDevice& d : m_Devices)
                    if (const Pick pick = FindPick(d.entity, all); pick.found) from.push_back({m_Ground.Feet(pick.place), "beside " + d.name});
                // Places joined by a walk with everything shut share one answer.
                struct Part {
                    Places places;
                    size_t reached = 0;
                    bool out = false;
                };
                std::vector<Part> parts;
                for (const AccessPlace& p : from) {
                    Restore(open);
                    for (const scene::Entity way : AllWays()) Shut(way);
                    for (const AccessDevice& d : m_Devices)
                        if (IsBar(d.entity)) Put(d.entity, Get(d.entity)->desc.maxPos);
                    m_Tick += kSettleTicks;
                    Pose();
                    // The nearest place that a walk reaches: not a pocket between a table and its chairs, not a door's other side.
                    std::vector<Place> starts = Beside(p.feet);
                    const auto first = std::find_if(starts.begin(), starts.end(), [&](const Place& s) { return all.contains(PlaceKey(s)); });
                    if (first == starts.end()) continue;   // AsItStands reports it
                    starts = {*first};
                    auto part = std::find_if(parts.begin(), parts.end(), [&](const Part& q) {
                        return std::all_of(starts.begin(), starts.end(), [&](const Place& s) { return q.places.contains(PlaceKey(s)); });
                    });
                    if (part == parts.end()) {
                        Part made;
                        made.places = m_Ground.Flood(starts, m_S.boxMin, m_S.boxMax);
                        std::string detail;
                        const auto publicPlace = [&](const Places& reached) {
                            std::optional<Place> goal;
                            for (const glm::vec3& q : m_Public)
                                for (const Place& s : m_Ground.Near(q, 2))
                                    if (!goal && reached.contains(PlaceKey(s))) goal = s;
                            return goal;
                        };
                        for (int k = 0; k < kOtherWays && !made.out; ++k) {
                            const Places reached = Explore(starts, [&](const Places& places) { return publicPlace(places).has_value(); });
                            made.reached = reached.size();
                            const std::optional<Place> goal = publicPlace(reached);
                            if (!goal) break;
                            made.out = Walk(reached, *goal, detail);
                        }
                        parts.push_back(std::move(made));
                        part = parts.end() - 1;
                    }
                    if (!part->out) Fault(AccessFaultKind::ShutIn, p.name, std::format("{} places reached", part->reached), p.feet);
                }
                Restore(open);
                m_Tick += kSettleTicks;
            }

            Simulation& m_Sim;
            std::span<const AccessDevice> m_Devices;
            std::span<const glm::vec3> m_Public;
            std::span<const AccessPlace> m_Rooms;
            AccessSettings m_S;
            mutable Ground m_Ground;
            double m_Vs;
            uint32_t m_Tick;
            std::set<scene::Entity> m_Ways;
            std::set<std::pair<uint64_t, uint64_t>> m_Walked;   ///< steps that a real player took
            uint32_t m_Banned = 0;
            std::string m_LastWay;   ///< how Explore came to the last gate's lever
            AccessReport m_Report;
        };
    }

    AccessReport CheckAccess(Simulation& simulation, std::span<const AccessDevice> devices, std::span<const glm::vec3> publicPlaces,
                             std::span<const AccessPlace> rooms, const AccessSettings& settings, std::span<const AccessException> exceptions) {
        AccessReport report = AccessChecker(simulation, devices, publicPlaces, rooms, settings).Run();
        for (const AccessException& x : exceptions) {
            const auto it = std::find_if(report.faults.begin(), report.faults.end(),
                                         [&x](const AccessFault& f) { return f.kind == x.kind && f.device == x.device; });
            if (it == report.faults.end()) {
                report.faults.push_back({AccessFaultKind::StaleException, x.device, ToString(x.kind), glm::vec3(0.0f)});
                continue;
            }
            report.faults.erase(it);
            report.excused.push_back(x);
        }
        return report;
    }

    AccessSetup CastleAccess(const Simulation& simulation, const voxel::FortPlan& plan, const RegionTemplate& castle,
                             std::span<const scene::Entity> made, bool event) {
        AccessSetup out;
        int cauldrons = 0;
        for (size_t i = 0; i < castle.mechanisms.size() && i < made.size(); ++i) {
            const TemplateMechanism& t = castle.mechanisms[i];
            if (made[i] == scene::kNoEntity || (t.desc.flags & scene::MechanismDesc_Usable) == 0) continue;
            const std::string what(t.link >= 0 ? kLeverOf : t.barFor >= 0 ? std::string_view("bar of the ") : std::string_view());
            out.devices.push_back({made[i], t.cauldron ? std::format("cauldron {}", ++cauldrons) : t.bell ? std::string("the bell's rope") : what + t.name});
        }
        out.settings.labels = MechanismLabels(castle.mechanisms);
        out.publicPlaces.push_back(plan.arrive);
        // A room's middle may hold a table: the standing place nearest to it on its floor.
        const auto place = [&](const std::string& name, const glm::vec3& at) { out.rooms.push_back({at, name}); };
        for (const voxel::FortRoom& r : plan.rooms) {
            const glm::vec3 middle = 0.5f * (r.box.min + r.box.max);
            WalkPathSettings walk;
            walk.cell = 2;
            walk.drop = 4;
            glm::vec3 best(middle.x, r.floor, middle.z);
            float nearest = 1.0e9f;
            for (float z = r.box.min.z + 0.5f; z < r.box.max.z; z += 0.5f)
                for (float x = r.box.min.x + 0.5f; x < r.box.max.x; x += 0.5f) {
                    const glm::vec3 p(x, r.floor + 0.05f, z);
                    const float d = glm::length(p - glm::vec3(middle.x, p.y, middle.z));
                    if (d < nearest && StandingFloor(simulation.World(), *simulation.World().Materials(), p, walk)) {
                        nearest = d;
                        best = p;
                    }
                }
            place(r.name, best);
        }
        for (size_t i = 0; i < plan.wards.size(); ++i) place(std::format("ward {}", i), plan.wards[i]);
        for (const voxel::FortDefence& d : plan.defences) place(d.name, d.at);
        for (size_t i = 0; i < plan.walkTargets.size() && !event; ++i)
            place(std::format("walk target {} ({:.1f}, {:.1f}, {:.1f})", i, plan.walkTargets[i].x, plan.walkTargets[i].y, plan.walkTargets[i].z), plan.walkTargets[i]);
        const voxel::World& world = simulation.World();
        glm::vec3 lo = plan.arrive, hi = plan.arrive;
        for (const voxel::FortRecord& r : plan.records) {
            lo = glm::min(lo, glm::vec3(r.min) * world.VoxelSize());
            hi = glm::max(hi, glm::vec3(r.max) * world.VoxelSize());
        }
        out.settings.boxMin = world.WorldToVoxel(glm::dvec3(lo) - glm::dvec3(4.0));
        out.settings.boxMax = world.WorldToVoxel(glm::dvec3(hi) + glm::dvec3(4.0));
        if (!event) {
            const std::vector<scene::Entity> all(made.begin(), made.end());
            out.settings.keeper = [all](Simulation& s, uint32_t tick) {
                std::vector<MechanismChange> changes;
                OpenCastle(s, all, tick, kOfflineMechanismLead, changes);
                return !changes.empty();
            };
        } else {
            const char* trap = "the siege: a body between the 2 dropped portcullises stands under the murder holes until somebody raises one";
            const char* bar = "the siege: the bar lies on the castle's side against those who come by the drain or the cave";
            for (const char* name : {"outer portcullis from inside", "inner portcullis from inside"})
                out.exceptions.push_back({AccessFaultKind::LockedOut, name, trap});
            for (const char* name : {"kitchen", "beside kitchen door", "beside cistern door"})
                out.exceptions.push_back({AccessFaultKind::ShutIn, name, bar});
        }
        return out;
    }

    std::vector<std::string> AccessLines(const std::string& place, const AccessReport& r) {
        std::vector<std::string> out;
        for (const std::string& l : r.lines) out.push_back(std::format("Access: {}: {}", place, l));
        for (const AccessException& x : r.excused) out.push_back(std::format("Access: {}: excused: {}: {} ({})", place, x.device, ToString(x.kind), x.reason));
        for (const AccessFault& f : r.faults)
            out.push_back(std::format("Access: {}: FAULT: {}: {}{}{} at ({:.1f}, {:.1f}, {:.1f})", place, f.device, ToString(f.kind), f.detail.empty() ? "" : ": ", f.detail, f.at.x,
                                      f.at.y, f.at.z));
        out.push_back(std::format("Access: {}: {} devices, {} reached, {} used, {} ways, {} places, {} standing places, {} steps banned, {} excused, {} faults", place, r.devices, r.reached, r.used,
                                  r.ways, r.places, r.standing, r.banned, r.excused.size(), r.faults.size()));
        return out;
    }

    namespace {
        /// A simulation with the generated world round the box [lo, hi] (metres), loaded.
        std::unique_ptr<Simulation> WorldRound(std::shared_ptr<voxel::IWorldGenerator> generator, float voxelSize, const glm::vec3& lo, const glm::vec3& hi) {
            const float chunk = static_cast<float>(voxel::kChunkSize) * voxelSize;
            SimulationConfig config;
            config.chunkCapacity = kMaxRegionStoreSlots;
            config.maxParticles = 0;
            config.world.voxelSize = voxelSize;
            config.world.windowSize = glm::ivec3(glm::ceil((hi - lo + 12.0f) / chunk)) + 2;
            config.physics.threads = 1;
            auto simulation = std::make_unique<Simulation>(config);
            if (!simulation->Initialize(std::move(generator))) return nullptr;
            simulation->World().LoadBlocking(glm::dvec3(0.5f * (lo + hi)));
            return simulation;
        }

        void Add(AccessReport& sum, AccessReport&& r) {
            sum.devices += r.devices;
            sum.reached += r.reached;
            sum.used += r.used;
            sum.ways += r.ways;
            sum.places += r.places;
            sum.standing += r.standing;
            sum.banned += r.banned;
            std::ranges::move(r.faults, std::back_inserter(sum.faults));
            std::ranges::move(r.excused, std::back_inserter(sum.excused));
            std::ranges::move(r.lines, std::back_inserter(sum.lines));
        }
    }

    std::optional<AccessReport> CheckLandDoorAccess(std::shared_ptr<const voxel::LandMap> map, const voxel::LandGeneratorSettings& land) {
        if (!map) return std::nullopt;
        const voxel::LandStructures structures = voxel::PlanLandStructures(*map, land);
        voxel::MaterialLibrary scratch;
        const voxel::WorldMaterials materials = voxel::RegisterDefaultWorldMaterials(scratch);
        // One group a building, one a village gate: its leaves, and the circle round it that the public stands on.
        struct Group {
            RegionTemplate leaves;
            std::vector<std::string> names;
            glm::vec3 middle{0.0f};
            float radius = 6.0f;
        };
        std::map<size_t, Group> buildings;
        for (BuildingDoor& d : PlanBuildingDoors(structures, land.voxelSize, materials)) {
            if (d.trap != TrapKind::None) continue;
            const size_t si = d.key / 8;
            const voxel::LandStructureSite& site = structures.sites[si];
            Group& g = buildings[si];
            g.middle = glm::vec3(site.at.x, static_cast<float>(d.middle.y), site.at.y);
            g.radius = site.radius + 2.0f;
            g.names.push_back(std::format("{} {}, door {}", voxel::LandStructureName(site.kind), si, d.key % 8));
            g.leaves.mechanisms.push_back(std::move(d.leaf));
        }
        std::vector<Group> groups;
        for (auto& [si, g] : buildings) groups.push_back(std::move(g));
        std::vector<glm::dvec3> middles;
        RegionTemplate gates = VillageGateTemplate(structures, land.voxelSize, materials, &middles);
        for (size_t i = 0; i < middles.size(); ++i) {
            Group g;
            g.middle = glm::vec3(middles[i]);
            groups.push_back(std::move(g));
        }
        for (TemplateMechanism& leaf : gates.mechanisms) {
            const glm::vec3 at = glm::vec3(leaf.spawnVoxel) * land.voxelSize;
            const auto flat = [&at](const Group& g) { return std::hypot(g.middle.x - at.x, g.middle.z - at.z); };
            const auto it = std::min_element(groups.end() - static_cast<std::ptrdiff_t>(middles.size()), groups.end(),
                                             [&flat](const Group& a, const Group& b) { return flat(a) < flat(b); });
            it->names.push_back(std::format("village gate {}, leaf {}", it - (groups.end() - static_cast<std::ptrdiff_t>(middles.size())), it->names.size()));
            it->leaves.mechanisms.push_back(std::move(leaf));
        }

        AccessReport sum;
        const std::shared_ptr<voxel::IWorldGenerator> generator = voxel::CreateLandGenerator(map, land);
        for (Group& g : groups) {
            const glm::vec3 reach(g.radius + 4.0f, 14.0f, g.radius + 4.0f);
            const std::unique_ptr<Simulation> world = WorldRound(generator, land.voxelSize, g.middle - reach, g.middle + reach);
            if (!world) return std::nullopt;
            const RegionTemplate leaves = std::move(g.leaves);   // the models go before the world that stores them
            const std::vector<scene::Entity> made = CreateTemplateMechanisms(*world, leaves);
            std::vector<AccessDevice> devices;
            for (size_t i = 0; i < made.size() && i < g.names.size(); ++i) devices.push_back({made[i], g.names[i]});
            AccessSettings settings;
            settings.boxMin = world->World().WorldToVoxel(glm::dvec3(g.middle - reach));
            settings.boxMax = world->World().WorldToVoxel(glm::dvec3(g.middle + reach));
            // The public stands on the ground all round it.
            std::vector<glm::vec3> round;
            constexpr int kRound = 16;
            for (int k = 0; k < kRound; ++k) {
                const double a = 6.283185307179586 * k / kRound;
                glm::ivec3 v = world->World().WorldToVoxel(glm::dvec3(g.middle.x + (g.radius + 1.0) * std::cos(a), g.middle.y, g.middle.z + (g.radius + 1.0) * std::sin(a)));
                v.y = settings.boxMax.y;
                while (v.y > settings.boxMin.y && !WalkSolid(*world->World().Materials(), world->World().GetVoxel(v - glm::ivec3(0, 1, 0)))) --v.y;
                round.push_back(glm::vec3(v) * land.voxelSize + glm::vec3(0.0f, 0.02f, 0.0f));
            }
            Add(sum, CheckAccess(*world, devices, round, {}, settings));
        }
        return sum;
    }

    std::optional<AccessReport> CheckCastleAccess(std::shared_ptr<const voxel::LandMap> map, const voxel::LandGeneratorSettings& land, bool event,
                                                  const std::function<void(Simulation&, AccessSetup&)>& edit) {
        if (!map) return std::nullopt;
        const voxel::FortPlan plan = voxel::PlanFort(*map, land);
        if (!plan.placed) return std::nullopt;
        glm::vec3 lo = plan.arrive, hi = plan.arrive;
        for (const voxel::FortRecord& r : plan.records) {
            lo = glm::min(lo, glm::vec3(r.min) * land.voxelSize);
            hi = glm::max(hi, glm::vec3(r.max) * land.voxelSize);
        }
        const std::unique_ptr<Simulation> world = WorldRound(voxel::CreateLandGenerator(map, land), land.voxelSize, lo, hi);
        if (!world) return std::nullopt;
        Simulation& simulation = *world;
        const RegionTemplate castle = HollowkeepTemplate(*map, land);
        ApplyTemplateOps(simulation, castle);
        const std::vector<scene::Entity> made = CreateTemplateMechanisms(simulation, castle);
        CreateTemplateObjects(simulation, castle);   // a crate before a lever is in the way
        std::vector<MechanismChange> changes;
        OpenCastle(simulation, made, simulation.Tick(), kOfflineMechanismLead, changes);
        if (event) {
            // The claim: the Great Winch drops G2's 2 portcullises.
            const std::array levers = {made[1], made[3]};
            ShutCastleGates(simulation, levers, simulation.Tick() + kSettleTicks, kOfflineMechanismLead, changes);
        }
        AccessSetup setup = CastleAccess(simulation, plan, castle, made, event);
        if (edit) edit(simulation, setup);
        return CheckAccess(simulation, setup.devices, setup.publicPlaces, setup.rooms, setup.settings, setup.exceptions);
    }
}
