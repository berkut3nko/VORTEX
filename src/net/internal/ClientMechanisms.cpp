module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.math;
import vortex.fx;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;
import :client_impl;

// Client::Impl: mechanism copies and holding (docs/design/mechanisms.md "Replication", "Prediction and replication"). [mech-1]
namespace vortex::net {
    using namespace detail;

    namespace {
        constexpr uint8_t kHoldButtons = sim::PlayerButton_Use | sim::PlayerButton_Cast;
        constexpr uint32_t kNoticeTicks = 60;
    }

    uint64_t Client::Impl::CheckHash(const Copy& c) const {
        const scene::Scene& scene = simulation->Scene();
        if (c.mechanism)
            if (const scene::Mechanism* m = scene.TryGet<scene::Mechanism>(c.entity); m && m->track.count > 0)
                return c.modelHash ^ MechanismTerm(m->track.Newest(), m->track.Newest().flags, m->modelOffset);
        if (c.held && c.holdConfirmed) return c.modelHash ^ HeldTerm(c.holder, c.relYaw, c.holdSince);
        return c.modelHash;
    }

    void Client::Impl::InstallMechanism(uint32_t netId, const MechanismState& state) {
        const auto it = copies.find(netId);
        if (it == copies.end() || state.segments.empty()) return;
        Copy& c = it->second;
        scene::Scene& scene = simulation->Scene();
        scene::RigidBody* rigid = scene.TryGet<scene::RigidBody>(c.entity);
        const scene::VoxelBody* voxels = scene.TryGet<scene::VoxelBody>(c.entity);
        if (!rigid || !voxels || !voxels->model) return;
        scene::Mechanism m;
        m.desc = state.desc;
        m.spawnVoxel = state.spawnVoxel;
        m.quarterTurns = state.quarterTurns;
        m.modelOffset = state.modelOffset;
        m.linkedNetId = state.linkedNetId;
        for (const scene::MechanismSegment& s : state.segments) sim::PushSegment(m.track, s);
        m.swept = sim::SweptBounds(m, voxels->model->Volume().Size(), simulation->World().VoxelSize());
        rigid->motion = physics::MotionType::Kinematic;
        scene.Registry().emplace_or_replace<scene::Mechanism>(c.entity, m);
        c.mechanism = true;
        c.resting = true;
        c.motion = static_cast<uint8_t>(physics::MotionType::Kinematic);
        RelinkMechanisms();
        PoseMechanismCopy(c, PoseTick());
    }

    void Client::Impl::RelinkMechanisms() {
        scene::Scene& scene = simulation->Scene();
        for (const auto& [netId, c] : copies) {
            if (!c.mechanism) continue;
            scene::Mechanism* m = scene.TryGet<scene::Mechanism>(c.entity);
            if (!m) continue;
            m->linked = scene::kNoEntity;
            if (const auto t = copies.find(m->linkedNetId); m->linkedNetId != 0 && t != copies.end() && t->second.mechanism) m->linked = t->second.entity;
        }
    }

    void Client::Impl::PoseMechanismCopy(const Copy& c, uint32_t tick) {
        scene::Scene& scene = simulation->Scene();
        const scene::Mechanism* m = scene.TryGet<scene::Mechanism>(c.entity);
        if (!m || m->track.count == 0) return;
        const sim::MechanismPose pose = sim::PoseAt(*m, sim::PositionAt(*m, tick), simulation->World().VoxelSize());
        scene.SetTransform(c.entity, glm::vec3(pose.position), pose.rotation, true);
        const physics::BodyId body = BodyOf(c.entity);
        simulation->Physics().SetVelocity(body, glm::vec3(0.0f), glm::vec3(0.0f));
        simulation->Physics().SetLayer(body, sim::MechanismLayer(*m, tick));
    }

    sim::PlayerZones Client::Impl::ZonesAt(uint32_t tick, bool spellMove) const {
        sim::TeamId team = sim::kNoTeam;
        for (const RosterEntry& e : roster.players)
            if (e.slot == welcome.slot) team = e.team;
        return {&simulation->Zones(), &simulation->World(), tick, static_cast<uint8_t>(1u << team), spellMove};
    }

