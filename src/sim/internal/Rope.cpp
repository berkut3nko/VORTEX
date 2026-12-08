module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/type_precision.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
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

namespace vortex::sim {

    namespace {
        /// The world point of a load's model point `attachVoxel` (current model voxels).
        bool LoadPoint(const scene::Scene& scene, scene::Entity load, const glm::vec3& attachVoxel, float voxelSize, glm::dvec3& out) {
            if (!scene.IsValid(load)) return false;
            const scene::Transform* t = scene.TryGet<scene::Transform>(load);
            if (!t) return false;
            out = glm::dvec3(t->current.position) + glm::dvec3(t->current.rotation * (attachVoxel * voxelSize));
            return true;
        }

        /// The closest points of two segments: parameters s on [p0, p1] and t on [q0, q1].
        void ClosestOnSegments(const glm::dvec3& p0, const glm::dvec3& p1, const glm::dvec3& q0, const glm::dvec3& q1, double& s, double& t) {
            const glm::dvec3 d1 = p1 - p0, d2 = q1 - q0, r = p0 - q0;
            const double a = glm::dot(d1, d1), e = glm::dot(d2, d2), f = glm::dot(d2, r);
            if (a <= 1e-12 && e <= 1e-12) {
                s = t = 0.0;
                return;
            }
            if (a <= 1e-12) {
                s = 0.0;
                t = std::clamp(f / e, 0.0, 1.0);
                return;
            }
            const double c = glm::dot(d1, r);
            if (e <= 1e-12) {
                t = 0.0;
                s = std::clamp(-c / a, 0.0, 1.0);
                return;
            }
            const double b = glm::dot(d1, d2), denom = a * e - b * b;
            s = denom > 1e-12 ? std::clamp((b * f - c * e) / denom, 0.0, 1.0) : 0.0;
            t = (b * s + f) / e;
            if (t < 0.0) {
                t = 0.0;
                s = std::clamp(-c / a, 0.0, 1.0);
            } else if (t > 1.0) {
                t = 1.0;
                s = std::clamp((b - c) / a, 0.0, 1.0);
            }
        }

        bool Solid(const voxel::VoxelVolume& volume, const glm::ivec3& v) {
            const glm::ivec3 size = volume.Size();
            return v.x >= 0 && v.y >= 0 && v.z >= 0 && v.x < size.x && v.y < size.y && v.z < size.z && volume.Get(v.x, v.y, v.z) != 0;
        }
    }

    namespace {
        using I128 = __int128;
        I128 Dot(const glm::i64vec3& a, const glm::i64vec3& b) {
            return static_cast<I128>(a.x) * b.x + static_cast<I128>(a.y) * b.y + static_cast<I128>(a.z) * b.z;
        }
        glm::i64vec3 Cross(const glm::i64vec3& a, const glm::i64vec3& b) {
            return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
        }
        /// |p - [a, b]|^2 <= r^2, integer.
        bool PointNearSegment(const glm::i64vec3& p, const glm::i64vec3& a, const glm::i64vec3& b, I128 r2) {
            const glm::i64vec3 ab = b - a, ap = p - a;
            const I128 t = Dot(ap, ab), len2 = Dot(ab, ab);
            if (t <= 0 || len2 == 0) return Dot(ap, ap) <= r2;
            if (t >= len2) {
                const glm::i64vec3 bp = p - b;
                return Dot(bp, bp) <= r2;
            }
            // |ap|^2 |ab|^2 - t^2 = |ap x ab|^2: the squared distance times |ab|^2.
            const glm::i64vec3 c = Cross(ap, ab);
            return Dot(c, c) <= r2 * len2;
        }
    }

    glm::i64vec3 RopeQ(const glm::dvec3& metres, double voxelSize) {
        const double scale = 16.0 / voxelSize;
        return {std::llround(metres.x * scale), std::llround(metres.y * scale), std::llround(metres.z * scale)};
    }

