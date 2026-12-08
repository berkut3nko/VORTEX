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

    void Client::Impl::MakeRope(uint32_t netId, const RopeState& state) {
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
        const scene::Entity e = scene.Registry().create();
        scene.Registry().emplace<scene::Rope>(e, rope);
        ropes[netId] = RopeCopy{e, state.loadNetId};
        ++stats.ropesSpawned;
        RelinkRopes();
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