    void Client::Impl::PrepareStep(uint32_t tick) {
        FreshColliders();
        sim::PoseMechanisms(*simulation, tick, sim::PlayerReach(player.position, welcome.player));
        sim::PushOutOfMechanisms(*simulation, tick, player, character, welcome.player);
    }

    uint32_t Client::Impl::NetIdOfEntity(scene::Entity entity) const {
        if (entity == scene::kNoEntity) return 0;
        for (const auto& [netId, c] : copies)
            if (c.entity == entity) return netId;
        return 0;
    }

    void Client::Impl::ApplyHold(uint32_t netId, uint8_t holder, uint16_t relYaw, uint32_t tick) {
        const auto it = copies.find(netId);
        if (it == copies.end()) return;
        Copy& c = it->second;
        sim::HoldChange change;
        change.entity = c.entity;
        change.hold = true;
        change.holder = holder;
        change.relYaw = relYaw;
        change.tick = tick;
        sim::ApplyHoldChange(*simulation, c.entity, change);
        c.held = true;
        c.holdConfirmed = true;
        c.holder = holder;
        c.relYaw = relYaw;
        c.holdSince = tick;
        c.resting = false;
        bodies.Restart(netId, tick);
        if (holder != welcome.slot) {
            if (heldNetId == netId) heldNetId = 0;           // another player's now: the own prediction lost it
            if (holdPending && holdPending->netId == netId) holdPending.reset();
            return;
        }
        if (holdPending && !holdPending->drop && holdPending->netId != netId) UndoPickup();
        heldNetId = netId;
        if (holdPending && !holdPending->drop) {
            holdPending.reset();
            latchedOut = latchedEdges;        // the presses made while it was pending go out now
            latchedEdges = 0;
        }
        ++stats.holdsConfirmed;
    }

    void Client::Impl::ApplyRelease(const EntityRelease& r) {
        const auto it = copies.find(r.netId);
        if (it == copies.end()) return;
        Copy& c = it->second;
        // The server dragged the body: its samples before and after the release are one motion, so the copy is not
        // moved here and its samples are kept (mechanisms.md "The drag in a session").
        simulation->Scene().Registry().remove<scene::Held>(c.entity);
        const bool own = c.holder == welcome.slot || heldNetId == r.netId;
        c.held = false;
        c.holdConfirmed = false;
        c.resting = false;
        const physics::BodyId body = BodyOf(c.entity);
        simulation->Physics().SetLayer(body, MovingLayer(body));
        if (!own) return;
        if (heldNetId == r.netId) heldNetId = 0;
        if (holdPending && holdPending->netId == r.netId) holdPending.reset();
        heldPinned = false;
        if (r.reason == static_cast<uint8_t>(sim::HoldEnd::Pinned) || r.reason == static_cast<uint8_t>(sim::HoldEnd::Damaged)) {
            holdNotice = r.reason == static_cast<uint8_t>(sim::HoldEnd::Pinned) ? "Dropped - blocked" : "Dropped - hit";
            holdNoticeTicks = kNoticeTicks;
        }
        ++stats.holdReleases;
    }

    void Client::Impl::PredictHold(const sim::PlayerStepResult& r, const sim::PlayerInput& input) {
        const uint8_t pressed = static_cast<uint8_t>(r.pressed & kHoldButtons);
        if (pressed == 0 || holdPending) return;
        if (heldNetId != 0) {
            // A drop or a throw: the drag picture ends, the copy follows the server's samples.
            holdPending = HoldPending{heldNetId, input.tick, true};
            ++stats.dropsPredicted;
            return;
        }
        if ((pressed & sim::PlayerButton_Use) == 0) return;
        const sim::UseTargetHooks hooks = MakeUseHooks();
        const glm::dvec3 eye = glm::dvec3(player.position) + glm::dvec3(0.0, static_cast<double>(welcome.player.eyeHeight), 0.0);
        sim::UseTarget t;
        if (!sim::FindUseTarget(*simulation, eye, sim::LookDirection(input.yaw, input.pitch), input.tick, t, &hooks) ||
            t.kind != sim::UseTargetKind::Holdable)
            return;
        // What the own player stands on is not a pick-up (the server refuses it Busy): sent unpredicted.
        if (BodyOf(t.entity) == simulation->Physics().GetCharacterState(character).groundBody) {
            holdNotice = "Occupied";
            holdNoticeTicks = kNoticeTicks;
            return;
        }
        const uint32_t netId = NetIdOfEntity(t.entity);
        const auto it = copies.find(netId);
        if (it == copies.end()) return;
        Copy& c = it->second;
        const scene::Transform* transform = simulation->Scene().TryGet<scene::Transform>(c.entity);
        HoldPending p{netId, input.tick, false};
        if (transform) {
            p.position = transform->current.position;
            p.rotation = transform->current.rotation;
        }
        sim::HoldChange change;
        change.entity = c.entity;
        change.hold = true;
        change.holder = welcome.slot;
        change.relYaw = sim::RelYawAtPickup(p.rotation, input.yaw);
        change.tick = input.tick;
        sim::ApplyHoldChange(*simulation, c.entity, change);
        c.held = true;
        c.holdConfirmed = false;
        c.holder = welcome.slot;
        c.relYaw = change.relYaw;
        c.holdSince = input.tick;
        holdPending = p;
        heldNetId = netId;
        latchedEdges = 0;
        ++stats.pickupsPredicted;
    }

