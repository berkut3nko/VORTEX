module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import :cellset;
import :castplan;

// The cast pipeline's geometry and hit tests (cleanup.md R5): rays, zones, the dash trace, polylines, ground and the
// drawn columns. Planners in Cast*.cpp call them; nothing here plans a spell.

namespace vortex::sim::castplan {

    /// The point minus the nearest point of the segment a-b (q; as ApplyZones computes it).
    glm::i64vec3 FromSegment(const glm::i64vec3& p, const glm::i64vec3& a, const glm::i64vec3& b) {
        const glm::i64vec3 u = b - a;
        const int64_t uu = Dot(u, u);
        if (uu == 0) return p - a;
        const int64_t t = std::clamp<int64_t>(Dot(p - a, u), 0, uu);
        return p - (a + u * t / uu);
    }


    /// The voxel box [min, max) that holds a zone's shape.
    void ZoneVoxelBox(const Zone& zone, glm::ivec3& min, glm::ivec3& max) {
        glm::ivec3 lo, hi;
        ZoneBoundsQ(zone, lo, hi);
        min = lo >> 4;
        max = (hi >> 4) + glm::ivec3(1);
    }

    /// The squared distance (q^2) from `p` to a zone's centre: a sphere's centre, the segment of a
    /// capsule, the axis of a y-cylinder (a tall Updraft column is dispelled from anywhere along it),
    /// the box of a box.
    int64_t ZoneCentreDistanceSq(const Zone& zone, const glm::i64vec3& p) {
        const voxel::ShapeQ& s = zone.shape;
        glm::i64vec3 d;
        switch (s.kind) {
        case voxel::kShapeCapsule: d = FromSegment(p, glm::i64vec3(s.a), glm::i64vec3(s.b)); break;
        case voxel::kShapeCylinder: {
            const glm::i64vec3 half(0, s.halfHeightQ, 0);
            d = FromSegment(p, glm::i64vec3(s.a) - half, glm::i64vec3(s.a) + half);
            break;
        }
        case voxel::kShapeBox: d = p - glm::clamp(p, glm::i64vec3(s.a) * int64_t{16}, glm::i64vec3(s.b) * int64_t{16}); break;
        default: d = p - glm::i64vec3(s.a); break;
        }
        return Dot(d, d);
    }