    bool RopeSegmentsWithin(const glm::i64vec3& a, const glm::i64vec3& b, const glm::i64vec3& p, const glm::i64vec3& q, int64_t radiusQ) {
        const I128 r2 = static_cast<I128>(radiusQ) * radiusQ;
        if (PointNearSegment(a, p, q, r2) || PointNearSegment(b, p, q, r2) || PointNearSegment(p, a, b, r2) || PointNearSegment(q, a, b, r2))
            return true;
        // The closest points of the two lines, when both lie strictly inside their segments.
        const glm::i64vec3 d1 = b - a, d2 = q - p, r = a - p;
        const glm::i64vec3 n = Cross(d1, d2);
        const I128 denom = Dot(n, n);   // = |d1|^2 |d2|^2 - (d1.d2)^2
        if (denom == 0) return false;   // parallel: an end is the closest point, tested above
        const I128 a11 = Dot(d1, d1), b12 = Dot(d1, d2), e22 = Dot(d2, d2), c1 = Dot(d1, r), f2 = Dot(d2, r);
        const I128 sNum = b12 * f2 - c1 * e22, tNum = a11 * f2 - b12 * c1;
        if (sNum <= 0 || sNum >= denom || tNum <= 0 || tNum >= denom) return false;
        // The distance of the lines: |r . n| / |n|.
        const I128 rn = Dot(r, n);
        return rn * rn <= r2 * denom;   // |rn| < 2^70 for points closer than 10 km: no overflow
    }

    bool RopeSegmentMeetsSphere(const glm::i64vec3& a, const glm::i64vec3& b, const glm::i64vec3& centre, int64_t radiusQ, float* fraction) {
        const I128 r2 = static_cast<I128>(radiusQ) * radiusQ;
        const glm::i64vec3 ab = b - a, ac = centre - a;
        const I128 t = Dot(ac, ab), len2 = Dot(ab, ab);
        if (fraction) *fraction = len2 > 0 ? static_cast<float>(std::clamp(static_cast<double>(t) / static_cast<double>(len2), 0.0, 1.0)) : 0.0f;
        return PointNearSegment(centre, a, b, r2);
    }

    glm::dvec3 RopeAnchorPoint(const voxel::World& world, const glm::ivec3& anchorVoxel) {
        const double vs = world.VoxelSize();
        return (glm::dvec3(anchorVoxel) + glm::dvec3(0.5, 0.0, 0.5)) * vs;
    }

    float RopeStubLength(const Simulation& simulation, const Rope& rope) {
        if (!rope.cut) return 0.0f;
        const voxel::World& world = simulation.World();
        if (world.IsChunkLoaded(voxel::VoxelToChunk(rope.anchorVoxel)) && world.GetVoxel(rope.anchorVoxel) == 0) return 0.0f;
        return rope.cutFraction * rope.length;
    }

    std::vector<scene::Entity> RopesInOrder(const scene::Scene& scene) {
        std::vector<scene::Entity> out;
        for (const scene::Entity e : scene.Registry().view<const scene::Rope>()) out.push_back(e);
        std::sort(out.begin(), out.end(), [](scene::Entity a, scene::Entity b) { return static_cast<uint32_t>(a) < static_cast<uint32_t>(b); });
        return out;
    }

    scene::Entity CreateLoadRope(Simulation& simulation, const glm::ivec3& anchorVoxel, scene::Entity load, const glm::vec3& attachVoxel,
                                 uint8_t flags) {
        scene::Scene& scene = simulation.Scene();
        const scene::RigidBody* rigid = scene.IsValid(load) ? scene.TryGet<scene::RigidBody>(load) : nullptr;
        if (!rigid || rigid->motion != physics::MotionType::Dynamic) return scene::kNoEntity;
        const float vs = simulation.World().VoxelSize();
        const glm::dvec3 anchor = RopeAnchorPoint(simulation.World(), anchorVoxel);
        glm::dvec3 attach;
        if (!LoadPoint(scene, load, attachVoxel, vs, attach)) return scene::kNoEntity;
        const float length = static_cast<float>(glm::length(attach - anchor));
        const physics::ConstraintId constraint =
            simulation.Physics().CreateDistanceConstraint(glm::vec3(anchor), rigid->body, glm::vec3(attach), 0.0f, length);
        if (!constraint.IsValid()) return scene::kNoEntity;
        scene::Rope rope;
        rope.anchorVoxel = anchorVoxel;
        rope.load = load;
        rope.attach = attachVoxel;
        rope.length = length;
        rope.flags = static_cast<uint8_t>(flags & ~scene::RopeFlag_Chain);
        rope.constraint = constraint;
        rope.body = rigid->body;
        rope.lastAttach = attach;
        const scene::Entity e = scene.Registry().create();
        scene.Registry().emplace<scene::Rope>(e, rope);
        return e;
    }