    sim::UseTargetHooks Client::Impl::MakeUseHooks() const {
        sim::UseTargetHooks hooks;
        hooks.holdable = [this](scene::Entity e) {
            if (!sim::IsHoldableShape(*simulation, e)) return false;
            const auto it = copies.find(NetIdOfEntity(e));
            return it != copies.end() && it->second.motion == static_cast<uint8_t>(physics::MotionType::Dynamic) && !it->second.held;
        };
        hooks.key = [this](scene::Entity e) { return NetIdOfEntity(e); };
        return hooks;
    }

    void Client::Impl::ShowLeadCue(const Copy& c) {
        const scene::Mechanism* m = simulation->Scene().TryGet<scene::Mechanism>(c.entity);
        if (!m || m->track.count == 0) return;
        const float vs = simulation->World().VoxelSize();
        const sim::MechanismPose pose = sim::PoseAt(*m, sim::PositionAt(*m, PoseTick()), vs);
        glm::vec3 local = glm::vec3(m->desc.pivotQ) / 16.0f;
        if (m->desc.kind == scene::MechanismKind::Portcullis)
            local = glm::vec3((m->desc.blockBox.min.x + m->desc.blockBox.max.x) * 0.5f, static_cast<float>(m->desc.blockBox.max.y),
                              (m->desc.blockBox.min.z + m->desc.blockBox.max.z) * 0.5f);
        local -= glm::vec3(m->modelOffset);
        const glm::dvec3 at = pose.position + glm::dvec3(pose.rotation * (local * vs));
        fx::SpawnVoxelBreak(simulation->Particles(), at, glm::vec3(0.40f, 0.29f, 0.18f), vs, glm::vec3(0.0f, 1.0f, 0.0f));
    }

    void Client::Impl::UndoPickup() {
        if (!holdPending || holdPending->drop) return;
        const HoldPending p = *holdPending;
        holdPending.reset();
        latchedEdges = 0;
        if (heldNetId == p.netId) heldNetId = 0;
        ++stats.holdRefused;
        const auto it = copies.find(p.netId);
        if (it == copies.end()) return;
        Copy& c = it->second;
        if (c.holdConfirmed) return;
        scene::Scene& scene = simulation->Scene();
        scene.Registry().remove<scene::Held>(c.entity);
        c.held = false;
        const physics::BodyId body = BodyOf(c.entity);
        scene.SetTransform(c.entity, p.position, p.rotation, true);
        simulation->Physics().SetVelocity(body, glm::vec3(0.0f), glm::vec3(0.0f));
        simulation->Physics().SetLayer(body, c.resting ? physics::Layer::Dynamic : MovingLayer(body));
    }

    void Client::Impl::ResolveHold(const Snapshot& snap) {
        if (holdPending && !holdPending->drop && snap.lastUseTick >= holdPending->inputTick) {
            const auto it = copies.find(holdPending->netId);
            if (it == copies.end() || !it->second.holdConfirmed) UndoPickup();
        }
    }

