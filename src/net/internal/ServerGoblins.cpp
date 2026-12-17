module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <format>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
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

// Server::Impl: the goblins of a land region's dungeon (docs/design/characters.md "Goblins") and the sandbox's PvE lives
// (`pve`). The goblins are the server's: it steps them, every damage to or from one goes through DealDamage, and the
// clients near them get GoblinStates on the events channel. [world-2b2] One set, stepped in one sim zone, but seen by
// and hunting every player near them whatever its zone ("Goblins in sim zones").
namespace vortex::net {
    using namespace detail;

    namespace {
        constexpr uint32_t kGoblinSendTicks = 6;      // 10 messages a second
        constexpr float kGoblinSendRadius = 64.0f;    // metres from the receiver's feet
    }

    void Server::Impl::StartGoblins() {
        if (!region.land) return;
        const voxel::LandStructures structures =
            voxel::PlanLandStructures(*region.land, sim::RegionLandSettings(region, *region.land, zone->simulation->WorldMaterialIds()));
        glm::vec3 middle(0.0f);
        const std::vector<voxel::GoblinHome> homes = voxel::PlanGoblins(structures, &middle);
        if (homes.empty()) return;
        goblins = sim::MakeGoblins(homes, middle, goblinRules);
        goblinsOn = true;
        Log::Info("Goblins: {} in the dungeon at ({:.1f}, {:.1f}, {:.1f}) m (chief {}); PvE {}", goblins.goblins.size(), middle.x, middle.y, middle.z,
                  std::count_if(homes.begin(), homes.end(), [](const voxel::GoblinHome& h) { return h.chief; }), Rules().pve ? "on" : "off");
    }

    namespace {
        /// Whether the window of `z` holds `at` inside its margin (its voxels are there for sight and footing).
        bool WindowHolds(const Zone& z, const glm::vec3& at) {
            const voxel::World& w = z.simulation->World();
            const glm::ivec3 c = voxel::VoxelToChunk(w.WorldToVoxel(glm::dvec3(at)));
            const glm::ivec3 lo = w.WindowMinChunk() + glm::ivec3(sim::kServerWindowMarginChunks);
            const glm::ivec3 hi = w.WindowMinChunk() + w.WindowSize() - glm::ivec3(sim::kServerWindowMarginChunks);
            return c.x >= lo.x && c.x < hi.x && c.z >= lo.z && c.z < hi.z;
        }
    }

    Zone* Server::Impl::GoblinZone() const { return FoeZone(goblins.middle); }