    scene::Entity CreateChainRope(Simulation& simulation, const glm::ivec3& anchorVoxel, scene::Entity mechanism, const glm::vec3& attachVoxel) {
        scene::Scene& scene = simulation.Scene();
        if (!scene.IsValid(mechanism) || !scene.TryGet<scene::Mechanism>(mechanism)) return scene::kNoEntity;
        scene::Rope rope;
        rope.anchorVoxel = anchorVoxel;
        rope.load = mechanism;
        rope.attach = attachVoxel;
        rope.flags = scene::RopeFlag_Chain;
        const scene::Entity e = scene.Registry().create();
        scene.Registry().emplace<scene::Rope>(e, rope);
        glm::dvec3 a, b;
        if (RopeEnds(simulation, e, a, b)) {
            scene::Rope& made = scene.Registry().get<scene::Rope>(e);
            made.length = static_cast<float>(glm::length(b - a));
            made.lastAttach = b;
        }
        return e;
    }

    bool RopeEnds(const Simulation& simulation, scene::Entity rope, glm::dvec3& anchor, glm::dvec3& attach) {
        const scene::Scene& scene = simulation.Scene();
        const scene::Rope* r = scene.TryGet<scene::Rope>(rope);
        if (!r) return false;
        const float vs = simulation.World().VoxelSize();
        anchor = RopeAnchorPoint(simulation.World(), r->anchorVoxel);
        if ((r->flags & scene::RopeFlag_Tether) != 0) {
            // [mech-5] A tether runs from its holder's hand.
            anchor = r->lastAnchor;
            return LoadPoint(scene, r->load, r->attach, vs, attach);
        }
        if (r->load == scene::kNoEntity && (r->flags & scene::RopeFlag_Climb) != 0) {
            // [mech-5] A fixed climbing rope hangs straight down.
            attach = anchor - glm::dvec3(0.0, static_cast<double>(r->length), 0.0);
            return true;
        }
        if ((r->flags & scene::RopeFlag_Chain) != 0) {
            const scene::Mechanism* m = scene.IsValid(r->load) ? scene.TryGet<scene::Mechanism>(r->load) : nullptr;
            if (!m) return false;
            const MechanismPose pose = PoseAt(*m, PositionAt(*m, simulation.Tick()), vs);
            attach = pose.position + glm::dvec3(pose.rotation * ((r->attach - glm::vec3(m->modelOffset)) * vs));
            return true;
        }
        return LoadPoint(scene, r->load, r->attach, vs, attach);
    }

    void CutRope(Simulation& simulation, scene::Entity rope, float fraction, RopeCutCause cause, uint32_t tick, std::vector<RopeCutEvent>* events,
                 uint32_t lead) {
        scene::Scene& scene = simulation.Scene();
        scene::Rope* r = scene.TryGet<scene::Rope>(rope);
        if (!r || r->cut) return;
        simulation.Physics().DestroyConstraint(r->constraint);
        r->constraint = physics::ConstraintId{};
        r->cut = true;
        r->cutFraction = std::clamp(fraction, 0.0f, 1.0f);
        r->cutTick = tick;
        if (const scene::RigidBody* rigid = scene.IsValid(r->load) ? scene.TryGet<scene::RigidBody>(r->load) : nullptr)
            simulation.Physics().Activate(rigid->body);
        if (events) events->push_back({rope, tick, r->cutFraction, cause});
        if ((r->flags & scene::RopeFlag_Climb) != 0) {
            RefreshClimbVolumes(simulation);
            r = scene.TryGet<scene::Rope>(rope);
        }

        // A cut chain: its portcullis drops at its drop speed and jams shut. A drawbridge ([mech-3]) falls only when
        // its last chain is cut, in kChainDropTicks, and jams down.
        if ((r->flags & scene::RopeFlag_Chain) != 0 && scene.IsValid(r->load)) {
            if (scene::Mechanism* m = scene.TryGet<scene::Mechanism>(r->load); m && m->track.count > 0) {
                const bool bridge = m->desc.kind == MechanismKind::Drawbridge;
                bool held = false;
                if (bridge)
                    for (const auto [other, o] : scene.Registry().view<const scene::Rope>().each())
                        if (other != rope && !o.cut && o.load == r->load && (o.flags & scene::RopeFlag_Chain) != 0) held = true;
                if (!held) {
                    const MechanismSegment newest = m->track.Newest();
                    const uint32_t start = std::max(tick + std::max(lead, 1u), newest.startTick + 1);
                    const int16_t p0 = PositionAt(*m, start);
                    const uint16_t ticks = bridge ? (p0 == m->desc.minPos ? uint16_t{0} : kChainDropTicks)
                                                  : SegmentDuration(p0, m->desc.minPos, m->desc);
                    PushSegment(m->track, {start, p0, m->desc.minPos, ticks, static_cast<uint8_t>(newest.flags | scene::MechanismFlag_Jammed)});
                }
            }
        }
    }

