module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.voxel;
import vortex.sim;
import :server_impl;

// Server::Impl: the smugglers' gang (engine/docs/design/enemies.md "[foe-3] and [foe-4]: the roving gang of smugglers"). The server's, as the goblins:
// it steps the gang in the sim zone that holds its camp, every damage goes through DealDamage (DamageCause::Gang), its
// throws go to the clients near as FoeThrows, its Root, Chill and Shove as zones started with the zone lead.
namespace vortex::net {
    using namespace detail;

    namespace {
        constexpr float kThrowSendRadius = 80.0f;   // metres from the receiver's feet to the throw's landing
        /// The gang's ids follow the goblins' (one id names one foe on the wire and in DamageEvent::goblin).
        constexpr uint16_t kGangFirstId = 1001;
    }

    void Server::Impl::RoveGang(const voxel::SmugglerRoute& route) {
        gangRoute = route;
        gangRover = sim::GangRover{};
        gangRules = sim::RovingGangRules();
        gang = sim::MakeGang(gangRoute.stops.front().at, kGangFirstId, gangState);
        gangOn = true;
        gangGrounded = false;
    }

    void Server::Impl::StartGang() {
        if (settings.session.gangs > 0 && region.land) {
            const voxel::LandStructures structures =
                voxel::PlanLandStructures(*region.land, sim::RegionLandSettings(region, *region.land, zone->simulation->WorldMaterialIds()));
            if (structures.smugglers.Empty()) {
                Log::Warn("Gang: the land map has no smugglers' trail: no gang");
                return;
            }
            RoveGang(structures.smugglers);
            const size_t camps = static_cast<size_t>(std::count_if(gangRoute.stops.begin(), gangRoute.stops.end(), [](const voxel::SmugglerStop& s) { return s.camp; }));
            Log::Info("Gang: {} smugglers rove a trail of {:.0f} m with {} camps and {} lookouts, a round in {} s; PvE {}", gang.goblins.size(),
                      gangRoute.Length(), camps, gangRoute.stops.size() - camps, sim::GangRoundTicks(gangRoute, gangRouteRules) / 60u, Rules().pve ? "on" : "off");
            return;
        }
        if (!settings.session.gang) return;
        const glm::vec2 camp = settings.session.gangCamp;
        gang = sim::MakeGang(glm::vec3(camp.x, 0.0f, camp.y), kGangFirstId, gangState);
        gangOn = true;
        gangGrounded = false;
        Log::Info("Gang: {} smugglers to camp at ({:.1f}, {:.1f}) m; PvE {}", gang.goblins.size(), camp.x, camp.y, Rules().pve ? "on" : "off");
    }

