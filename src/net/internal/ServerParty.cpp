module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <format>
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

// [world-4] docs/design/open-world.md "Parties": invites, answers and leaves on the server (sim::Parties holds the
// rules); every member of a changed party gets a PartyUpdate. Parties are server state only.
namespace vortex::net {

    bool Server::Impl::OnPartyInvite(Peer& p, std::span<const uint8_t> bytes) {
        PartyInvite m;
        if (!Decode(bytes, m)) return false;
        Peer* target = PeerOfSlot(static_cast<uint8_t>(m.slot + 1));
        const uint32_t tick = Tick();
        sim::PartyResult r = sim::PartyResult::Unknown;
        if (target != nullptr && p.player)
            r = parties.Invite(p.slot, m.slot, glm::dvec3(p.player->state.position), glm::dvec3(target->player->state.position), tick);
        ++stats.partyInvites;
        Log::Info("Party: slot {} invites slot {}: {}", p.slot, m.slot, sim::ToString(r));
        if (r != sim::PartyResult::Ok) return true;
        for (auto& [id, peer] : peers)
            if (&peer == target) Send(id, Channel::Events, Encode(PartyInvite{p.slot}));
        return true;
    }

    bool Server::Impl::OnPartyAnswer(Peer& p, std::span<const uint8_t> bytes) {
        PartyAnswer m;
        if (!Decode(bytes, m)) return false;
        std::vector<uint8_t> changed;
        const sim::PartyResult r = parties.Answer(p.slot, m.slot, m.accept, Tick(), changed);
        if (r == sim::PartyResult::Ok) {
            ++stats.partyJoins;
            const sim::Party* party = parties.PartyOf(p.slot);
            Log::Info("Party: slot {} joins the party of slot {} ({} members, leader slot {})", p.slot, m.slot, party->members.size(),
                      party->Leader());
            SendPartyUpdates(changed);
        } else {
            Log::Info("Party: slot {} answers slot {}: {}", p.slot, m.slot, sim::ToString(r));
        }
        return true;
    }

    void Server::Impl::PartyLeave(uint8_t slot) {
        std::vector<uint8_t> changed;
        parties.Leave(slot, changed);
        changed.erase(std::remove(changed.begin(), changed.end(), slot), changed.end());
        if (!changed.empty()) Log::Info("Party: slot {} left its party", slot);
        SendPartyUpdates(changed);
    }

    void Server::Impl::SendPartyUpdates(const std::vector<uint8_t>& slots) {
        for (const uint8_t slot : slots) {
            PartyUpdate u;
            if (const sim::Party* party = parties.PartyOf(slot)) u.members = party->members;
            for (auto& [id, peer] : peers)
                if (peer.joined && peer.player && peer.slot == slot) Send(id, Channel::Events, Encode(u));
        }
    }

    std::optional<glm::dvec3> Server::Impl::PartySpawn(uint8_t slot) {
        const sim::Party* party = parties.PartyOf(slot);
        if (party == nullptr || party->Leader() == slot) return std::nullopt;
        const uint8_t leader = party->Leader();
        Peer* lp = PeerOfSlot(static_cast<uint8_t>(leader + 1));
        if (lp == nullptr || (Fighting() && (fighters[leader].dead || !fighters[leader].spawned))) return std::nullopt;
        const auto index = static_cast<uint8_t>(std::find(party->members.begin(), party->members.end(), slot) - party->members.begin());
        const glm::dvec3 beside = sim::BesideLeader(glm::dvec3(lp->player->state.position), index);
        // On the ground below a point 3 m over the leader's feet; else on the leader's feet.
        const voxel::WorldRayHit hit =
            zone->simulation->World().Raycast(beside + glm::dvec3(0.0, 3.0, 0.0), glm::vec3(0.0f, -1.0f, 0.0f), 16.0f);
        if (hit.hit) return glm::dvec3(beside.x, hit.position.y + 0.05, beside.z);
        return glm::dvec3(lp->player->state.position);
    }
}