    uint32_t CutRopesAlongRay(Simulation& simulation, const glm::dvec3& eye, const glm::vec3& dir, float maxDistance, uint32_t tick,
                              std::vector<RopeCutEvent>* events, uint32_t lead) {
        const double vs = simulation.World().VoxelSize();
        const glm::i64vec3 q0 = RopeQ(eye, vs);
        const glm::i64vec3 q1 = RopeQ(eye + glm::dvec3(glm::normalize(dir)) * static_cast<double>(maxDistance), vs);
        const int64_t reachQ = std::llround(static_cast<double>(kRopeRadius + kRopeAimForgiveness) * 16.0 / vs);
        const glm::i64vec3 ray = q1 - q0;
        struct Hit {
            I128 along;            // the rope's middle projected on the ray (x 2): the order
            uint32_t key;
            scene::Entity rope;
            float fraction;
        };
        std::vector<Hit> hits;
        for (const scene::Entity e : RopesInOrder(simulation.Scene())) {
            const scene::Rope& r = simulation.Scene().Registry().get<scene::Rope>(e);
            glm::dvec3 a, b;
            if (r.cut || (r.flags & scene::RopeFlag_Tether) != 0 || !RopeEnds(simulation, e, a, b)) continue;
            const glm::i64vec3 qa = RopeQ(a, vs), qb = RopeQ(b, vs);
            if (!RopeSegmentsWithin(qa, qb, q0, q1, reachQ)) continue;
            // Where on the rope: a picture value (the client splits its strand there), from the quantised ends.
            double s = 0.0, t = 0.0;
            ClosestOnSegments(glm::dvec3(qa), glm::dvec3(qb), glm::dvec3(q0), glm::dvec3(q1), s, t);
            hits.push_back({Dot(qa + qb - q0 - q0, ray), static_cast<uint32_t>(e), e, static_cast<float>(s)});
        }
        std::sort(hits.begin(), hits.end(), [](const Hit& x, const Hit& y) { return x.along < y.along || (x.along == y.along && x.key < y.key); });
        uint32_t cut = 0;
        for (const Hit& hit : hits) {
            if (cut == kMaxRopeCutsPerCast) break;
            CutRope(simulation, hit.rope, hit.fraction, RopeCutCause::Ray, tick, events, lead);
            ++cut;
        }
        return cut;
    }

    uint32_t CutRopesBySphere(Simulation& simulation, const voxel::SphereQ& sphere, uint32_t tick, std::vector<RopeCutEvent>* events, uint32_t lead) {
        const double vs = simulation.World().VoxelSize();
        const glm::i64vec3 centre(sphere.center);
        const int64_t radiusQ = static_cast<int64_t>(sphere.radius) + std::llround(static_cast<double>(kRopeRadius) * 16.0 / vs);
        uint32_t cut = 0;
        for (const scene::Entity e : RopesInOrder(simulation.Scene())) {
            const scene::Rope& r = simulation.Scene().Registry().get<scene::Rope>(e);
            glm::dvec3 a, b;
            if (r.cut || (r.flags & scene::RopeFlag_Tether) != 0 || !RopeEnds(simulation, e, a, b)) continue;
            float s = 0.0f;
            if (!RopeSegmentMeetsSphere(RopeQ(a, vs), RopeQ(b, vs), centre, radiusQ, &s)) continue;
            CutRope(simulation, e, s, RopeCutCause::Sphere, tick, events, lead);
            ++cut;
        }
        return cut;
    }

