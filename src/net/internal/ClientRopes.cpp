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

// Client::Impl: replicated ropes ([mech-2] session part, docs/design/mechanisms.md "Ropes with physics"). A client's rope is
// a picture and a use target: a scene::Rope entity with no constraint, its load the copy of the server's load (posed by
// the samples) or the mechanism copy of a chain. A cut is the server's (RopeCut); the jam of a cut chain comes as the
// mechanism's own MechanismMove.
namespace vortex::net {
    using namespace detail;

    void Client::Impl::MakeRope(uint32_t netId, const RopeState& state, uint32_t base) {
        if (ropes.contains(netId) || tombstones.contains(netId)) {
            ++stats.baselineDiscarded;
            return;
        }
        scene::Scene& scene = simulation->Scene();
        scene::Rope rope;
        rope.anchorVoxel = state.anchorVoxel;
        rope.attach = glm::vec3(state.attachQ) / 16.0f;
        rope.length = state.length;
        rope.flags = state.flags;
        rope.cut = state.cut;
        rope.cutFraction = static_cast<float>(state.cutFraction) / 65535.0f;
        rope.cutTick = state.cutTick;
        rope.holder = state.holder;
        const scene::Entity e = scene.Registry().create();
        scene.Registry().emplace<scene::Rope>(e, rope);
        ropes[netId] = RopeCopy{e, state.loadNetId, base};
        ++stats.ropesSpawned;
        RelinkRopes();
        sim::RefreshClimbVolumes(*simulation);
    }

    bool Client::Impl::RemoveRope(uint32_t netId) {
        const auto it = ropes.find(netId);
        if (it == ropes.end()) return false;
        simulation->Scene().Destroy(it->second.entity);
        ropes.erase(it);
        ++stats.ropesRemoved;
        sim::RefreshClimbVolumes(*simulation);
        return true;
    }

    uint64_t Client::Impl::RopeCheckTerm(scene::Entity rope) const {
        const scene::Rope* r = simulation->Scene().TryGet<scene::Rope>(rope);
        return r ? RopeTerm(*r) : 0;
    }

    void Client::Impl::ApplyRopeCut(const RopeCut& cut) {
        const auto it = ropes.find(cut.netId);
        if (it == ropes.end()) {
            ++stats.ignoredEntityEvents;
            return;
        }
        scene::Rope* r = simulation->Scene().TryGet<scene::Rope>(it->second.entity);
        if (!r || r->cut) return;
        r->cut = true;
        r->cutFraction = static_cast<float>(cut.fraction) / 65535.0f;
        r->cutTick = cut.tick;
        ++stats.ropeCuts;
        sim::RefreshClimbVolumes(*simulation);
    }

    void Client::Impl::PoseTethers() {
        scene::Scene& scene = simulation->Scene();
        const double up = static_cast<double>(welcome.player.eyeHeight) - 0.35;
        std::vector<RemotePlayerView> others;
        bool sampled = false;
        for (const auto& [netId, copy] : ropes) {
            const scene::Rope* r = scene.TryGet<scene::Rope>(copy.entity);
            if (!r || r->holder == 0) continue;
            glm::dvec3 feet(0.0);
            bool known = false;
            if (r->holder == welcome.slot + 1) {
                feet = glm::dvec3(player.position);
                known = true;
            } else {
                if (!sampled) {
                    others = remotes.Sample(serverTime.Now(), serverTime.Delay());
                    sampled = true;
                }
                for (const RemotePlayerView& o : others)
                    if (o.slot + 1 == r->holder) {
                        feet = glm::dvec3(o.position);
                        known = true;
                    }
            }
            if (known) sim::SetTetherHand(*simulation, copy.entity, feet + glm::dvec3(0.0, up, 0.0));
        }
    }

    void Client::Impl::RelinkRopes() {
        scene::Scene& scene = simulation->Scene();
        for (const auto& [netId, copy] : ropes) {
            scene::Rope* r = scene.TryGet<scene::Rope>(copy.entity);
            if (!r) continue;
            const auto c = copies.find(copy.loadNetId);
            r->load = c != copies.end() ? c->second.entity : scene::kNoEntity;
        }
    }

    void Client::Impl::ShiftRopeAttach(uint32_t loadNetId, const glm::ivec3& offset) {
        scene::Scene& scene = simulation->Scene();
        for (const auto& [netId, copy] : ropes) {
            if (copy.loadNetId != loadNetId) continue;
            scene::Rope* r = scene.TryGet<scene::Rope>(copy.entity);
            // A chain's attach point is in its mechanism's original model voxels (the pose carries modelOffset).
            if (r && (r->flags & scene::RopeFlag_Chain) == 0) r->attach -= glm::vec3(offset);
        }
    }
}