    /// What a zone does to a body at `p` (q), cm/s, with the distance used to order the bodies. False: outside.
    bool ZoneKick(const Zone& zone, const glm::i64vec3& p, int64_t rampQ, glm::i64vec3& kick, int64_t& len) {
        const voxel::ShapeQ& sh = zone.shape;
        const glm::i64vec3 a(sh.a), b(sh.b);
        const int64_t R = sh.radiusQ;
        if (R <= 0) return false;
        kick = glm::i64vec3(0);
        if (zone.kind == ZoneKind::Lift) {
            if (sh.kind != voxel::kShapeCylinder) return false;
            const int64_t dx = p.x - a.x, dz = p.z - a.z;
            len = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(dx * dx + dz * dz)));
            if (len > R || std::abs(p.y - a.y) > int64_t{sh.halfHeightQ}) return false;
            const int64_t s0 = std::max<int64_t>(zone.strength[0], 0);
            const int64_t ramp = std::min(R - len, rampQ);
            kick.y = rampQ > 0 ? s0 * ramp / rampQ : s0;
            return true;
        }
        if (zone.kind != ZoneKind::Impulse && zone.kind != ZoneKind::Shove) return false;
        glm::i64vec3 d;
        if (sh.kind == voxel::kShapeSphere) {
            d = p - a;
        } else if (sh.kind == voxel::kShapeCylinder) {
            if (std::abs(p.y - a.y) > int64_t{sh.halfHeightQ}) return false;
            d = glm::i64vec3(p.x - a.x, 0, p.z - a.z);
        } else if (sh.kind == voxel::kShapeCapsule) {
            d = FromSegment(p, a, b);
        } else {
            return false;
        }
        len = Length(d);
        if (len >= R) return false;
        const int64_t f = int64_t{zone.strength[0]} * (R - len) / R;
        if (zone.kind == ZoneKind::Impulse) {
            const int64_t over = std::max<int64_t>(len, std::max<int64_t>(R / 8, 1));
            kick.x = d.x * f / over;
            kick.z = d.z * f / over;
        } else if (sh.kind == voxel::kShapeCapsule) {
            const glm::i64vec3 u = b - a;
            const int64_t ul = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(u.x * u.x + u.z * u.z)));
            if (ul > 0) {
                kick.x = u.x * f / ul;
                kick.z = u.z * f / ul;
            }
        }
        kick.y = int64_t{zone.strength[1]} * (R - len) / R;
        return true;
    }

    namespace {
        double RaySphere(const glm::dvec3& o, const glm::dvec3& d, const glm::dvec3& c, double r, double maxT) {
            const glm::dvec3 m = o - c;
            const double b = glm::dot(m, d), cc = glm::dot(m, m) - r * r;
            if (cc > 0.0 && b > 0.0) return -1.0;
            const double disc = b * b - cc;
            if (disc < 0.0) return -1.0;
            const double t = std::max(0.0, -b - std::sqrt(disc));
            return t <= maxT ? t : -1.0;
        }

        /// A voxel a player's capsule meets: not air, not a liquid, not foliage (TerrainColliders' rule);
        /// the operator's walls count as solid.
        bool BlocksPlayers(const voxel::MaterialLibrary& materials, uint8_t id) {
            if (id == VoxelCache::kWallId) return true;
            if (id == 0) return false;
            return (materials.Get(voxel::kWorldPalette, id).flags & (voxel::MaterialFlag_Liquid | voxel::MaterialFlag_Foliage | voxel::MaterialFlag_Film)) == 0;
        }
    }

    double RayCapsule(const glm::dvec3& o, const glm::dvec3& d, const glm::dvec3& feet, double r, double h, double maxT) {
        const double y0 = feet.y + r, y1 = feet.y + std::max(h - r, r);
        double best = -1.0;
        const auto take = [&best](double t) {
            if (t >= 0.0 && (best < 0.0 || t < best)) best = t;
        };
        const double mx = o.x - feet.x, mz = o.z - feet.z;
        const double a = d.x * d.x + d.z * d.z;
        const double cc = mx * mx + mz * mz - r * r;
        if (a > 1.0e-12) {
            const double b = mx * d.x + mz * d.z;
            const double disc = b * b - a * cc;
            if (disc >= 0.0) {
                const double t = cc <= 0.0 ? 0.0 : (-b - std::sqrt(disc)) / a;
                const double y = o.y + t * d.y;
                if (t <= maxT && y >= y0 && y <= y1) take(t);
            }
        }
        take(RaySphere(o, d, glm::dvec3(feet.x, y0, feet.z), r, maxT));
        take(RaySphere(o, d, glm::dvec3(feet.x, y1, feet.z), r, maxT));
        return best;
    }

    bool Hostile(const SpellCast& cast, const SpellTarget& t) {
        if (t.player == 0 || t.player == cast.player) return false;
        // Open-world PvP: two players of no team are enemies (fight.md "Open-world PvP"); else no team is nobody's enemy.
        const bool open = cast.pvp && cast.team == kNoTeam && t.team == kNoTeam;
        if (!open && (t.team == kNoTeam || t.team == cast.team)) return false;
        return cast.party == 0 || t.party != cast.party;
    }

    namespace {
        /// RayCapsule for a stopper on its way: tick by tick, each in the stopper's frame.
        double RayMoving(const glm::dvec3& o, const glm::dvec3& d, const SpellStopper& st, double perTick, uint32_t since, double maxT) {
            const auto feet = [&st](double t) { return glm::dvec3(st.feet) + (glm::dvec3(st.velocity) + glm::dvec3(st.turn) * t) * t; };
            for (uint32_t k = 0; static_cast<double>(k) * perTick < maxT; ++k) {
                const double from = static_cast<double>(k) * perTick, part = std::min(1.0, (maxT - from) / perTick);
                const glm::dvec3 a = feet(since + k), way = d * perTick - (feet(since + k + 1) - a);
                const double length = glm::length(way);
                if (length < 1.0e-9) continue;
                const double hit = RayCapsule(o + d * from, way / length, a, st.radius, st.height, length * part);
                if (hit >= 0.0) return from + hit / length * perTick;
            }
            return -1.0;
        }
    }

    EnemyHit FirstEnemy(const glm::dvec3& o, const glm::dvec3& d, double maxT, const SpellCast& cast, std::span<const SpellTarget> targets,
                        const PlayerTuning& tuning, double perTick, uint32_t since) {
        EnemyHit best;
        double limit = maxT;
        for (const SpellTarget& t : targets) {
            if (!Hostile(cast, t)) continue;
            const double hitT = RayCapsule(o, d, glm::dvec3(t.feet), tuning.radius, tuning.height, limit);
            if (hitT >= 0.0 && (best.t < 0.0 || hitT < best.t)) {
                best = EnemyHit{hitT, t.player, 0};
                limit = hitT;
            }
        }
        for (const SpellStopper& st : cast.stoppers) {
            const bool moves = perTick > 0.0 && (st.velocity != glm::vec3(0.0f) || st.turn != glm::vec3(0.0f));
            const double hitT = moves ? RayMoving(o, d, st, perTick, since, limit) : RayCapsule(o, d, glm::dvec3(st.feet), st.radius, st.height, limit);
            if (hitT >= 0.0 && (best.t < 0.0 || hitT < best.t)) {
                best = EnemyHit{hitT, 0, st.goblin};
                limit = hitT;
            }
        }
        return best;
    }

    EnemyHit ArcEnemy(const ArcParams& ap, uint32_t ticks, bool endsAtTerrain, const glm::ivec3& lastQ, double q, const SpellCast& cast,
                      std::span<const SpellTarget> targets, const PlayerTuning& tuning, glm::dvec3& point, uint32_t& tick) {
        const double fine = static_cast<double>(1 << kArcFineShift) * q;
        glm::i64vec3 p = glm::i64vec3(ap.startQ) * int64_t{1 << kArcFineShift};
        glm::i64vec3 v = ap.velocity;
        v.y -= ap.gravity / 2;
        for (uint32_t k = 1; k <= ticks; ++k) {
            const glm::dvec3 a = glm::dvec3(p) / fine;
            p += v;
            v.y -= ap.gravity;
            const glm::dvec3 b = k == ticks && endsAtTerrain ? glm::dvec3(lastQ) / q : glm::dvec3(p) / fine;
            const double length = glm::length(b - a);
            if (length < 1.0e-9) continue;
            const glm::dvec3 d = (b - a) / length;
            const EnemyHit e = FirstEnemy(a, d, length, cast, targets, tuning, length, k - 1);
            if (e.t >= 0.0) {
                point = a + d * e.t;
                tick = k;
                return e;
            }
        }
        return {};
    }

    bool VoxelInBox(const glm::ivec3& v, double vs, const math::AABB& box, double grow) {
        for (int i = 0; i < 3; ++i) {
            const double lo = v[i] * vs, hi = (v[i] + 1) * vs;
            if (hi <= static_cast<double>(box.min[i]) - grow || lo >= static_cast<double>(box.max[i]) + grow) return false;
        }
        return true;
    }

    FillGuard::FillGuard(Simulation& simulation, const PlayerTuning& tuning, std::span<const SpellTarget> targets, const glm::ivec3& cellsMin,
                         const glm::ivec3& cellsMax) {
        vs = static_cast<double>(simulation.World().VoxelSize());
        for (const SpellTarget& t : targets) players.push_back(PlayerBounds(t.feet, tuning));
        const math::AABB box(glm::vec3(glm::dvec3(cellsMin) * vs), glm::vec3(glm::dvec3(cellsMax + glm::ivec3(1)) * vs));
        std::vector<scene::Entity> near;
        simulation.Scene().QueryBodies(box, near);
        physics::PhysicsWorld& physics = simulation.Physics();
        for (const scene::Entity e : near) {
            const scene::RigidBody* rigid = simulation.Scene().TryGet<scene::RigidBody>(e);
            if (rigid == nullptr || !physics.IsValid(rigid->body)) continue;
            // A scale's basket hangs on rods and a chain: matter forms between them, so only its floor counts.
            const scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(e);
            if (m != nullptr && m->desc.kind == scene::MechanismKind::Scale) {
                const MechanismPose pose = PoseAt(*m, PositionAt(*m, simulation.Tick()), static_cast<float>(vs));
                const auto corner = [&](const glm::ivec3& v) {
                    return glm::vec3(pose.position + glm::dvec3(pose.rotation * (glm::vec3(v - m->modelOffset) * static_cast<float>(vs))));
                };
                const glm::vec3 a = corner(m->desc.blockBox.min), b = corner(m->desc.blockBox.max);
                bodies.emplace_back(glm::min(a, b), glm::max(a, b));
                continue;
            }
            bodies.push_back(physics.GetBounds(rigid->body));
        }
    }

    bool FillGuard::Takes(const glm::ivec3& v) const {
        for (const math::AABB& p : players)
            if (VoxelInBox(v, vs, p, vs)) return true;
        for (const math::AABB& b : bodies)
            if (VoxelInBox(v, vs, b, 0.0)) return true;
        return false;
    }

    SpawnCell SpawnCellOf(std::span<const SpawnArea> spawns, TeamId team, const glm::ivec3& v) {
        SpawnCell cell = SpawnCell::Free;
        for (const SpawnArea& s : spawns) {
            if (!glm::all(glm::greaterThanEqual(v, s.min)) || !glm::all(glm::lessThan(v, s.max))) continue;
            if (s.team != team) return SpawnCell::Enemy;
            cell = SpawnCell::Own;
        }
        return cell;
    }

    bool MeetsEnemySpawn(std::span<const SpawnArea> spawns, TeamId team, const glm::ivec3& min, const glm::ivec3& max) {
        if (!glm::all(glm::lessThan(min, max))) return false;
        for (const SpawnArea& s : spawns)
            if (s.team != team && BoxesMeet(min, max, s.min, s.max)) return true;
        return false;
    }

    uint16_t TakeZoneId(CastContext& ctx, const ZoneSet& zones) {
        for (uint32_t tries = 0; tries < 65535u; ++tries) {
            const uint16_t id = ctx.nextZoneId == 0 ? uint16_t{1} : ctx.nextZoneId;
            ctx.nextZoneId = static_cast<uint16_t>(id == 65535 ? 1 : id + 1);
            if (zones.Find(id) == nullptr && ctx.zoneOwners.find(id) == ctx.zoneOwners.end()) return id;
        }
        return 0;
    }

    void Schedule(CastContext& ctx, ScheduledAction action) {
        action.seq = ctx.nextSeq++;
        const auto at = std::upper_bound(ctx.schedule.begin(), ctx.schedule.end(), action, [](const ScheduledAction& a, const ScheduledAction& b) {
            return std::tie(a.tick, a.seq) < std::tie(b.tick, b.seq);
        });
        ctx.schedule.insert(at, std::move(action));
    }

    /// The server's spell ray (magic.md "Inputs every operator shares"): World::Raycast; at a film voxel (pitch) the
    /// ray steps on voxel by voxel out of the films (a DDA from the voxel it met), and from the first air voxel
    /// World::Raycast traces again; at most 8 films, after that the last film counts as the hit.
    voxel::WorldRayHit SpellRaycast(const voxel::World& world, const voxel::MaterialLibrary& materials, const glm::dvec3& eye,
                                    const glm::vec3& dir, float range) {
        const glm::dvec3 d = glm::normalize(glm::dvec3(dir));
        const double vs = static_cast<double>(world.VoxelSize());
        const double maxT = static_cast<double>(range);
        double base = 0.0;   // the distance of the current trace's origin from the eye
        voxel::WorldRayHit hit = world.Raycast(eye, dir, range);
        int films = 0;
        while (hit.hit && IsFilm(materials, world.GetVoxel(hit.voxel))) {
            glm::ivec3 v = hit.voxel;
            bool traced = false;
            while (!traced) {
                if (++films > 8) return hit;
                // The face the ray leaves v through: the axis whose far boundary comes first (ties x before y before z).
                double exit = 1.0e30;
                int axis = 0;
                for (int a = 0; a < 3; ++a) {
                    if (std::abs(d[a]) < 1.0e-12) continue;
                    const double t = ((v[a] + (d[a] > 0.0 ? 1 : 0)) * vs - eye[a]) / d[a];
                    if (t < exit) {
                        exit = t;
                        axis = a;
                    }
                }
                if (exit >= maxT) return voxel::WorldRayHit{};
                glm::ivec3 next = v;
                next[axis] += d[axis] > 0.0 ? 1 : -1;
                const uint8_t id = world.GetVoxel(next);
                if (IsFilm(materials, id)) {
                    v = next;
                    hit.voxel = next;
                    continue;
                }
                if (id != 0) {
                    // A solid voxel right behind the film: met through the face the ray crossed.
                    hit.voxel = next;
                    hit.material = id;
                    hit.distance = static_cast<float>(exit);
                    hit.position = eye + d * exit;
                    hit.normal = glm::vec3(0.0f);
                    hit.normal[axis] = d[axis] > 0.0 ? -1.0f : 1.0f;
                    return hit;
                }
                base = exit + 1.0e-4;
                hit = world.Raycast(eye + d * base, dir, static_cast<float>(maxT - base));
                if (hit.hit) {
                    hit.distance = static_cast<float>(base + static_cast<double>(hit.distance));
                    hit.position = eye + d * static_cast<double>(hit.distance);
                }
                traced = true;
            }
        }
        return hit;
    }

    /// The support voxels face-adjacent to `cells` that `map` changes (Thermal's Contact for Heat), in (z, y, x) order.
    std::vector<glm::ivec3> ContactChangedBy(VoxelCache& cache, std::span<const glm::ivec3> cells, const voxel::TurningMap& map) {
        std::vector<glm::ivec3> out;
        for (const glm::ivec3& c : cells)
            for (const glm::ivec3& f : kFaceSteps) {
                const glm::ivec3 n = c + f;
                const uint8_t id = cache.Get(n);
                if (id != VoxelCache::kWallId && !IsOpenId(id) && map[id] != id) out.push_back(n);
            }
        const auto zyx = [](const glm::ivec3& a, const glm::ivec3& b) { return std::tie(a.z, a.y, a.x) < std::tie(b.z, b.y, b.x); };
        std::sort(out.begin(), out.end(), zyx);
        out.erase(std::unique(out.begin(), out.end()), out.end());
        return out;
    }

    FaceHit CastFaceRay(Simulation& simulation, const SpellCast& cast, float range) {
        FaceHit out;
        const voxel::World& world = simulation.World();
        const voxel::WorldRayHit terrain = SpellRaycast(world, simulation.Materials(), cast.eye, cast.dir, range);
        const float bodyMax = terrain.hit ? terrain.distance : range;
        const uint8_t layers = physics::LayerBit(physics::Layer::Dynamic) | physics::LayerBit(physics::Layer::Rubble);
        const physics::RayHit body = simulation.Physics().Raycast(glm::vec3(cast.eye), glm::normalize(cast.dir), bodyMax, layers);
        if (body.hit && (!terrain.hit || body.distance < terrain.distance)) {
            out.hit = true;
            out.point = glm::dvec3(body.position);
            out.normal = AxisNormal(body.normal);
            const double vs = static_cast<double>(world.VoxelSize());
            out.seed = world.WorldToVoxel(out.point + glm::dvec3(body.normal) * (0.5 * vs));
            return out;
        }
        if (!terrain.hit) return out;
        out.hit = true;
        out.point = terrain.position;
        out.normal = AxisNormal(terrain.normal);
        out.seed = terrain.voxel + out.normal;
        return out;
    }

    /// A projectile stopped at an enemy at `point` (metres): the hit is that point, the seed the open cell over the
    /// ground under it (at most 4 m down), else the point's own cell, with an upward face.
    FaceHit StopFace(const voxel::World& world, const OperatorWalls& walls, const glm::dvec3& point) {
        FaceHit out;
        out.hit = true;
        out.point = point;
        out.normal = {0, 1, 0};
        VoxelCache cache(world, walls);
        const glm::ivec3 at = world.WorldToVoxel(point);
        out.seed = at;
        const int32_t reach = std::max(1, static_cast<int32_t>(std::lround(4.0 / static_cast<double>(world.VoxelSize()))));
        for (int32_t k = 0; k <= reach; ++k) {
            const glm::ivec3 c = at - glm::ivec3(0, k, 0);
            if (!IsOpenId(cache.Get(c))) {
                if (k > 0) out.seed = c + glm::ivec3(0, 1, 0);
                break;
            }
        }
        return out;
    }

    /// The Dash's path from `feet` along `dir` (unit, horizontal): the capsule (lifted by the step
    /// height, which the move climbs) in steps of `stepM`, at most `maxSteps`; the steps kept before
    /// the first that meets a collider.
    uint32_t TraceDash(const voxel::World& world, const OperatorWalls& walls, const voxel::MaterialLibrary& materials,
                       const PlayerTuning& tuning, const glm::dvec3& feet, const glm::dvec2& dir, double stepM, uint32_t maxSteps,
                       uint32_t& visits, uint32_t& chunksRead) {
        VoxelCache cache(world, walls);
        const double vs = static_cast<double>(world.VoxelSize());
        const double r = tuning.radius;
        const double y0 = feet.y + static_cast<double>(tuning.stepHeight) + r;
        const double y1 = std::max(y0, feet.y + static_cast<double>(tuning.height) - r);
        uint32_t kept = 0;
        for (uint32_t k = 1; k <= maxSteps; ++k) {
            ++visits;
            const double cx = feet.x + dir.x * stepM * k, cz = feet.z + dir.y * stepM * k;
            const glm::ivec3 lo(static_cast<int>(std::floor((cx - r) / vs)), static_cast<int>(std::floor((y0 - r) / vs)),
                                static_cast<int>(std::floor((cz - r) / vs)));
            const glm::ivec3 hi(static_cast<int>(std::floor((cx + r) / vs)), static_cast<int>(std::floor((y1 + r) / vs)),
                                static_cast<int>(std::floor((cz + r) / vs)));
            bool meets = false;
            for (int z = lo.z; z <= hi.z && !meets; ++z)
                for (int y = lo.y; y <= hi.y && !meets; ++y)
                    for (int x = lo.x; x <= hi.x && !meets; ++x) {
                        const double dx = std::max({x * vs - cx, 0.0, cx - (x + 1) * vs});
                        const double dz = std::max({z * vs - cz, 0.0, cz - (z + 1) * vs});
                        const double dy = std::max({y * vs - y1, 0.0, y0 - (y + 1) * vs});
                        if (dx * dx + dy * dy + dz * dz >= r * r) continue;
                        meets = BlocksPlayers(materials, cache.Get({x, y, z}));
                    }
            if (meets) break;
            kept = k;
        }
        chunksRead = cache.ChunksRead();
        return kept;
    }

    /// The polyline without repeated points, cut at `maxQ` of length and, when shorter than `minQ`, its last
    /// segment extended to reach it. `lengthQ`: the length of what is returned (floored segment lengths).
    std::vector<glm::ivec3> ClampPolyline(std::span<const glm::ivec3> points, uint32_t minQ, uint32_t maxQ, uint32_t& lengthQ) {
        std::vector<glm::ivec3> out;
        lengthQ = 0;
        int64_t total = 0;
        for (const glm::ivec3& p : points) {
            if (!out.empty() && p == out.back()) continue;
            if (out.empty()) {
                out.push_back(p);
                continue;
            }
            const int64_t len = SegmentQ(out.back(), p);
            if (maxQ > 0 && total + len > int64_t{maxQ}) {
                const glm::ivec3 cut = Along(out.back(), p, int64_t{maxQ} - total, len);
                if (cut != out.back()) {
                    total += SegmentQ(out.back(), cut);
                    out.push_back(cut);
                }
                break;
            }
            out.push_back(p);
            total += len;
        }
        if (out.size() >= 2 && total < int64_t{minQ}) {
            const glm::ivec3 a = out[out.size() - 2], b = out.back();
            const int64_t len = SegmentQ(a, b);
            if (len > 0) {
                out.back() = Along(a, b, len + int64_t{minQ} - total, len);
                total += SegmentQ(a, out.back()) - len;
            }
        }
        lengthQ = static_cast<uint32_t>(std::max<int64_t>(total, 0));
        return out;
    }

    /// A voxel that is not air within `radiusQ` of the point `p` (q): the 27 voxels round it first.
    bool NearSupport(VoxelCache& cache, const glm::ivec3& p, uint32_t radiusQ) {
        const glm::ivec3 v = p >> 4;
        for (int dz = -1; dz <= 1; ++dz)
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (IsSupportId(cache.Get(v + glm::ivec3(dx, dy, dz)))) return true;
        const int32_t reach = static_cast<int32_t>((radiusQ + 15) / 16);
        const int64_t r2 = int64_t{radiusQ} * radiusQ;
        for (int dz = -reach; dz <= reach; ++dz)
            for (int dy = -reach; dy <= reach; ++dy)
                for (int dx = -reach; dx <= reach; ++dx) {
                    const glm::ivec3 c = v + glm::ivec3(dx, dy, dz);
                    int64_t d2 = 0;
                    for (int a = 0; a < 3; ++a) {
                        const int64_t lo = int64_t{c[a]} * 16, hi = lo + 16;
                        const int64_t d = std::max<int64_t>({lo - p[a], 0, int64_t{p[a]} - hi});
                        d2 += d * d;
                    }
                    if (d2 <= r2 && IsSupportId(cache.Get(c))) return true;
                }
        return false;
    }

    /// The topmost solid voxel under `v`: searched up at most `up` voxels while the one above is solid when `v`
    /// is solid, else down at most `down`. False when there is none in reach, or it is a wall.
    bool GroundUnder(VoxelCache& cache, const glm::ivec3& v, int32_t up, int32_t down, glm::ivec3& ground) {
        glm::ivec3 g = v;
        bool found = false;
        if (IsSupportId(cache.Get(g))) {
            for (int32_t i = 0; i < up && IsSupportId(cache.Get(g + glm::ivec3(0, 1, 0))); ++i) ++g.y;
            found = true;
        } else {
            for (int32_t i = 0; i < down && !found; ++i) {
                --g.y;
                found = IsSupportId(cache.Get(g));
            }
        }
        if (!found || cache.Get(g) == VoxelCache::kWallId) return false;
        ground = g;
        return true;
    }

    /**
     * The ticks after a Lift's start at which a rider's feet, lifted from `baseQ` toward the Lift's top `topQ`,
     * first reach each of `levelsQ` (q): the nominal floor of Rising Spire's band timing (magic.md spell 2). The
     * rider's vertical speed each tick is max(the last less gravity, the Lift's target), the target eased to 0 at
     * the top over the longer of `hoverQ` and the coasting height, as StepPlayer's Lift computes it. Entry k is j
     * when the floor first reaches level k after j + 1 ticks of the Lift (the band at T_z + j); at most maxTicks.
     * A server decision (the bands' ticks), in double.
     */
    std::vector<uint32_t> LiftReachTicks(double qPerMetre, int64_t baseQ, int64_t topQ, int64_t strengthCmS, int64_t hoverQ,
                                         std::span<const int64_t> levelsQ, uint32_t maxTicks) {
        constexpr double kGravity = 9.81, kDt = 1.0 / 60.0;
        const double s = static_cast<double>(strengthCmS) / 100.0;
        const double ease = std::max(static_cast<double>(hoverQ), s * s / (2.0 * kGravity) * qPerMetre);
        std::vector<uint32_t> out(levelsQ.size(), maxTicks);
        std::vector<bool> reached(levelsQ.size(), false);
        double h = static_cast<double>(baseQ), vy = 0.0;
        for (uint32_t i = 1; i <= maxTicks + 1; ++i) {
            const double left = std::max(static_cast<double>(topQ) - h, 0.0);
            const double target = ease > 0.0 ? s * std::min(left, ease) / ease : s;
            vy = std::max(vy - kGravity * kDt, target);
            h += vy * kDt * qPerMetre;
            for (size_t k = 0; k < levelsQ.size(); ++k)
                if (!reached[k] && h >= static_cast<double>(levelsQ[k])) {
                    reached[k] = true;
                    out[k] = i - 1;
                }
        }
        return out;
    }

    /// The distance (metres) from `centre` to an upright capsule (feet, radius r, height h): 0 inside.
    double CapsuleDistance(const glm::dvec3& centre, const glm::dvec3& feet, double r, double h) {
        const double y0 = feet.y + r, y1 = feet.y + std::max(h - r, r);
        const glm::dvec3 axis(feet.x, std::clamp(centre.y, y0, y1), feet.z);
        return std::max(glm::length(centre - axis) - r, 0.0);
    }

    /// The point `distQ` along the polyline `path` whose point i lies `cum[i]` along it, and the segment it lies on.
    glm::ivec3 PathPoint(std::span<const glm::ivec3> path, std::span<const int64_t> cum, int64_t distQ, size_t& segment) {
        segment = 0;
        while (segment + 2 < path.size() && cum[segment + 1] < distQ) ++segment;
        const int64_t len = cum[segment + 1] - cum[segment];
        return Along(path[segment], path[segment + 1], std::clamp<int64_t>(distQ - cum[segment], 0, len), len);
    }

    /// Firestorm Sweep's slab test on quantised feet (ScheduledKind::Sweep): along the horizontal a-b, within the radius
    /// across it, from `belowQ` under a.y to halfHeightQ over it.
    bool SweepHolds(const voxel::ShapeQ& slab, const glm::ivec3& feetQ, int64_t belowQ) {
        const glm::i64vec3 a(slab.a), u = glm::i64vec3(slab.b) - glm::i64vec3(slab.a), p = glm::i64vec3(feetQ) - a;
        if (p.y < -belowQ || p.y > int64_t{slab.halfHeightQ}) return false;
        const int64_t uu = u.x * u.x + u.z * u.z;
        if (uu == 0) return false;
        const int64_t along = p.x * u.x + p.z * u.z;
        if (along < 0 || along > uu) return false;
        const int64_t across = p.x * u.z - p.z * u.x;
        const int64_t r = slab.radiusQ;
        return across * across <= r * r * uu;
    }


    /**
     * The columns of a shape drawn along `line` (q): samples every half voxel along each segment, and across it
     * (horizontally) every voxel within `halfWidthQ`; each column once, for the first segment that reaches it.
     * Its ground: the topmost solid voxel under the sample point, searched up `upVoxels` from the point's voxel
     * when that is solid, else down at most `downVoxels`. A column with no ground in reach hangs from the line: its
     * `ground` is the sample's own voxel, `hung` is set, and it is tried again where the line passes it at another height.
     */
    std::vector<DrawnColumn> DrawnColumns(VoxelCache& cache, std::span<const glm::ivec3> line, uint32_t halfWidthQ, int32_t upVoxels,
                                          int32_t downVoxels, uint32_t& visits) {
        // Gesture-free: a stroke up a wall or through the air still makes its shape.
        std::vector<DrawnColumn> out;
        CellSet taken = ColumnSet(line, static_cast<int32_t>(halfWidthQ / 16) + 2);
        // Few columns hang (none on a ground stroke): an ordered set, no bit box for every cast.
        CellSet hung(glm::ivec3(0), glm::ivec3(0));
        glm::i64vec3 lastPerp(1, 0, 0);
        int64_t lastPerpLen = 1;
        for (size_t s = 0; s + 1 < line.size(); ++s) {
            const glm::ivec3 a = line[s], b = line[s + 1];
            const int64_t len = SegmentQ(a, b);
            glm::i64vec3 perp(-(int64_t{b.z} - a.z), 0, int64_t{b.x} - a.x);
            int64_t perpLen = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(perp.x * perp.x + perp.z * perp.z)));
            if (perpLen == 0) {
                perp = lastPerp;
                perpLen = lastPerpLen;
            }
            lastPerp = perp;
            lastPerpLen = perpLen;
            const int64_t samples = std::max<int64_t>(1, (len + 7) / 8);
            const int64_t hw = halfWidthQ;
            for (int64_t k = 0; k <= samples; ++k) {
                const glm::ivec3 p = Along(a, b, k, samples);
                for (int64_t o = hw >= 8 ? -hw + 8 : 0; o <= std::max<int64_t>(hw - 8, 0); o += 16) {
                    const glm::ivec3 q = p + glm::ivec3(perp * o / perpLen);
                    const glm::ivec3 v = q >> 4;
                    if (taken.Contains(glm::ivec3(v.x, 0, v.z)) || hung.Contains(v)) continue;
                    ++visits;
                    glm::ivec3 g;
                    if (GroundUnder(cache, v, upVoxels, downVoxels, g)) {
                        taken.Insert(glm::ivec3(v.x, 0, v.z));
                        out.push_back({g, s});
                    } else {
                        hung.Insert(v);
                        out.push_back({v, s, true});
                    }
                }
            }
        }
        return out;
    }
}