    void StepRopes(Simulation& simulation, uint32_t tick, std::vector<RopeCutEvent>* events, uint32_t lead) {
        scene::Scene& scene = simulation.Scene();
        voxel::World& world = simulation.World();
        const float vs = world.VoxelSize();
        for (const scene::Entity e : RopesInOrder(scene)) {
            scene::Rope* r = scene.TryGet<scene::Rope>(e);
            if (!r || r->cut || (r->flags & scene::RopeFlag_Tether) != 0) continue;   // [mech-5] tethers: StepTethers
            // The anchor turned to air (a loaded chunk only: an unloaded one is not known to be air).
            if (world.IsChunkLoaded(voxel::VoxelToChunk(r->anchorVoxel)) && world.GetVoxel(r->anchorVoxel) == 0) {
                CutRope(simulation, e, 0.0f, RopeCutCause::Anchor, tick, events, lead);
                continue;
            }
            if (r->load == scene::kNoEntity && (r->flags & scene::RopeFlag_Climb) != 0) continue;   // [mech-5] a fixed rope
            // The load or the mechanism is gone.
            const bool chain = (r->flags & scene::RopeFlag_Chain) != 0;
            const bool present = scene.IsValid(r->load) && (chain ? scene.TryGet<scene::Mechanism>(r->load) != nullptr
                                                                  : scene.TryGet<scene::RigidBody>(r->load) != nullptr);
            if (!present) {
                CutRope(simulation, e, 1.0f, RopeCutCause::LoadGone, tick, events, lead);
                continue;
            }
            if (chain) continue;
            // Scene::Damage re-made the load's body: the rope holds on when the attach point still lies in its model.
            const scene::RigidBody& rigid = scene.Registry().get<scene::RigidBody>(r->load);
            if (rigid.body != r->body || !simulation.Physics().IsValid(r->constraint)) {
                const scene::Transform* t = scene.TryGet<scene::Transform>(r->load);
                const scene::VoxelBody* v = scene.TryGet<scene::VoxelBody>(r->load);
                bool held = false;
                if (t && v && v->model) {
                    const glm::vec3 local = glm::conjugate(t->current.rotation) * (glm::vec3(r->lastAttach) - t->current.position) / vs;
                    if (Solid(v->model->Volume(), glm::ivec3(glm::floor(local)))) {
                        const glm::dvec3 anchor = RopeAnchorPoint(world, r->anchorVoxel);
                        r->constraint = simulation.Physics().CreateDistanceConstraint(glm::vec3(anchor), rigid.body, glm::vec3(r->lastAttach),
                                                                                       0.0f, r->length);
                        r->attach = local;
                        r->body = rigid.body;
                        held = r->constraint.IsValid();
                    }
                }
                if (!held) {
                    CutRope(simulation, e, 1.0f, RopeCutCause::LoadGone, tick, events, lead);
                    continue;
                }
            }
            glm::dvec3 a, b;
            if (RopeEnds(simulation, e, a, b)) r->lastAttach = b;
        }
    }

    math::AABB RopeCleatBox(const voxel::World& world, const Rope& rope) {
        const float vs = world.VoxelSize();
        const glm::vec3 lo = glm::vec3(rope.anchorVoxel - glm::ivec3(2)) * vs;
        const glm::vec3 hi = glm::vec3(rope.anchorVoxel + glm::ivec3(3)) * vs;
        return math::AABB(lo, hi);
    }

