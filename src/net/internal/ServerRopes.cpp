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
        out.holder = r->holder;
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
            if (Lives() && fight.fighters[p->slot].dead) continue;
            const glm::dvec3 eye = glm::dvec3(pl.state.position) + glm::dvec3(0.0, static_cast<double>(settings.player.eyeHeight), 0.0);
            sim::NoteWinchHolder(simulation, p->slot, eye, sim::LookDirection(pl.last.yaw, pl.last.pitch), tick, fight.fighters[p->slot].team);
        }
        winchScratch.clear();
        sim::StepWinches(simulation, tick, RopeLead(), winchScratch);
        if (!winchScratch.empty()) EmitMechanismChanges(winchScratch);
    }

    glm::dvec3 Server::Impl::HandOf(const Player& pl) const {
        return glm::dvec3(pl.state.position) + glm::dvec3(0.0, static_cast<double>(settings.player.eyeHeight) - 0.35, 0.0);
    }

    void Server::Impl::SpawnRope(scene::Entity rope) {
        EntitySpawn spawn;
        spawn.netId = sim::AllocateNetId(*zone->simulation);
        spawn.kind = EntityKind::Rope;
        zone->ropes[spawn.netId] = rope;
        if (MakeRopeState(rope, spawn.rope)) Emit(spawn);
    }

    void Server::Impl::DespawnRope(scene::Entity rope) {
        const uint32_t netId = RopeNetIdOf(rope);
        if (netId == 0) return;
        zone->ropes.erase(netId);
        Emit(EntityDespawn{netId, scene::DespawnReason::Destroyed});
    }

    void Server::Impl::PlayerRopeTool(Peer& p, const sim::PlayerInput& input) {
        if (!InZone(p) || failed) return;
        Player& pl = *p.player;
        sim::Simulation& simulation = *zone->simulation;
        const glm::dvec3 eye = glm::dvec3(pl.state.position) + glm::dvec3(0.0, static_cast<double>(settings.player.eyeHeight), 0.0);
        const glm::vec3 dir = sim::LookDirection(input.yaw, input.pitch);
        sim::RopeToolChange change;
        const uint8_t holder = static_cast<uint8_t>(p.slot + 1);
        const sim::RopeToolResult result = sim::UseRopeTool(simulation, holder, HandOf(pl), eye, dir, change);
        if (change.ended != scene::kNoEntity) {
            DespawnRope(change.ended);
            ++stats.tethersEnded;
        }
        if (change.made != scene::kNoEntity) {
            // Only a replicated body takes a rope a client can draw.
            const scene::Rope* r = simulation.Scene().TryGet<scene::Rope>(change.made);
            if (!r || NetIdOf(r->load) == 0) {
                simulation.Scene().Destroy(change.made);
                ++stats.ropeToolMisses;
                return;
            }
            SpawnRope(change.made);
            ++(result == sim::RopeToolResult::Tied ? stats.tethersTied : stats.tethersMade);
            Log::Info("Ropes: slot {} {} body {} at tick {}", p.slot, result == sim::RopeToolResult::Tied ? "tied" : "tethered", NetIdOf(r->load), Tick());
        } else if (result == sim::RopeToolResult::NoTarget) {
            ++stats.ropeToolMisses;
        }
        stats.ropes = static_cast<uint32_t>(zone->ropes.size());
    }

    void Server::Impl::EndTether(const Peer& p) {
        const scene::Entity tether = sim::TetherOf(*zone->simulation, static_cast<uint8_t>(p.slot + 1));
        if (tether == scene::kNoEntity) return;
        zone->simulation->Scene().Destroy(tether);
        DespawnRope(tether);
        ++stats.tethersEnded;
        stats.ropes = static_cast<uint32_t>(zone->ropes.size());
    }

    void Server::Impl::StepTethers() {
        if (zone->ropes.empty()) return;
        sim::Simulation& simulation = *zone->simulation;
        std::vector<scene::Entity> gone;
        sim::StepTethers(
            simulation, simulation.FixedTimeStep(),
            [this](uint8_t holder, glm::dvec3& hand, bool& reeling) {
                if (holder == 0) return false;
                const Peer* p = PeerOfSlot(holder);
                if (!p || !p->player || !InZone(*p) || (Lives() && fight.fighters[p->slot].dead)) return false;
                hand = HandOf(*p->player);
                reeling = (p->player->last.buttons & sim::PlayerButton_Rope) != 0;
                return true;
            },
            &gone);
        for (const scene::Entity e : gone) {
            DespawnRope(e);
            ++stats.tethersEnded;
        }
    }

    void Server::Impl::CrushPlayers(uint32_t tick) {
        if (!Lives() || (zone->mechanisms.empty() && zone->ropes.empty())) return;
        std::vector<sim::CrushCandidate> players;
        for (const auto& [id, p] : PlayersBySlot()) {
            if (!InZone(*p) || fight.fighters[p->slot].dead) continue;
            players.push_back({static_cast<uint8_t>(p->slot + 1), p->player->state.position});
        }
        for (const sim::Crush& c : sim::FindCrushes(*zone->simulation, tick, players, settings.player)) {
            ++stats.crushes;
            DealDamage({c.key, 0, c.load ? sim::kLoadCrushDamage : sim::kCrushDamage, static_cast<uint8_t>(sim::DamageCause::Crush)});
        }
    }

    uint32_t Server::Impl::RopeLead() const {
        uint32_t lead = sim::kMechanismLeadMin;
        for (const auto& [id, p] : peerTable.peers)
            if (p.joined && p.player) lead = std::max(lead, LeadOf(id, *p.player));
        return lead;
    }
}