    void Client::Impl::PoseHeld(const sim::PlayerInput& input) {
        if (holdNoticeTicks > 0 && --holdNoticeTicks == 0) holdNotice.clear();
        heldPinned = false;
        // The own held copy is drawn by the picture while it is held and no drop is pending; other held copies move
        // from their samples (MoveCopies).
        const bool draw = heldNetId != 0 && predicting && !(holdPending && holdPending->drop);
        const auto it = draw ? copies.find(heldNetId) : copies.end();
        if (it == copies.end() || !it->second.held) {
            EndDrag();
            return;
        }
        DrawDrag(it->first, it->second, input, nextTick - 1);
    }

    void Client::Impl::DrawDrag(uint32_t netId, const Copy& c, const sim::PlayerInput& input, uint32_t tick) {
        scene::Scene& scene = simulation->Scene();
        const scene::VoxelBody* voxels = scene.TryGet<scene::VoxelBody>(c.entity);
        if (!voxels || !voxels->model) return;
        physics::PhysicsWorld& physics = simulation->Physics();
        const physics::BodyId body = BodyOf(c.entity);
        const float dt = Dt();
        const glm::vec3 half = glm::vec3(voxels->model->Volume().Size()) * (0.5f * simulation->World().VoxelSize());
        if (!drag.active || drag.netId != netId) {
            const physics::BodyState state = physics.GetState(body);
            drag = DragPicture{};
            drag.active = true;
            drag.netId = netId;
            drag.rotation = state.rotation;
            drag.centre = state.position + state.rotation * half;
            dragFadeNetId = 0;
            dragFade = glm::vec3(0.0f);
        }
        // The correction: the newest server sample against the picture at that sample's tick. The ring takes the same
        // step, so one difference is taken once, 10 % a tick.
        uint32_t sampleTick = 0;
        BodyPose sample;
        if (bodies.Newest(netId, sampleTick, sample)) {
            const auto& slot = drag.ring[sampleTick % drag.ring.size()];
            if (slot.first == sampleTick) {
                const glm::vec3 step = (sample.position + sample.rotation * half - slot.second) * kDragCorrection;
                drag.centre += step;
                for (auto& entry : drag.ring) entry.second += step;
            }
            drag.rotation = glm::slerp(drag.rotation, sample.rotation, kDragTurnToServer);
        }
        // The spring of the server, toward the predicted player's hold point; gravity integrated here (no Jolt).
        const sim::HoldEnv env{welcome.player, playArea, {}};
        const sim::HeldPose goal = sim::HeldPoseAt(*simulation, c.entity, player.position, input.yaw, sim::HoldPitch(input.pitch), env, tick);
        const glm::vec3 goalCentre = glm::vec3(goal.pose.position) + goal.pose.rotation * half;
        const glm::vec3 gravity = physics.Gravity();
        const sim::DragMotion m = sim::DragVelocities(drag.centre, drag.velocity, drag.rotation, drag.spin, goalCentre, goal.pose.rotation,
                                                      player.velocity, physics.GetMass(body), gravity, dt);
        drag.velocity = m.linear + gravity * dt;
        drag.spin = m.spin;
        drag.centre += drag.velocity * dt;
        const glm::quat w(0.0f, drag.spin.x, drag.spin.y, drag.spin.z);
        drag.rotation = glm::normalize(drag.rotation + (w * drag.rotation) * (0.5f * dt));
        drag.ring[tick % drag.ring.size()] = {tick, drag.centre};
        heldPinned = glm::length(goalCentre - drag.centre) > sim::kDragStrainDistance;
        physics.MoveKinematic(body, drag.centre - drag.rotation * half, drag.rotation, dt);
    }

    void Client::Impl::EndDrag() {
        if (!drag.active) return;
        const uint32_t netId = drag.netId;
        drag = DragPicture{};
        const auto it = copies.find(netId);
        if (it == copies.end() || it->second.resting) return;   // a refused pick-up: UndoPickup put it back
        BodyPose sample;
        if (!bodies.Sample(netId, bodyTime + 1.0, static_cast<double>(Dt()), sample)) return;
        const physics::BodyId body = BodyOf(it->second.entity);
        dragFadeNetId = netId;
        dragFade = simulation->Physics().GetState(body).position - sample.position;
        simulation->Physics().MoveKinematic(body, sample.position + dragFade, sample.rotation, Dt());
    }
}