    UseResult ReleaseRope(Simulation& simulation, scene::Entity rope, uint32_t tick, std::vector<RopeCutEvent>* events, uint32_t lead) {
        scene::Rope* r = simulation.Scene().TryGet<scene::Rope>(rope);
        if (!r || r->cut || (r->flags & scene::RopeFlag_Cleat) == 0) return UseResult::NoTarget;
        if (r->anyDecision && tick - r->lastDecisionTick < kRopeBusyTicks) return UseResult::Busy;
        r->anyDecision = true;
        r->lastDecisionTick = tick;
        CutRope(simulation, rope, 0.0f, RopeCutCause::Released, tick, events, lead);
        return UseResult::None;
    }

    std::vector<scene::Entity> CreateTemplateRopes(Simulation& simulation, const RegionTemplate& t, std::span<const scene::Entity> mechanisms,
                                                   std::vector<scene::Entity>* loads) {
        std::vector<scene::Entity> made;
        const float vs = simulation.World().VoxelSize();
        for (const TemplateRope& tr : t.ropes) {
            scene::Entity rope = scene::kNoEntity, load = scene::kNoEntity;
            if (tr.load) {
                // The load hangs `drop` under the anchor point, its attach point the centre of its top face.
                const glm::vec3 size(tr.load->Volume().Size());
                const glm::vec3 attach(size.x * 0.5f, size.y, size.z * 0.5f);
                const glm::dvec3 anchor = RopeAnchorPoint(simulation.World(), tr.anchorVoxel);
                const glm::vec3 corner = glm::vec3(anchor) - glm::vec3(attach.x * vs, static_cast<float>(tr.drop) + attach.y * vs, attach.z * vs);
                load = simulation.Scene().CreateVoxelObject({.model = tr.load, .position = corner});
                if (load != scene::kNoEntity) rope = CreateLoadRope(simulation, tr.anchorVoxel, load, attach, tr.flags);
            } else if (tr.chain < 0 && (tr.flags & scene::RopeFlag_Climb) != 0 && tr.length > 0.0f) {
                rope = CreateFixedRope(simulation, tr.anchorVoxel, tr.length, tr.flags);   // [mech-5]
            } else if (tr.chain >= 0 && static_cast<size_t>(tr.chain) < mechanisms.size() && mechanisms[static_cast<size_t>(tr.chain)] != scene::kNoEntity) {
                rope = CreateChainRope(simulation, tr.anchorVoxel, mechanisms[static_cast<size_t>(tr.chain)], tr.attach);
            }
            made.push_back(rope);
            if (loads) loads->push_back(load);
        }
        RefreshClimbVolumes(simulation);
        return made;
    }

    // ---------------------------------------------------------------------------------------------
    //  [mech-5] Climbing ropes and the rope tool.
    // ---------------------------------------------------------------------------------------------

    scene::Entity CreateFixedRope(Simulation& simulation, const glm::ivec3& anchorVoxel, float length, uint8_t flags) {
        if (!(length > 0.0f) || !std::isfinite(length)) return scene::kNoEntity;
        scene::Rope rope;
        rope.anchorVoxel = anchorVoxel;
        rope.length = length;
        rope.flags = static_cast<uint8_t>((flags | scene::RopeFlag_Climb) & ~(scene::RopeFlag_Chain | scene::RopeFlag_Tether | scene::RopeFlag_Cleat));
        rope.lastAttach = RopeAnchorPoint(simulation.World(), anchorVoxel) - glm::dvec3(0.0, static_cast<double>(length), 0.0);
        scene::Scene& scene = simulation.Scene();
        const scene::Entity e = scene.Registry().create();
        scene.Registry().emplace<scene::Rope>(e, rope);
        RefreshClimbVolumes(simulation);
        return e;
    }

    ClimbVolume ClimbVolumeOf(const voxel::World& world, const Rope& rope) {
        const double q = 16.0 / static_cast<double>(world.VoxelSize());
        const int half = static_cast<int>(std::llround(static_cast<double>(kClimbHalfWidth) * q));
        const int length = static_cast<int>(std::llround(static_cast<double>(rope.length) * q));
        const int below = static_cast<int>(std::llround(static_cast<double>(kClimbReachBelow) * q));
        const int head = static_cast<int>(std::llround(static_cast<double>(kClimbHeadRoom) * q));
        const glm::ivec3 a = rope.anchorVoxel * 16 + glm::ivec3(8, 0, 8);   // the anchor point: the anchor voxel's bottom face centre
        ClimbVolume v;
        v.minQ = glm::ivec3(a.x - half, a.y - length - below, a.z - half);
        v.maxQ = glm::ivec3(a.x + half, std::max(a.y - head, a.y - length - below), a.z + half);
        // Live through the cut tick: the server steps that tick's players before its casts cut the rope.
        v.endTick = rope.cut ? rope.cutTick + 1 : std::numeric_limits<uint32_t>::max();
        return v;
    }

