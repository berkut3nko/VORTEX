module;

#include <entt/entt.hpp>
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
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;
import :server_impl;

// Server::Impl: ropes in a session ([mech-2] session part, docs/design/mechanisms.md "Ropes with physics", "Cutting a rope
// (server, integer)", "Replication"). A rope is no body: it has a NetId of the shared counter and lives in its zone's
// `ropes` map, as the template lights do; its load is an ordinary replicated body, a chain's mechanism a mechanism.
namespace vortex::net {
    using namespace detail;

    void Server::Impl::BuildYardRopes(const sim::RegionTemplate& yard) {
        if (yard.ropes.empty() || failed) return;
        sim::Simulation& simulation = *zone->simulation;
        std::vector<scene::Entity> loads;
        const std::vector<scene::Entity> made = sim::CreateTemplateRopes(simulation, yard, zone->mechanisms, &loads);
        // The loads first (a client makes a rope's load when it can; a rope whose load is not there yet waits for it).
        for (const scene::Entity load : loads)
            if (load != scene::kNoEntity) EmitObjectSpawn(sim::Replicate(simulation, load, false), load);
        for (const scene::Entity rope : made) {
            if (rope == scene::kNoEntity) continue;
            EntitySpawn spawn;
            spawn.netId = sim::AllocateNetId(simulation);
            spawn.kind = EntityKind::Rope;
            zone->ropes[spawn.netId] = rope;
            if (MakeRopeState(rope, spawn.rope)) Emit(spawn);
        }
        stats.ropes = static_cast<uint32_t>(zone->ropes.size());
        Log::Info("Ropes: server: {} ropes built ({} loads)", zone->ropes.size(),
                  std::count_if(loads.begin(), loads.end(), [](scene::Entity e) { return e != scene::kNoEntity; }));
    }

    uint32_t Server::Impl::RopeNetIdOf(scene::Entity rope) const {
        for (const auto& [netId, entity] : zone->ropes)
            if (entity == rope) return netId;
        return 0;
    }

    bool Server::Impl::MakeRopeState(scene::Entity rope, RopeState& out) const {
        const scene::Rope* r = zone->simulation->Scene().TryGet<scene::Rope>(rope);
        if (!r) return false;
        out = RopeState{};
        out.anchorVoxel = r->anchorVoxel;
        out.loadNetId = NetIdOf(r->load);
        out.attachQ = glm::ivec3(glm::round(r->attach * 16.0f));
        out.length = r->length;
        out.flags = static_cast<uint8_t>(r->flags & kRopeFlagsMask);
        out.cut = r->cut;
        out.cutFraction = static_cast<uint16_t>(std::lround(std::clamp(r->cutFraction, 0.0f, 1.0f) * 65535.0f));
        out.cutTick = r->cutTick;
        return true;
    }

    void Server::Impl::EmitRopeCuts(std::span<const sim::RopeCutEvent> cuts) {
        const scene::Scene& scene = zone->simulation->Scene();
        for (const sim::RopeCutEvent& c : cuts) {
            const uint32_t netId = RopeNetIdOf(c.rope);
            if (netId == 0 || failed) continue;
            const uint16_t fraction = static_cast<uint16_t>(std::lround(std::clamp(c.fraction, 0.0f, 1.0f) * 65535.0f));
            Emit(RopeCut{netId, c.tick, fraction, static_cast<uint8_t>(c.cause)});
            ++stats.ropeCuts;
            // A cut chain jammed its mechanism (sim::CutRope pushed the segment): the segment travels after the cut.
            const scene::Rope* r = scene.TryGet<scene::Rope>(c.rope);
            if (!r || (r->flags & scene::RopeFlag_Chain) == 0 || !scene.IsValid(r->load)) continue;
            const scene::Mechanism* m = scene.TryGet<scene::Mechanism>(r->load);
            const uint32_t mechanismId = NetIdOf(r->load);
            // Only a cut that jammed it now: a drawbridge's first chain of two moves nothing.
            if (!m || m->track.count == 0 || mechanismId == 0 || (m->track.Newest().flags & scene::MechanismFlag_Jammed) == 0 ||
                m->track.Newest().startTick <= c.tick)
                continue;
            Emit(MechanismMove{mechanismId, m->track.Newest()});
            ++stats.mechanismMoves;
        }
    }

    void Server::Impl::StepRopeCuts(uint32_t tick) {
        if (zone->ropes.empty()) return;
        ropeCutScratch.clear();
        sim::StepRopes(*zone->simulation, tick, &ropeCutScratch, RopeLead());
        EmitRopeCuts(ropeCutScratch);
    }

    sim::UseResult Server::Impl::UseRope(scene::Entity rope, uint32_t now) {
        ropeCutScratch.clear();
        const sim::UseResult result = sim::ReleaseRope(*zone->simulation, rope, now, &ropeCutScratch, RopeLead());
        EmitRopeCuts(ropeCutScratch);
        return result;
    }

    void Server::Impl::CutRopesOnMissedRay(const sim::ActionRequest& request) {
        if (zone->ropes.empty()) return;
        ropeCutScratch.clear();
        sim::CutRopesAlongRay(*zone->simulation, request.eye, request.dir, aimRules.range, Tick(), &ropeCutScratch, RopeLead());
        EmitRopeCuts(ropeCutScratch);
    }

    void Server::Impl::StepWinches(uint32_t tick) {
        if (zone->mechanisms.empty()) return;
        sim::Simulation& simulation = *zone->simulation;
        for (auto& [id, p] : PlayersBySlot()) {
            const Player& pl = *p->player;
            if (!InZone(*p) || !pl.anyInput || (pl.last.buttons & sim::PlayerButton_Use) == 0) continue;
            if (Lives() && fighters[p->slot].dead) continue;
            const glm::dvec3 eye = glm::dvec3(pl.state.position) + glm::dvec3(0.0, static_cast<double>(settings.player.eyeHeight), 0.0);
            sim::NoteWinchHolder(simulation, p->slot, eye, sim::LookDirection(pl.last.yaw, pl.last.pitch), tick);
        }
        winchScratch.clear();
        sim::StepWinches(simulation, tick, RopeLead(), winchScratch);
        if (!winchScratch.empty()) EmitMechanismChanges(winchScratch);
    }

    uint32_t Server::Impl::RopeLead() const {
        uint32_t lead = sim::kMechanismLeadMin;
        for (const auto& [id, p] : peers)
            if (p.joined && p.player) lead = std::max(lead, LeadOf(id, *p.player));
        return lead;
    }
}