    void Server::Impl::StepGang() {
        if (!gangOn) return;
        if (const uint32_t formed = gangState.respawns + gangRover.reformed; formed != gangFormed) {
            gangFormed = formed;
            for (const uint8_t slot : peerTable.joinedSlots) peerTable.slotPeer[slot]->player->struckGang = false;   // another gang
        }
        const auto start = std::chrono::steady_clock::now();
        const auto measured = [&] {
            const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            gangStepSeconds += seconds;
            gangStepMax = std::max(gangStepMax, seconds);
            ++gangSteps;
        };
        const bool roves = !gangRoute.Empty();
        if (roves) {
            const uint32_t now = Tick();
            const sim::GangPlace place = sim::GangPlaceAt(gangRoute, gangRover.Clock(now, sim::GangRoundTicks(gangRoute, gangRouteRules)), gangRouteRules);
            Zone* holder = FoeZone(place.at);
            std::vector<sim::GoblinTarget> everyone;
            ForEachPlayerBySlot([&](const Peer& p) { everyone.push_back({static_cast<uint8_t>(p.slot + 1), p.player->state.position, true}); });
            const sim::GangRoverEvent event = sim::StepGangRover(gangRover, gang, gangState, gangRoute, holder != nullptr ? &holder->simulation->World() : nullptr,
                                                                 everyone, now, gangRouteRules);
            gangGrounded = gangRover.present;
            if (event != sim::GangRoverEvent::None) {
                const char* what = event == sim::GangRoverEvent::Materialised ? "materialises" : event == sim::GangRoverEvent::Parked ? "parks"
                                   : event == sim::GangRoverEvent::Defeated   ? "is defeated" : "re-forms";
                Log::Info("Gang: {} at ({:.1f}, {:.1f}, {:.1f}) m at tick {}, {}, {} living", what, gangState.camp.x, gangState.camp.y, gangState.camp.z, now,
                          sim::DescribeGangPlace(gangRoute, sim::GangPlaceAt(gangRoute, gangRover.Clock(now, sim::GangRoundTicks(gangRoute, gangRouteRules)), gangRouteRules)),
                          sim::LivingGoblins(gang));
            }
            if (!gangGrounded) {
                pendingGangZones.clear();
                measured();
                return;
            }
        }
        Zone* gz = FoeZone(gangState.camp);
        if (gz == nullptr) return;   // no zone holds the camp: the gang waits where it is
        ZoneScope scope(*this, *gz);
        const voxel::World& world = zone->simulation->World();
        const uint32_t tick = Tick();
        if (!gangGrounded) {
            if (tick % 30 != 0) return;   // the column scans cost while the camp streams in: try twice a second
            // The camp's height comes from the voxels the first time a zone holds them (the region's height range).
            const float top = static_cast<float>(region.heightRange.y), bottom = static_cast<float>(region.heightRange.x);
            if (!sim::GroundGang(gang, gangState, world, top, bottom)) return;
            gangGrounded = true;
            Log::Info("Gang: grounded at ({:.1f}, {:.1f}, {:.1f}) m at tick {}", gangState.camp.x, gangState.camp.y, gangState.camp.z, tick);
        }
        const std::vector<sim::GoblinTarget> targets = FoeTargets(*gz);
        std::vector<sim::GoblinHit> hits;
        sim::GangEvents events;
        sim::SlowFrostedFoes(gang, zone->castContext, spellTable);
        // A zone's owner stays with its caster's sim zone, the zone itself is in all of them.
        for (const std::unique_ptr<Zone>& z : zoneSet.zones)
            sim::NoteGangZones(gangState, z->castContext, zone->simulation->Zones(), world.VoxelSize(), tick);
        sim::StepGang(gang, gangState, world, targets, tick, zone->simulation->FixedTimeStep(), hits, events, gangRules);
        // Root, Chill and Shove start at the landing (or the cleave's end), at least the zone lead from now: the clients'
        // own step predicts them. Only where foes may hurt players.
        for (const auto& [zoneId, endTick] : events.cancels)   // [foe-7] before the starts: a fallen sack's zone moves
            gangZonesCancelled += EndZoneEarly(zoneId, endTick) ? 1u : 0u;
        for (const sim::GangZone& z0 : events.zones) {
            if (!Lives() || failed) break;
            sim::Zone z = z0;
            z.zoneId = sim::TakeFreeZoneId(zone->castContext, zone->simulation->Zones());
            if (z.zoneId == 0 || !zone->simulation->Zones().Insert(z)) continue;
            Emit(ZoneStartEvent{z});
            ++stats.zonesEmitted;
            ++gangZonesStarted;
            sim::SetGangAreaZone(gangState, z0.item, z.zoneId);
            if (z.kind == sim::ZoneKind::Shove) {
                const sim::Goblin* leader = nullptr;
                for (const sim::Goblin& g : gang.goblins)
                    if (g.kind == sim::FoeKind::Leader) leader = &g;
                if (leader != nullptr) pendingGangZones.push_back({leader->id, z.zoneId, z.startTick});
            }
        }
        // A leader that died in its wind-up never shoves.
        std::erase_if(pendingGangZones, [&](const PendingGangZone& p) {
            if (tick >= p.startTick) return true;
            const sim::Goblin* g = sim::FindFoe(gang, p.foe);
            if (g != nullptr && g->state != sim::GoblinState::Dead && g->action == sim::GoblinAction::CleaveWindup) return false;
            gangZonesCancelled += EndZoneEarly(p.zoneId, tick) ? 1u : 0u;
            return true;
        });
        GangGround(events);
        if (!events.throws.empty()) SendFoeThrows(events.throws);
        for (const glm::vec3& at : events.blasts) Log::Info("Gang: a powder keg blows at ({:.1f}, {:.1f}, {:.1f}) m at tick {}", at.x, at.y, at.z, tick);
        for (const sim::FoeThrow& t : events.throws)
            if (t.fate != sim::ThrowFate::None)
                Log::Info("Gang: a {} {} at ({:.1f}, {:.1f}, {:.1f}) m at tick {}", sim::ToString(t.item), sim::ToString(t.fate), t.to.x, t.to.y, t.to.z, tick);
        for (const sim::GangHurt& h : events.hurt) DealDamage({0, h.by, h.amount, static_cast<uint8_t>(sim::DamageCause::Blast), h.foe});
        for (const sim::GoblinHit& h : hits) {
            // A keg that a player shoved or set off is that player's to everybody else: `pvp`, the party and the credit hold.
            const bool players = h.by != 0 && h.by != h.player;
            DealDamage({h.player, players ? h.by : uint8_t{0}, h.amount, static_cast<uint8_t>(players ? sim::DamageCause::Blast : sim::DamageCause::Gang)});
        }
        measured();
    }