    Zone* Server::Impl::FoeZone(const glm::vec3& middle, const Zone* except) const {
        if (!Zoned()) return zone;
        Zone* best = nullptr;
        uint32_t bestPlayers = 0;
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            if (z.get() == except || !WindowHolds(*z, middle)) continue;
            uint32_t players = 0;
            for (const auto& [id, p] : peerTable.peers) players += p.joined && p.player && p.zoneId == z->id ? 1u : 0u;
            if (best == nullptr || players > bestPlayers || (players == bestPlayers && z->id < best->id)) {
                best = z.get();
                bestPlayers = players;
            }
        }
        return best;
    }

    void Server::Impl::StepGoblins() {
        if (!goblinsOn) return;
        // [world-2b2] The goblins live in the sim zone that holds the dungeon. They hunt its players and every other
        // player whose own zone's window holds the camp too (characters.md "Goblins in sim zones"); with no such zone
        // they wait, and the players near them still get their last states.
        Zone* gz = GoblinZone();
        if (gz == nullptr) return;   // the players near them still get their last states (SendGoblins)
        ZoneScope scope(*this, *gz);
        const auto start = std::chrono::steady_clock::now();
        const uint32_t tick = Tick();
        const std::vector<sim::GoblinTarget> targets = FoeTargets(*gz);
        std::vector<sim::GoblinHit> hits;
        std::vector<sim::GoblinSlam> slams;
        sim::SlowFrostedFoes(goblins, zone->castContext, spellTable);
        sim::StepGoblins(goblins, zone->simulation->World(), targets, tick, zone->simulation->FixedTimeStep(), hits, goblinRules, &slams);
        // [chr-4] A slam's push is an Impulse zone on its landing tick, sent now: the wind-up is the clients' lead, so
        // their prediction takes the push without a correction. Only where goblins may hurt players.
        for (const sim::GoblinSlam& s : slams) {
            Log::Info("Goblins: goblin {} winds up a slam at tick {}, lands at {}", s.goblin, tick, s.landTick);
            if (!Lives() || failed) continue;
            sim::Zone z = sim::GoblinSlamZone(s, zone->simulation->World().VoxelSize(), goblinRules);
            z.zoneId = sim::TakeFreeZoneId(zone->castContext, zone->simulation->Zones());
            if (z.zoneId == 0 || !zone->simulation->Zones().Insert(z)) continue;
            Emit(ZoneStartEvent{z});
            ++stats.zonesEmitted;
            ++goblinSlamZonesStarted;
            pendingSlams.push_back({s.goblin, z.zoneId, s.landTick});
        }
        for (const sim::GoblinHit& h : hits) {
            if (h.kind != sim::GoblinAction::None)
                Log::Info("Goblins: goblin {}'s {} hits slot {} for {} at tick {}", h.goblin, sim::ToString(h.kind), h.player - 1, h.amount, tick);
            DealDamage({h.player, 0, h.amount, static_cast<uint8_t>(sim::DamageCause::Goblin)});
        }
        CancelDeadSlams();
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        goblinStepSeconds += seconds;
        goblinStepMax = std::max(goblinStepMax, seconds);
        ++goblinSteps;
    }

    std::vector<sim::GoblinTarget> Server::Impl::FoeTargets(const Zone& z) {
        std::vector<sim::GoblinTarget> targets;
        // [world-2b2] Every player whose feet this zone's window holds, whatever its own zone: a party at the cave may
        // be split over the village zone and a world zone (characters.md "Goblins in sim zones").
        ForEachPlayerBySlot([&](const Peer& p) {
            if (Zoned() && p.zoneId != z.id && !WindowHolds(z, p.player->state.position)) return;
            const sim::FighterState& f = fight.fighters[p.slot];
            targets.push_back({static_cast<uint8_t>(p.slot + 1), p.player->state.position, !(Lives() && (f.dead || !f.spawned))});
        });
        return targets;
    }

    void Server::Impl::CancelDeadSlams() {
        const uint32_t tick = Tick();
        std::erase_if(pendingSlams, [&](const PendingSlam& p) {
            if (tick >= p.landTick) return true;
            const sim::Goblin& g = *sim::FindFoe(goblins, p.goblin);
            if (g.state != sim::GoblinState::Dead && g.action == sim::GoblinAction::SlamWindup) return false;
            // The chief died in its wind-up: the push never comes (the zone acts on no tick).
            goblinSlamZonesCancelled += EndZoneEarly(p.zoneId, tick) ? 1u : 0u;
            return true;
        });
    }

    bool Server::Impl::EndZoneEarly(uint16_t zoneId, uint32_t endTick) {
        sim::ZoneSet& zones = zone->simulation->Zones();
        const sim::Zone* z = zones.Find(zoneId);
        if (failed || z == nullptr) return false;
        const uint32_t end = std::max(endTick, z->startTick);
        zones.Cancel(zoneId, end);
        Emit(ZoneCancelEvent{zoneId, end});
        ++stats.zonesCancelled;
        return true;
    }

    void Server::Impl::SendGoblins() {
        if (!goblinsOn && !gangOn) return;
        const uint32_t tick = Tick();
        if (tick % kGoblinSendTicks != 0) return;
        // [foe-3] The goblins first, then the gang (ids after the goblins'): one message for both.
        std::vector<const sim::Goblin*> foes;
        if (goblinsOn)
            for (const sim::Goblin& g : goblins.goblins) foes.push_back(&g);
        if (gangOn && gangGrounded)
            for (const sim::Goblin& g : gang.goblins) foes.push_back(&g);
        for (auto& [id, p] : peerTable.peers) {
            if (!p.joined || !p.player || p.closing) continue;
            GoblinStates m;
            m.tick = tick;
            // [world-2b2] Every client near the goblins sees them, whatever its sim zone (characters.md "Goblins in sim
            // zones"): the goblins are one set, the same for all.
            for (const sim::Goblin* gp : foes) {
                const sim::Goblin& g = *gp;
                if (g.gone || glm::length(g.feet - p.player->state.position) > kGoblinSendRadius) continue;
                if (m.goblins.size() >= kMaxGoblinRecords) break;
                GoblinRecord r;
                r.id = g.id;
                r.feet = g.feet;
                const float turn = g.yaw / 6.2831853f;
                r.yaw = static_cast<uint8_t>(static_cast<int>(std::lround((turn - std::floor(turn)) * 256.0f)) & 0xFF);
                // [foe-1] Health over 255 (the chief's 360) goes in units of ceil(maxHealth / 255) health: the same bytes, the
                // blood stages keep their fraction, and a living goblin never reads 0.
                const int unit = std::max(1, (static_cast<int>(g.maxHealth) + 254) / 255);
                r.health = static_cast<uint8_t>(std::clamp<int>((g.health + unit - 1) / unit, 0, 255));
                r.flags = static_cast<uint8_t>(static_cast<uint8_t>(g.state) | (g.chief ? GoblinRecord::kChief : 0) |
                                               (g.moving ? GoblinRecord::kMoving : 0) | (g.gone ? GoblinRecord::kGone : 0));
                r.attackSeq = g.attackSeq;
                r.hitSeq = g.hitSeq;
                r.action = static_cast<uint8_t>(g.action);
                r.actionTicks = static_cast<uint8_t>(std::min<uint32_t>(sim::ActionTicksLeft(g, tick), 255u));
                r.maxHealth = static_cast<uint8_t>(std::clamp<int>((g.maxHealth + unit - 1) / unit, 0, 255));
                r.kind = static_cast<uint8_t>(g.kind);
                m.goblins.push_back(r);
            }
            // A client that had goblins near and has none now gets one empty message, so it removes them.
            if (m.goblins.empty() && !p.goblinsSent) continue;
            p.goblinsSent = !m.goblins.empty();
            const std::vector<uint8_t> bytes = Encode(m);
            ++stats.goblinMessages;
            stats.goblinBytes += bytes.size();
            Send(id, Channel::Events, bytes);
        }
    }

    void Server::Impl::GoblinBlast(const sim::ActionRequest& request, const voxel::SphereQ& sphere) {
        if ((!goblinsOn && !gangOn && !bossOn) || failed) return;
        const float vs = zone->simulation->World().VoxelSize();
        // The blast's own rule even in a sandbox: goblins are always fair game (PvE).
        const sim::BlastDamageRule rule = sim::FightRules{}.blast;
        std::vector<sim::GoblinDamage> damage;
        if (goblinsOn) sim::GoblinsInBlast(goblins, rule, sphere.center, vs, damage, goblinRules);
        if (gangOn && gangGrounded) sim::GoblinsInBlast(gang, rule, sphere.center, vs, damage, goblinRules);   // [foe-3]
        // A goblin the ray met before the blast's centre takes the centre's damage (a direct hit).
        if (request.player != 0) {
            const glm::dvec3 centre = glm::dvec3(sphere.center) * (static_cast<double>(vs) / 16.0);
            double distance = 0.0, gangDistance = 0.0;
            const double reach = glm::length(centre - request.eye) + 0.5;
            uint16_t direct = goblinsOn ? sim::RayGoblin(goblins, request.eye, request.dir, reach, distance, goblinRules) : uint16_t{0};
            const uint16_t gangDirect = gangOn && gangGrounded ? sim::RayGoblin(gang, request.eye, request.dir, reach, gangDistance, goblinRules) : uint16_t{0};
            if (gangDirect != 0 && (direct == 0 || gangDistance < distance)) direct = gangDirect;
            if (direct != 0) {
                auto it = std::find_if(damage.begin(), damage.end(), [&](const sim::GoblinDamage& d) { return d.goblin == direct; });
                if (it == damage.end()) damage.push_back({direct, rule.centre});
                else it->amount = std::max(it->amount, rule.centre);
            }
        }
        if (const std::vector<sim::SpellStopper> dragon = BossVolumes(); !dragon.empty()) {
            int16_t amount = sim::BossBlastDamage(dragon, rule, sphere.center, vs);
            double distance = 0.0;
            const double reach = glm::length(glm::dvec3(sphere.center) * (static_cast<double>(vs) / 16.0) - request.eye) + 0.5;
            if (request.player != 0 && sim::RayBoss(dragon, request.eye, request.dir, reach, distance)) amount = std::max(amount, rule.centre);
            if (amount > 0) damage.push_back({sim::kBossId, amount});
        }
        for (const sim::GoblinDamage& d : damage)
            DealDamage({0, request.player, d.amount, static_cast<uint8_t>(sim::DamageCause::Blast), d.goblin});
    }

    sim::GoblinSet* Server::Impl::FoeSetOf(uint16_t id) {
        if (goblinsOn && sim::FindFoe(goblins, id) != nullptr) return &goblins;
        if (gangOn && gangGrounded && sim::FindFoe(gang, id) != nullptr) return &gang;
        return nullptr;
    }

    void Server::Impl::DealGoblinDamage(const sim::DamageEvent& event) {
        if (event.goblin == sim::kBossId) return DealBossDamage(event);
        sim::GoblinSet* set = FoeSetOf(event.goblin);
        if (set == nullptr) return;
        const sim::Goblin& g = *sim::FindFoe(*set, event.goblin);
        if (g.state == sim::GoblinState::Dead) return;
        const bool gangMember = set == &gang;
        const int16_t before = g.health;
        const bool killed = sim::DamageGoblin(*set, event.goblin, event.amount, event.source, Tick(), goblinRules);
        (gangMember ? stats.gangDamageTaken : stats.goblinDamageTaken) += static_cast<uint32_t>(before - g.health);
        if (event.source != 0 && PeerOfSlot(event.source) != nullptr) {
            sim::FighterState& f = fight.fighters[event.source - 1];
            f.hits = static_cast<uint8_t>(f.hits + 1);   // the hit marker
            if (killed) f.killSeq = static_cast<uint8_t>(f.killSeq + 1);   // the kill marker
            if (gangMember && g.health < before) PeerOfSlot(event.source)->player->struckGang = true;   // [foe-5]
        }
        if (killed && gangMember) {
            ++stats.gangKills;
            Log::Info("Gang: the {} ({}) slain at tick {} by {}", sim::ToString(g.kind), event.goblin, Tick(),
                      event.source != 0 ? std::format("slot {}", event.source - 1) : std::string("nobody"));
            if (g.kind == sim::FoeKind::Leader) LeaderFell(g.feet);
        } else if (killed) {
            ++stats.goblinKills;
            Log::Info("Goblins: goblin {}{} slain at tick {} by {}", event.goblin, g.chief ? " (the chief)" : "", Tick(),
                      event.source != 0 ? std::format("slot {}", event.source - 1) : std::string("nobody"));
        }
    }

    void Server::Impl::StepPveLives() {
        if (Fighting() || !(Rules().pve || Rules().pvp)) return;
        const uint32_t tick = Tick();
        for (const auto& [id, p] : PlayersBySlot()) {
            if (InEventZone(*p)) continue;   // [castle-8] the event's rules give its members their lives
            sim::FighterState& f = fight.fighters[p->slot];
            if (f.dead) {
                if (tick >= f.respawnTick) PveRespawn(p->slot);
                continue;
            }
            // 1 health a second after 5 s without a hit (a goblin's, or a player's under `pvp`).
            if (f.health < Rules().maxHealth && tick - pveHurtTick[p->slot] > 300 && tick % 60 == 0) f.health = static_cast<int16_t>(f.health + 1);
        }
    }

    void Server::Impl::PveRespawn(uint8_t slot) {
        Peer* p = PeerOfSlot(static_cast<uint8_t>(slot + 1));
        if (p == nullptr) return;
        sim::FighterState& f = fight.fighters[slot];
        const uint32_t tick = Tick();
        glm::dvec3 feet(tmpl.spawn);
        if (const std::optional<glm::dvec3> gallery = BossSpawn(slot)) feet = *gallery;
        else if (const std::optional<glm::dvec3> beside = PartySpawn(slot)) feet = *beside;
        sim::StartLife(f, Rules(), tick);
        ZoneScope scope(*this, ZoneOf(*p));   // [world-2b2] its character is in its own sim zone's physics
        StartNewLife(*p->player, feet, tick);
        ++stats.respawns;
        Log::Info("Fight: slot {} spawns at ({:.1f}, {:.1f}, {:.1f}) life {}", slot, feet.x, feet.y, feet.z, f.lifeSeq);
        // [world-2b2] Into the spawn's zone in this tick: its old zone never refocuses on the spawn.
        if (Zoned()) Relocate(*p);
    }

    std::string Server::GoblinLine() const {
        const Impl& s = *m_Impl;
        if (!s.goblinsOn) return {};
        return std::format("Goblins: {} living of {}, kills {}, hits on players {}, damage to players {} hp, to goblins {} hp, respawns {}, sight rays {}, "
                           "step {:.4f} ms mean, {:.3f} ms max, {} messages ({} B), slams {} (zones {}, cancelled {}), charges {}, retreats {}",
                           sim::LivingGoblins(s.goblins), s.goblins.goblins.size(), s.stats.goblinKills, s.stats.goblinHits, s.stats.goblinDamage,
                           s.stats.goblinDamageTaken, s.goblins.respawns, s.goblins.sightChecks,
                           s.goblinSteps > 0 ? s.goblinStepSeconds * 1000.0 / static_cast<double>(s.goblinSteps) : 0.0, s.goblinStepMax * 1000.0,
                           s.stats.goblinMessages, s.stats.goblinBytes, s.goblins.slams, s.goblinSlamZonesStarted,
                           s.goblinSlamZonesCancelled, s.goblins.charges, s.goblins.retreats);
    }

    const sim::GoblinSet& Server::Goblins() const { return m_Impl->goblins; }

    void Server::PlaceGoblins(std::span<const voxel::GoblinHome> homes, const glm::vec3& middle) {
        Impl& s = *m_Impl;
        s.goblins = sim::MakeGoblins(homes, middle, s.goblinRules);
        s.goblinsOn = !homes.empty();
    }
}