    void RefreshClimbVolumes(Simulation& simulation) {
        std::vector<ClimbVolume>& out = simulation.Climbs();
        out.clear();
        for (const auto [e, r] : simulation.Scene().Registry().view<const scene::Rope>().each())
            if ((r.flags & scene::RopeFlag_Climb) != 0 && (r.flags & scene::RopeFlag_Tether) == 0) out.push_back(ClimbVolumeOf(simulation.World(), r));
        const auto key = [](const ClimbVolume& v) { return std::tuple(v.minQ.x, v.minQ.y, v.minQ.z, v.maxQ.x, v.maxQ.y, v.maxQ.z, v.endTick); };
        std::sort(out.begin(), out.end(), [&key](const ClimbVolume& x, const ClimbVolume& y) { return key(x) < key(y); });
    }

    scene::Entity TetherOf(const Simulation& simulation, uint8_t holder) {
        if (holder == 0) return scene::kNoEntity;
        for (const auto [e, r] : simulation.Scene().Registry().view<const scene::Rope>().each())
            if ((r.flags & scene::RopeFlag_Tether) != 0 && r.holder == holder) return e;
        return scene::kNoEntity;
    }

    scene::Entity FindTetherTarget(const Simulation& simulation, const glm::dvec3& eye, const glm::vec3& dir, glm::vec3& attach) {
        const scene::Scene& scene = simulation.Scene();
        const physics::PhysicsWorld& physics = simulation.Physics();
        const glm::vec3 d = glm::normalize(dir);
        const uint8_t layers = physics::LayerBit(physics::Layer::Dynamic) | physics::LayerBit(physics::Layer::Rubble);
        const physics::RayHit body = physics.Raycast(glm::vec3(eye), d, kTetherReach, layers);
        if (!body.hit) return scene::kNoEntity;
        const voxel::WorldRayHit ground = simulation.World().Raycast(eye, d, kTetherReach);
        if (ground.hit && ground.distance < body.distance) return scene::kNoEntity;   // the terrain is in front
        const scene::Entity e = scene.EntityFromUserData(body.userData);
        if (e == scene::kNoEntity || !scene.IsValid(e)) return scene::kNoEntity;
        const scene::RigidBody* rigid = scene.TryGet<scene::RigidBody>(e);
        if (!rigid || rigid->motion != physics::MotionType::Dynamic || scene.TryGet<scene::Mechanism>(e) || scene.TryGet<scene::Held>(e))
            return scene::kNoEntity;
        for (const auto [other, r] : scene.Registry().view<const scene::Rope>().each())
            if (r.load == e && !r.cut) return scene::kNoEntity;   // one rope a body
        const scene::Transform* t = scene.TryGet<scene::Transform>(e);
        if (!t) return scene::kNoEntity;
        attach = glm::conjugate(t->current.rotation) * (body.position - t->current.position) / simulation.World().VoxelSize();
        return e;
    }