    void Server::Impl::GangGround(const sim::GangEvents& events) {
        const double vs = static_cast<double>(zone->simulation->World().VoxelSize());
        // The places where players wake: the session's spawn and the team spawns (TeamSpawnFeet's ring is 2 m round them).
        const std::array<glm::vec2, 3> wakes{glm::vec2(tmpl.spawn.x, tmpl.spawn.z), Rules().teamSpawns[0], Rules().teamSpawns[1]};
        for (const glm::vec3& at : events.blasts) {
            if (!sim::KegCarves(at, wakes)) continue;
            const voxel::SphereQ sphere = voxel::QuantizeSphere(glm::dvec3(at) / vs, static_cast<double>(sim::kKegCarveMetres) / vs);
            stats.gangCraters += !zoneSet.editStoreFull && Queue(sphere, static_cast<uint16_t>(sim::kKegCarvePower * 16.0f), 0, true) ? 1u : 0u;
        }
        const auto emit = [this](const sim::AppliedOp& applied) {
            if (!failed && CheckOp(applied.result, &applied.op) && !applied.edits.empty()) EmitOp(applied.op, applied.result);
        };
        for (const glm::vec3& at : events.fires) {
            if (zoneSet.editStoreFull) break;
            const std::optional<sim::AppliedOp> pitch = sim::LightGangFire(*zone->simulation, zone->castContext, SpellTargets(), at);
            if (!pitch) continue;
            emit(*pitch);
            stats.gangFires += pitch->edits.empty() ? 0u : 1u;
            stats.gangPitch += static_cast<uint32_t>(pitch->edits.size());
        }
        for (const glm::vec3& at : events.quenched)
            if (const std::optional<sim::AppliedOp> cold = sim::QuenchGangFire(*zone->simulation, at)) emit(*cold);
    }

    void Server::Impl::SendFoeThrows(std::span<const sim::FoeThrow> throws) {
        for (auto& [id, p] : peerTable.peers) {
            if (!p.joined || !p.player || p.closing) continue;
            FoeThrows m;
            for (const sim::FoeThrow& t : throws) {
                if (glm::length(t.to - p.player->state.position) > kThrowSendRadius || m.throws.size() >= kMaxFoeThrows) continue;
                m.throws.push_back(t);
            }
            if (m.throws.empty()) continue;
            const std::vector<uint8_t> bytes = Encode(m);
            ++stats.foeThrowMessages;
            stats.foeThrowBytes += static_cast<uint32_t>(bytes.size());
            Send(id, Channel::Events, bytes);
        }
    }

    std::string Server::GangLine() const {
        const Impl& s = *m_Impl;
        if (!s.gangOn) return {};
        const sim::GangState& g = s.gangState;
        std::string roving;
        if (!s.gangRoute.Empty()) {
            const sim::GangRover& r = s.gangRover;
            roving = std::format("; roving {}: materialised {}, parked {}, re-formed {}, healed {}, clock held {} ticks",
                                 sim::DescribeGangPlace(s.gangRoute, sim::GangPlaceAt(s.gangRoute, r.Clock(s.Tick(), sim::GangRoundTicks(s.gangRoute, s.gangRouteRules)), s.gangRouteRules)),
                                 r.materialised, r.parked, r.reformed, r.healed, r.held);
        }
        const auto fate = [&g](sim::ThrowFate f) { return g.fates[static_cast<size_t>(f)]; };
        roving += std::format("; ground: craters {}, fires {}, pitch {} voxels", s.stats.gangCraters, s.stats.gangFires, s.stats.gangPitch);
        roving += std::format("; counters: doused {}, set off {}, shoved {}, burnt {}, blocked {}, cleared {}, held {}", fate(sim::ThrowFate::Doused),
                              fate(sim::ThrowFate::SetOff), fate(sim::ThrowFate::Shoved), fate(sim::ThrowFate::Burnt), fate(sim::ThrowFate::Blocked),
                              fate(sim::ThrowFate::Cleared), g.held);
        return std::format("Gang: {} members, {} living, {}; throws {}, cleaves {}, horns {}, kegs {}, hits {} on players ({} hp dealt, {} hp taken), "
                           "killed {}, fled {}, re-formed {}, capped {}, zones {} (cancelled {}), step {:.4f} ms mean, {:.3f} ms max, "
                           "{} throw messages ({} B){}",
                           s.gang.goblins.size(), sim::LivingGoblins(s.gang), s.gangGrounded ? "grounded" : "not grounded", g.throws, g.cleaves,
                           g.horns, g.kegs, s.stats.gangHits, s.stats.gangDamage, s.stats.gangDamageTaken, s.stats.gangKills, g.fled, g.respawns,
                           g.capped, s.gangZonesStarted, s.gangZonesCancelled,
                           s.gangSteps > 0 ? s.gangStepSeconds * 1000.0 / static_cast<double>(s.gangSteps) : 0.0, s.gangStepMax * 1000.0,
                           s.stats.foeThrowMessages, s.stats.foeThrowBytes, roving);
    }

    const sim::GoblinSet& Server::Gang() const { return m_Impl->gang; }
    const sim::GangState& Server::GangState() const { return m_Impl->gangState; }

    const sim::GangRover& Server::GangRover() const { return m_Impl->gangRover; }

    std::optional<glm::vec3> Server::GangAt() const {
        const Impl& s = *m_Impl;
        if (!s.gangOn) return std::nullopt;
        if (s.gangRoute.Empty()) return s.gangState.camp;
        return sim::GangPlaceAt(s.gangRoute, s.gangRover.Clock(s.Tick(), sim::GangRoundTicks(s.gangRoute, s.gangRouteRules)), s.gangRouteRules).at;
    }

    void Server::StrikeFoe(uint8_t slot, uint16_t foe, int16_t amount) {
        if (sim::NoteGangDamage(m_Impl->gangState, {.source = static_cast<uint8_t>(slot + 1), .spell = sim::kFireball, .goblin = foe}, m_Impl->Tick())) return;
        m_Impl->DealDamage({0, static_cast<uint8_t>(slot + 1), amount, static_cast<uint8_t>(sim::DamageCause::Blast), foe});
    }

    void Server::PlaceGangRoute(const voxel::SmugglerRoute& route, const sim::GangRouteRules& rules) {
        m_Impl->gangRouteRules = rules;
        m_Impl->RoveGang(route);
    }

    void Server::PlaceGang(const glm::vec3& camp) {
        Impl& s = *m_Impl;
        s.gang = sim::MakeGang(camp, kGangFirstId, s.gangState);
        s.gangOn = true;
        s.gangGrounded = true;   // a test's camp stands on known ground
    }
}