    RopeToolResult UseRopeTool(Simulation& simulation, uint8_t holder, const glm::dvec3& hand, const glm::dvec3& eye, const glm::vec3& dir,
                               RopeToolChange& change) {
        change = RopeToolChange{};
        if (holder == 0) return RopeToolResult::NoTarget;
        scene::Scene& scene = simulation.Scene();
        const float vs = simulation.World().VoxelSize();
        if (const scene::Entity tether = TetherOf(simulation, holder); tether != scene::kNoEntity) {
            const scene::Rope held = scene.Registry().get<scene::Rope>(tether);
            change.ended = tether;
            scene.Destroy(tether);
            // Tie it to the terrain the holder looks at, near enough: a load rope from that voxel.
            const glm::vec3 d = glm::normalize(dir);
            const voxel::WorldRayHit ground = simulation.World().Raycast(eye, d, kTetherTieReach);
            if (ground.hit && scene.IsValid(held.load)) {
                const glm::ivec3 anchorVoxel = ground.voxel;
                {
                    glm::dvec3 attach;
                    if (LoadPoint(scene, held.load, held.attach, vs, attach) &&
                        glm::length(attach - RopeAnchorPoint(simulation.World(), anchorVoxel)) <= static_cast<double>(kTetherBreakLength)) {
                        change.made = CreateLoadRope(simulation, anchorVoxel, held.load, held.attach, 0);
                        if (change.made != scene::kNoEntity) return RopeToolResult::Tied;
                    }
                }
            }
            return RopeToolResult::LetGo;
        }
        glm::vec3 attach;
        const scene::Entity body = FindTetherTarget(simulation, eye, dir, attach);
        if (body == scene::kNoEntity) return RopeToolResult::NoTarget;
        glm::dvec3 point;
        if (!LoadPoint(scene, body, attach, vs, point)) return RopeToolResult::NoTarget;
        scene::Rope rope;
        rope.load = body;
        rope.attach = attach;
        rope.length = std::max(kTetherMinLength, static_cast<float>(glm::length(point - hand)));
        rope.flags = scene::RopeFlag_Tether;
        rope.holder = holder;
        rope.lastAnchor = hand;
        rope.lastAttach = point;
        if (const scene::RigidBody* rigid = scene.TryGet<scene::RigidBody>(body)) rope.body = rigid->body;
        change.made = scene.Registry().create();
        scene.Registry().emplace<scene::Rope>(change.made, rope);
        return RopeToolResult::Attached;
    }

    void StepTethers(Simulation& simulation, float dt, const std::function<bool(uint8_t, glm::dvec3&, bool&)>& handOf,
                     std::vector<scene::Entity>* gone) {
        scene::Scene& scene = simulation.Scene();
        physics::PhysicsWorld& physics = simulation.Physics();
        const float vs = simulation.World().VoxelSize();
        for (const scene::Entity e : RopesInOrder(scene)) {
            scene::Rope* r = scene.TryGet<scene::Rope>(e);
            if (!r || (r->flags & scene::RopeFlag_Tether) == 0) continue;
            glm::dvec3 hand(0.0), point(0.0);
            bool reeling = false;
            const scene::RigidBody* rigid = scene.IsValid(r->load) ? scene.TryGet<scene::RigidBody>(r->load) : nullptr;
            const bool alive = handOf(r->holder, hand, reeling) && rigid && rigid->motion == physics::MotionType::Dynamic &&
                               !scene.TryGet<scene::Held>(r->load) && LoadPoint(scene, r->load, r->attach, vs, point);
            const double apart = alive ? glm::length(point - hand) : 0.0;
            if (!alive || apart > static_cast<double>(kTetherBreakLength)) {
                if (gone) gone->push_back(e);
                scene.Destroy(e);
                continue;
            }
            r->lastAnchor = hand;
            r->lastAttach = point;
            if (reeling) r->length = std::max(kTetherMinLength, r->length - kTetherReelSpeed * dt);
            const double over = apart - static_cast<double>(r->length);
            if (over <= 0.0 || apart < 1.0e-6) continue;
            // Taut: the radial velocity toward the hand is at least the pull (a capped spring); the rest is kept.
            const glm::vec3 toward = glm::vec3((hand - point) / apart);
            const physics::BodyState state = physics.GetState(rigid->body);
            const float radial = glm::dot(state.linearVelocity, toward);
            const float want = std::min(kTetherPullSpeed, static_cast<float>(over) * kTetherPullGain);
            if (radial >= want) continue;
            physics.Activate(rigid->body);
            physics.SetVelocity(rigid->body, state.linearVelocity + toward * (want - radial), state.angularVelocity);
        }
    }

    void SetTetherHand(Simulation& simulation, scene::Entity rope, const glm::dvec3& hand) {
        if (scene::Rope* r = simulation.Scene().TryGet<scene::Rope>(rope)) r->lastAnchor = hand;
    }

}
