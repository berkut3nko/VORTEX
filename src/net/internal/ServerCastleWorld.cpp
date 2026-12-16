module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <bitset>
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
#include <set>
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

// Server::Impl: Hollowkeep's event on a world server ([castle-8], castle-siege.md "Entry: walk in from the open world",
// "Time limits and the reset"). One sim zone with a fixed window round the dome holds the castle's mechanisms and props;
// it loads when a player comes within 200 m (kEventLoadMetres) and ends 60 s after the last one left, in Open only. A player whose feet
// come within 120 m (the band's outer edge) moves into it, and moves back into a world zone past 124 m. The world stays
// a sandbox: the event's rules run for the event zone's members only (CastleScope).
namespace vortex::net {
    using namespace detail;

    Server::Impl::CastleScope::CastleScope(Impl& impl) : s(impl), was(impl.castleEvent.scope) {
        if (Zone* z = s.EventZone()) zone.emplace(s, *z);
        if (!was) {
            s.castleEvent.scope = true;
            std::swap(s.tmpl, s.castleEvent.world->tmpl);
        }
    }

    Server::Impl::CastleScope::~CastleScope() {
        if (!was) {
            std::swap(s.tmpl, s.castleEvent.world->tmpl);
            s.castleEvent.scope = false;
        }
    }

    double Server::Impl::DomeDistance(const glm::vec3& feet) const {
        if (!castleEvent.plan) return std::numeric_limits<double>::max();
        const glm::dvec2 d = glm::dvec2(feet.x, feet.z) - glm::dvec2(castleEvent.plan->domeCentre);
        return std::sqrt(d.x * d.x + d.y * d.y);
    }

    void Server::Impl::StartCastleWorld() {
        if (!settings.session.castleEvent || !region.land) return;
        CastleWorld cw;
        sim::RegionDesc castle = region;
        castle.templateId = sim::RegionTemplateId::Hollowkeep;
        cw.tmpl = sim::BuildRegionTemplate(*zone->simulation, castle);
        if (!cw.tmpl.sited) {
            Log::Warn("Castle: Hollowkeep has no site inside the play bounds: no event on this server");
            return;
        }
        // The event's rules: hollowkeep-event.session's (castle-siege.md "The event rules as built"). The round never ends
        // the session: the castle resets in place.
        cw.rules.mode = sim::GameMode::Siege;
        cw.rules.castleEvent = true;
        cw.rules.minPlayers = 2;
        cw.rules.roundTicks = settings.castleRoundTicks != 0 ? settings.castleRoundTicks : 600u * 60u;
        cw.rules.holdTicks = 30u * 60u;
        cw.rules.endSession = false;
        cw.rules.pve = settings.session.fight.pve;
        cw.rules.friendlyFirePermille = settings.session.fight.friendlyFirePermille;   // fight.md "Friendly fire"
        voxel::MaterialLibrary scratch;
        const voxel::FortPlan plan =
            voxel::PlanFort(*region.land, sim::RegionLandSettings(region, *region.land, voxel::RegisterDefaultWorldMaterials(scratch)));
        castleEvent.plan = sim::MakeCastleEventPlan(plan);
        castleEvent.compass.emplace(sim::MakeSiegeCompassPlan(plan));
        // Team spawns are only the fallback of Respawn (the event's points come first): the first two attacker points.
        for (size_t t = 0; t < 2 && t < castleEvent.plan->attackers.size(); ++t)
            cw.rules.teamSpawns[t] = glm::vec2(castleEvent.plan->attackers[t].x, castleEvent.plan->attackers[t].z);
        castleEvent.world = std::move(cw);
        Log::Info("Castle: the event on the world server: dome {:.0f} m round ({:.1f}, {:.1f}), the event zone {} x {} chunks loads within "
                  "{:.0f} m; {} mechanisms, {} props, {} lights; Live {} s, the reset {} s after the end",
                  castleEvent.plan->domeRadius, castleEvent.plan->domeCentre.x, castleEvent.plan->domeCentre.y, kEventZoneChunks, kEventZoneChunks,
                  kEventLoadMetres, castleEvent.world->tmpl.mechanisms.size(), castleEvent.world->tmpl.objects.size(), castleEvent.world->tmpl.lights.size(),
                  castleEvent.world->rules.roundTicks / 60, settings.castleResetTicks / 60);
    }

    namespace {
        /// The chunks of the castle's curtain box, every row of the window: what must be loaded before the bodies are made.
        void CastleBox(const voxel::World& w, const sim::CastleEventPlan& plan, glm::ivec3& lo, glm::ivec3& hi) {
            const glm::ivec3 a = voxel::VoxelToChunk(w.WorldToVoxel(glm::dvec3(plan.curtain.min)));
            const glm::ivec3 b = voxel::VoxelToChunk(w.WorldToVoxel(glm::dvec3(plan.curtain.max)));
            lo = glm::ivec3(std::min(a.x, b.x) - 1, w.WindowMinChunk().y, std::min(a.z, b.z) - 1);
            hi = glm::ivec3(std::max(a.x, b.x) + 1, w.WindowMinChunk().y + w.WindowSize().y - 1, std::max(a.z, b.z) + 1);
        }

        /// A chunk column meets the dome's circle (x and z).
        bool ChunkMeetsDome(const glm::ivec3& c, double chunkMetres, const sim::CastleEventPlan& plan) {
            const double x0 = c.x * chunkMetres, z0 = c.z * chunkMetres;
            const double nx = std::clamp(static_cast<double>(plan.domeCentre.x), x0, x0 + chunkMetres);
            const double nz = std::clamp(static_cast<double>(plan.domeCentre.y), z0, z0 + chunkMetres);
            const double dx = nx - plan.domeCentre.x, dz = nz - plan.domeCentre.y;
            return dx * dx + dz * dz <= static_cast<double>(plan.domeRadius) * static_cast<double>(plan.domeRadius);
        }
    }

    void Server::Impl::StepCastleWorld() {
        if (!castleEvent.world || !castleEvent.plan) return;
        CastleWorld& cw = *castleEvent.world;
        const uint32_t t = Tick();
        bool near = false;
        for (const auto& [id, p] : peerTable.peers)
            if (p.joined && p.player && DomeDistance(p.player->state.position) <= kEventLoadMetres) near = true;
        if (near) cw.lastNearTick = t;
        Zone* ez = EventZone();
        if (ez == nullptr) {
            if (near && t % 30 == 0) MakeEventZone();
            return;
        }
        if (!cw.built) {
            glm::ivec3 lo, hi;
            CastleBox(ez->simulation->World(), *castleEvent.plan, lo, hi);
            if (t % 10 == 0 && BoxLoaded(ez->simulation->World(), lo, hi)) BuildCastleBodies();
            return;
        }
        // The zone ends only in Open, with nobody in it or on the way to it, 60 s after the last player left 200 m.
        if (cw.resetTick != 0 || castleEvent.run.state.phase != sim::CastlePhase::Open || fight.round.phase != sim::RoundPhase::Warmup) return;
        if (t - cw.lastNearTick < kEventEndTicks) return;
        for (const auto& [id, p] : peerTable.peers)
            if (p.player && (p.zoneId == cw.zoneId || p.targetZone == cw.zoneId)) return;
        if (!ez->castContext.schedule.empty()) return;   // conjured matter waiting to expire keeps it (open-world.md)
        const uint32_t id = cw.zoneId;
        EndZone(id);
        cw.zoneId = 0;
        cw.built = false;
        castleEvent.run.state = sim::CastleEventState{};
        ++cw.stats.ends;
        Log::Info("Castle: the event zone {} ended at tick {}: nobody within {:.0f} m for {} s", id, t, kEventLoadMetres, kEventEndTicks / 60);
    }

    bool Server::Impl::YieldEventZone() {
        // Players before the castle's preload (open-world.md "Shared areas", the leash): the event zone ends early when a
        // player's new zone does not fit and nobody is in the event zone, on the way into it or waiting for its schedule,
        // in Open only (as its normal end). A player near the dome makes it again once the budget has room.
        if (!castleEvent.world || castleEvent.world->zoneId == 0) return false;
        CastleWorld& cw = *castleEvent.world;
        if (cw.resetTick != 0 || castleEvent.run.state.phase != sim::CastlePhase::Open || fight.round.phase != sim::RoundPhase::Warmup) return false;
        for (const auto& [id, p] : peerTable.peers)
            if (p.player && (p.zoneId == cw.zoneId || p.targetZone == cw.zoneId)) return false;
        Zone* ez = EventZone();
        if (ez == nullptr || !ez->castContext.schedule.empty()) return false;
        const uint32_t id = cw.zoneId;
        EndZone(id);
        cw.zoneId = 0;
        cw.built = false;
        castleEvent.run.state = sim::CastleEventState{};
        ++cw.stats.ends;
        ++cw.stats.yields;
        Log::Info("Castle: the event zone {} ended at tick {}: a player's new zone needs its slots", id, Tick());
        return true;
    }

    void Server::Impl::MakeEventZone() {
        CastleWorld& cw = *castleEvent.world;
        uint64_t estimate = 0, used = 0;
        // The preload leaves room for one more lone zone (a player who walks out next): players come first (YieldEventZone).
        uint64_t lone = 0, ignored = 0;
        const bool roomForOneMore = settings.session.zoneWindowChunks == 0 ||
                                    (ZoneBudgetAllows(static_cast<int32_t>(settings.session.zoneWindowChunks), lone, ignored) &&
                                     ZoneBudgetAllows(kEventZoneChunks, estimate, used) &&
                                     (used + estimate + lone) * 100 <= static_cast<uint64_t>(zoneSet.zoneConfig.chunkCapacity) * 95);
        if (!roomForOneMore || !ZoneBudgetAllows(kEventZoneChunks, estimate, used)) {
            if (!cw.refusedLogged)
                Log::Warn("Castle: zone budget: no event zone yet: {} slots in use and about {} more would pass 95 % of {}", used, estimate,
                          zoneSet.zoneConfig.chunkCapacity);
            cw.refusedLogged = true;
            return;
        }
        Zone* z = NewZone(kEventZoneChunks, estimate, "the event zone's physics could not be started");
        if (z == nullptr) return;
        // A fixed window round the dome's centre (ZoneFocus keeps it there).
        z->focus = sim::RegionWindowFocus(region);
        z->focus.x = castleEvent.plan->domeCentre.x;
        z->focus.z = castleEvent.plan->domeCentre.y;
        z->simulation->UpdateStreaming(z->focus, {});
        glm::ivec3 lo, hi;
        CastleBox(z->simulation->World(), *castleEvent.plan, lo, hi);
        z->simulation->World().RequestLoad(lo, hi);
        cw.zoneId = z->id;
        cw.madeTick = Tick();
        cw.built = false;
        ++cw.stats.loads;
        ++zoneSet.zoneStats.made;
        Log::Info("Castle: the event zone {} made at tick {}: {} x {} chunks round ({:.0f}, {:.0f}), about {} slots", z->id, Tick(), kEventZoneChunks,
                  kEventZoneChunks, castleEvent.plan->domeCentre.x, castleEvent.plan->domeCentre.y, estimate);
    }

    void Server::Impl::BuildCastleBodies() {
        CastleWorld& cw = *castleEvent.world;
        Zone* ez = EventZone();
        if (ez == nullptr) return;
        const auto start = std::chrono::steady_clock::now();
        ZoneScope scope(*this, *ez);
        sim::Simulation& sim = *zone->simulation;
        const sim::RegionTemplate& castle = castleEvent.scope ? tmpl : cw.tmpl;   // a CastleScope holds it in `tmpl`
        tickFlushCooks += sim.Terrain().FlushBox(sim::PlayerReach(glm::vec3(castleEvent.plan->hall.min), settings.player));
        uint32_t props = 0;
        for (const scene::Entity entity : sim::CreateTemplateObjects(sim, castle))
            if (entity != scene::kNoEntity) {
                EmitObjectSpawn(sim::Replicate(sim, entity, false), entity);
                ++props;
            }
        zone->mechanisms = sim::CreateTemplateMechanisms(sim, castle);
        NoteCauldrons(castle);
        std::vector<uint32_t> ids;
        for (const scene::Entity e : zone->mechanisms) ids.push_back(sim::Replicate(sim, e, false));
        for (size_t i = 0; i < zone->mechanisms.size(); ++i) {
            if (scene::Mechanism* m = sim.Scene().TryGet<scene::Mechanism>(zone->mechanisms[i])) m->linkedNetId = NetIdOf(m->linked);
            EmitMechanismSpawn(ids[i], zone->mechanisms[i]);
        }
        // The lights go to every client once and stay (presentation only: no check counts them, no zone holds them).
        // A torch an operation put out is lit again here (the reset in place makes the bodies again).
        if (!cw.lightsMade) {
            Audience all;
            SpawnLights(sim, castle.lights, castle.fragileLights, &all);
            cw.lightsMade = true;
        } else {
            Audience all;
            RelightLights(sim, &all);
        }
        // The castle stands open: every portcullis up (the claim drops G2's).
        CastleGatesUp();
        const double ms = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() * 1000.0;
        if (cw.built) {   // the reset made them again
            Log::Info("Castle: the event zone {} bodies made again at tick {}: {} mechanisms, {} props ({:.1f} ms)", cw.zoneId, Tick(), zone->mechanisms.size(), props, ms);
            return;
        }
        cw.built = true;
        cw.stats.lastLoadTicks = Tick() - cw.madeTick;
        cw.stats.lastLoadMs = ms;
        Log::Info("Castle: the event zone {} built at tick {} after {} ticks of loading: {} mechanisms, {} props, {} lights ({:.1f} ms); open",
                  cw.zoneId, Tick(), cw.stats.lastLoadTicks, zone->mechanisms.size(), props, castle.lights.size(), cw.stats.lastLoadMs);
    }

    void Server::Impl::CastleMoved(Peer& p, uint32_t from, uint32_t to) {
        if (!castleEvent.world || castleEvent.world->zoneId == 0) return;
        CastleWorld& cw = *castleEvent.world;
        sim::FighterState& f = fight.fighters[p.slot];
        const glm::vec3 feet = p.player->state.position;
        if (to == cw.zoneId) {
            // A member: an attacker side unless its side defends (castle-siege.md "Roles": a side keeps its role for the event).
            const auto side = castleEvent.run.state.slotSide.find(p.slot);
            f.team = side != castleEvent.run.state.slotSide.end() && castleEvent.run.state.defenders != 0 && side->second == castleEvent.run.state.defenders ? sim::kSiegeDefenders
                                                                                                                            : sim::kSiegeAttackers;
            ++cw.stats.enters;
            Log::Info("Castle: slot {} enters the event zone at tick {}, {:.1f} m from the centre (team {}, phase {})", p.slot, Tick(),
                      DomeDistance(feet), f.team, sim::ToString(fight.round.phase));
            CastleScope scope(*this);
            Send(p.id, Channel::Events, Encode(MakeRoundUpdate()));
            SendRoster();
        } else if (from == cw.zoneId) {
            f.team = sim::kNoTeam;
            f.side = 0;   // the event keeps the slot's side (slotSide) for a return; outside, no side is a friend
            ++cw.stats.leaves;
            Log::Info("Castle: slot {} leaves the event zone at tick {}, {:.1f} m from the centre", p.slot, Tick(), DomeDistance(feet));
            Send(p.id, Channel::Events, Encode(RoundUpdate{}));   // the world's sandbox again
            // The world's roster, to the leaver (the owner's report of 2026-12-09): the event's roster below goes to its members
            // only, so the leaver kept team 2 and predicted its own Enemies zones (its Punch's shove), which the server took back.
            Send(p.id, Channel::Events, Encode(MakeRoster()));
            CastleScope scope(*this);
            SendRoster();
        }
    }

    int Server::Impl::CastleDamageOf(const sim::DamageEvent& event) const {
        if (!castleEvent.world || castleEvent.world->zoneId == 0 || event.target == 0) return 0;
        if (sim::IsFoeCause(event.cause)) return 0;
        const Peer* victim = PeerOfSlot(event.target);
        if (victim == nullptr || !InEventZone(*victim)) return 0;
        // Drowning outside the event's play (before Live, in the band) is the open world's, as a goblin's hit.
        if (event.cause == static_cast<uint8_t>(sim::DamageCause::Drown) &&
            (fight.round.phase != sim::RoundPhase::Live || !sim::InDome(*castleEvent.plan, victim->player->state.position)))
            return 0;
        // A member in the band takes none, and a player outside the dome deals none (castle-siege.md "The event in the open world as built").
        if (fight.round.phase != sim::RoundPhase::Live || !sim::InDome(*castleEvent.plan, victim->player->state.position)) return 2;
        if (event.source != 0 && event.source != event.target) {
            const Peer* source = PeerOfSlot(event.source);
            if (source == nullptr || !InEventZone(*source) || !sim::InDome(*castleEvent.plan, source->player->state.position)) return 2;
        }
        return 1;
    }

    bool Server::Impl::CastleCaster(uint8_t player) const {
        if (!castleEvent.world || castleEvent.scope || castleEvent.world->zoneId == 0 || player == 0) return false;
        const Peer* p = PeerOfSlot(player);
        return p != nullptr && InEventZone(*p) && sim::InDome(*castleEvent.plan, p->player->state.position);
    }

    bool Server::Impl::CastleEnvironment(uint8_t slot) const {
        if (!castleEvent.world || castleEvent.world->zoneId == 0 || fight.round.phase != sim::RoundPhase::Live) return false;
        const Peer* p = PlayerPeer(slot);
        return p != nullptr && InEventZone(*p) && sim::InDome(*castleEvent.plan, p->player->state.position);
    }

    glm::dvec3 Server::Impl::SpellAimPoint(const sim::ActionRequest& request) const {
        const glm::dvec3 eye = request.eye;
        const glm::vec3 dir = glm::length(request.dir) > 0.0f ? glm::normalize(request.dir) : glm::vec3(0.0f, -1.0f, 0.0f);
        const voxel::WorldRayHit hit = zone->simulation->World().Raycast(eye, dir, settings.player.castRange);
        return hit.hit ? hit.position : eye + glm::dvec3(dir) * static_cast<double>(settings.player.castRange);
    }

    bool Server::Impl::DomeGuardRefuses(uint8_t player, const glm::dvec3& point, double reach) {
        if (!castleEvent.world || !castleEvent.plan || player == 0) return false;
        const Peer* p = PeerOfSlot(player);
        if (p == nullptr) return false;
        // A member in the dome shapes the castle under the event's rules; everyone else is outside. While the reset runs
        // nobody does: a chunk not made again yet must not be edited.
        if (!castleEvent.world->reset.running && InEventZone(*p) && sim::InDome(*castleEvent.plan, p->player->state.position)) return false;
        const glm::dvec2 d = glm::dvec2(point.x, point.z) - glm::dvec2(castleEvent.plan->domeCentre);
        const double limit = static_cast<double>(castleEvent.plan->domeRadius) + reach;
        if (d.x * d.x + d.y * d.y > limit * limit) return false;
        if (++castleEvent.world->stats.guardRefused <= 8)
            Log::Info("Castle: the dome guard refuses a cast of slot {} at tick {}: its aim ({:.1f}, {:.1f}) is {:.1f} m from the centre", player - 1,
                      Tick(), point.x, point.z, std::sqrt(d.x * d.x + d.y * d.y));
        return true;
    }

    void Server::Impl::StepCastleWorldFight() {
        if (!castleEvent.world || !castleEvent.world->built) return;
        CastleWorld& cw = *castleEvent.world;
        const uint32_t t = Tick();
        CastleScope scope(*this);
        if (cw.resetTick == 0) {
            StepCastle();
            if (fight.sessionOver) {
                // The Ended phase ran out: no session ends here; the castle resets in place after the warning (the HUD reads
                // the Ended phase and its end tick).
                fight.sessionOver = false;
                fight.endNow = false;
                cw.resetTick = t + std::max<uint32_t>(settings.castleResetTicks, 1);
                fight.round.phaseEndTick = cw.resetTick;
                castleEvent.run.view.resetTick = cw.resetTick;   // the HUD shows the reset line while it is not 0
                Log::Info("Castle: the event ended at tick {}; Hollowkeep resets at tick {} ({} s)", t, cw.resetTick, settings.castleResetTicks / 60);
                SendRound();
            }
        } else {
            // The warning: the dead stand up at their points; nothing else runs until the reset, and the reset runs over
            // ticks until the castle opens (castle-siege.md "Time limits and the reset"). While it runs the dead wait:
            // a respawn now would follow the old castle state; StepCastle stands them up once the castle is open.
            if (!cw.reset.running)
                for (const auto& [id, p] : PlayersBySlot()) {
                    const sim::FighterState& f = fight.fighters[p->slot];
                    if (f.spawned && f.dead && t >= f.respawnTick) Respawn(p->slot);
                }
            if (t >= cw.resetTick) ResetCastle(kCastleResetChunksPerTick);
        }
        FlushRoster();
    }

    void Server::Impl::ResetNewLife(Peer& p, const glm::dvec3& feet) {
        // A respawn teleport (a new life: the client takes the state, never a correction).
        Player& pl = *p.player;
        if (pl.held != scene::kNoEntity) ReleaseGone(p);
        sim::FighterState& f = fight.fighters[p.slot];
        sim::StartLife(f, Rules(), Tick());
        StartNewLife(pl, feet, Tick());
    }

    std::vector<glm::ivec3> Server::Impl::DomeEditedChunks() const {
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(zone->simulation->World().VoxelSize());
        std::vector<glm::ivec3> chunks;
        for (const auto& [c, seq] : eventLog.modified)
            if (ChunkMeetsDome(c, chunkMetres, *castleEvent.plan)) chunks.push_back(c);
        std::sort(chunks.begin(), chunks.end(), [](const glm::ivec3& a, const glm::ivec3& b) { return std::tie(a.y, a.z, a.x) < std::tie(b.y, b.z, b.x); });
        return chunks;
    }

    bool Server::Impl::ResetCastle(uint32_t chunkBudget) {
        CastleWorld& cw = *castleEvent.world;
        if (EventZone() == nullptr) return false;
        // Inside a CastleScope (StepCastleWorldFight, ResetCastleNow): the current zone is the event zone.
        const auto start = std::chrono::steady_clock::now();
        CastleWorld::Reset& r = cw.reset;
        if (!r.running) BeginCastleReset();
        uint32_t made = 0;
        if (r.next == r.chunks.size() && r.rescans < kCastleResetRescans) {
            // Every listed chunk is made again; an operation that landed meanwhile (an expiry of conjured matter: no cast
            // reaches the dome while the reset runs) edited more: those too, before the castle opens (a bounded number of
            // times: matter that keeps changing a chunk must not hold the castle shut).
            ++r.rescans;
            const std::vector<glm::ivec3> more = DomeEditedChunks();
            r.chunks.insert(r.chunks.end(), more.begin(), more.end());
        }
        const bool open = r.next == r.chunks.size();
        if (!open) made = ResetCastleChunks(chunkBudget);
        const double ms = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() * 1000.0;
        ++r.ticks;
        r.maxChunks = std::max(r.maxChunks, made);
        r.ms += ms;
        r.maxTickMs = std::max(r.maxTickMs, ms);
        if (!open) return false;
        // The tick after the last chunk: the bodies again and the castle open.
        const auto finish = std::chrono::steady_clock::now();
        FinishCastleReset();
        const double finishMs = std::chrono::duration<double>(std::chrono::steady_clock::now() - finish).count() * 1000.0;
        cw.stats.lastResetMs = r.ms + finishMs;
        cw.stats.lastResetMaxTickMs = std::max(r.maxTickMs, ms + finishMs);
        Log::Info("Castle: reset at tick {}: {} moved out, {} bodies despawned, {} edited chunks made again, {:.1f} KiB of ChunkData to {} client(s) "
                  "({:.1f} KiB each at most), {:.1f} ms over {} ticks (at most {} chunks and {:.1f} ms a tick); open at tick {}",
                  r.tick, r.moved, r.despawned, r.chunks.size(), static_cast<double>(r.bytes) / 1024.0, r.clients.size(),
                  r.clients.empty() ? 0.0 : static_cast<double>(r.bytes) / 1024.0 / static_cast<double>(r.clients.size()), cw.stats.lastResetMs,
                  r.ticks, r.maxChunks, cw.stats.lastResetMaxTickMs, Tick());
        cw.stats.lastResetChunks = static_cast<uint32_t>(r.chunks.size());
        cw.stats.lastResetBodies = r.despawned;
        cw.stats.lastResetMoved = r.moved;
        cw.stats.lastResetClients = static_cast<uint32_t>(r.clients.size());
        cw.stats.lastResetBytes = r.bytes;
        cw.stats.lastResetTicks = r.ticks;
        cw.stats.lastResetMaxChunks = r.maxChunks;
        ++cw.stats.resets;
        r = CastleWorld::Reset{};
        SendRound();
        SendRoster();
        return true;
    }

    void Server::Impl::BeginCastleReset() {
        CastleWorld::Reset& r = castleEvent.world->reset;
        r = CastleWorld::Reset{};
        r.running = true;
        r.tick = Tick();
        voxel::World& ew = zone->simulation->World();
        // 1. Players still inside the castle's box go to the nearest attacker point.
        for (const auto& [id, p] : PlayersBySlot()) {
            Player& pl = *p->player;
            if (!castleEvent.plan->curtain.Holds(pl.state.position)) continue;
            std::optional<glm::dvec3> best;
            double bestD = std::numeric_limits<double>::max();
            for (const glm::vec3& a : castleEvent.plan->attackers) {
                const std::optional<glm::dvec3> ground = GroundFeet(ew, a.x, a.z);
                if (!ground) continue;
                const double d = glm::length(glm::dvec2(a.x - pl.state.position.x, a.z - pl.state.position.z));
                if (d < bestD) {
                    bestD = d;
                    best = ground;
                }
            }
            if (!best) continue;
            ResetNewLife(*p, *best);
            ++r.moved;
            Log::Info("Castle: slot {} moved out of the castle to ({:.1f}, {:.1f}, {:.1f}) for the reset, life {}", p->slot, best->x, best->y, best->z,
                      fight.fighters[p->slot].lifeSeq);
        }
        // 2. The event zone's bodies go (every hold first), with the usual despawns to its members.
        for (const auto& [id, p] : PlayersBySlot())
            if (p->player->held != scene::kNoEntity) ReleaseGone(*p);
        std::vector<scene::Entity> bodies;
        for (const auto [entity, netId] : zone->simulation->Scene().Registry().view<const scene::NetId>().each()) bodies.push_back(entity);
        for (const scene::Entity e : bodies) sim::Despawn(*zone->simulation, e, scene::DespawnReason::Destroyed);
        zone->mechanisms.clear();
        zone->doors.Forget();
        zone->cauldrons.clear();
        zone->bell = scene::kNoEntity;
        DrainDespawns();
        r.despawned = static_cast<uint32_t>(bodies.size());
        // 3. The dome's edited chunks, made again from this tick on (ResetCastleChunks).
        r.chunks = DomeEditedChunks();
    }

    uint32_t Server::Impl::ResetCastleChunks(uint32_t chunkBudget) {
        CastleWorld::Reset& r = castleEvent.world->reset;
        // 3. The dome's edited chunks: out of the edit store and the modified map, made again by the generator (the castle is
        // stamped by it) in every sim zone that holds them, and sent as ChunkData to every client whose window holds them.
        // Each one whole within this tick: no zone copy and no hash check sees half a reset.
        voxel::World& ew = zone->simulation->World();
        const size_t first = r.next;
        const size_t end = first + std::min<size_t>(chunkBudget, r.chunks.size() - first);
        for (; r.next < end; ++r.next) {
            const glm::ivec3 c = r.chunks[r.next];
            const std::vector<uint8_t> bytes = MakeChunkPristine(c, true);
            for (auto& [id, p] : peerTable.peers) {
                if (!p.joined || !p.hasWindow || !p.window.Contains(c)) continue;
                QueueChunk(p, c);
                p.resetHold.insert(c);
                r.bytes += bytes.size() + 16;
                r.clients.insert(p.slot);
            }
        }
        const std::span<const glm::ivec3> batch = std::span<const glm::ivec3>(r.chunks).subspan(first, end - first);
        // 3b. A member whose body the made-again terrain now holds (a crater filled again) stands on its top: a new life
        // there, the first free place at most 50 m up.
        if (!batch.empty() && ew.Materials() != nullptr) {
            const voxel::MaterialLibrary& materials = *ew.Materials();
            const float step = ew.VoxelSize();
            const auto blocked = [&](const glm::vec3& feet) {
                for (const float h : {0.1f, 0.6f, 1.1f, 1.6f})
                    if (sim::WalkSolid(materials, ew.GetVoxel(ew.WorldToVoxel(glm::dvec3(feet.x, feet.y + h, feet.z))))) return true;
                return false;
            };
            for (const auto& [id, p] : PlayersBySlot()) {
                glm::vec3 feet = p->player->state.position;
                // Only feet this batch can have buried (the body's chunks among the made-again ones).
                bool inBatch = false;
                for (const float h : {0.1f, 1.6f}) {
                    const glm::ivec3 c = voxel::VoxelToChunk(ew.WorldToVoxel(glm::dvec3(feet.x, feet.y + h, feet.z)));
                    inBatch = inBatch || std::find(batch.begin(), batch.end(), c) != batch.end();
                }
                if (!inBatch || !blocked(feet)) continue;
                for (int k = 0; k < 400 && blocked(feet); ++k) feet.y += step;
                if (blocked(feet)) continue;
                ResetNewLife(*p, glm::dvec3(feet) + glm::dvec3(0.0, 0.05, 0.0));
                ++r.moved;
                Log::Info("Castle: slot {} stood in the made-again terrain: lifted to ({:.1f}, {:.1f}, {:.1f}) for the reset", p->slot, feet.x, feet.y,
                          feet.z);
            }
        }
        return static_cast<uint32_t>(batch.size());
    }

    bool Server::Impl::ChunkInDome(const glm::ivec3& c) const {
        if (!castleEvent.world || !castleEvent.plan) return false;
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(SpawnZone().simulation->World().VoxelSize());
        return ChunkMeetsDome(c, chunkMetres, *castleEvent.plan);
    }

    bool Server::Impl::AnyZoneHolds(const glm::ivec3& c) const {
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            const voxel::World& w = z->simulation->World();
            const glm::ivec3 local = c - w.WindowMinChunk();
            if (!glm::any(glm::lessThan(local, glm::ivec3(0))) && !glm::any(glm::greaterThanEqual(local, w.WindowSize()))) return true;
        }
        return false;
    }

    bool Server::Impl::ZonesCanTake(const glm::ivec3& c) const {
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            const voxel::World& w = z->simulation->World();
            const glm::ivec3 local = c - w.WindowMinChunk();
            if (glm::any(glm::lessThan(local, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(local, w.WindowSize()))) continue;
            if (z->simulation->Chunks().UsedCount() >= z->simulation->Chunks().Capacity()) return false;
        }
        return true;
    }

    std::vector<uint8_t> Server::Impl::MakeChunkPristine(const glm::ivec3& c, bool install) {
        // Out of the modified map, the checks' recent changes and the edit store: a window that enters it later is told it
        // is pristine, and a zone that loads it later generates it.
        eventLog.modified.erase(c);
        std::erase_if(eventLog.recentChanged, [&](const std::pair<uint32_t, glm::ivec3>& rc) { return rc.second == c; });
        if (zoneSet.editStore) zoneSet.editStore->Erase(c);
        if (!install) return {};
        // Made again by the generator (the castle and the land's structures are stamped by it) in every sim zone whose
        // window holds it, whole within this tick: no zone copy and no hash check sees half of it.
        auto scratch = std::make_unique<voxel::Chunk>();
        const voxel::ChunkContent content = zoneSet.generator->Generate(c, *scratch);
        std::vector<uint8_t> bytes = voxel::EncodeChunk(content.kind, content.uniformId, scratch.get());
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            voxel::World& w = z->simulation->World();
            const glm::ivec3 local = c - w.WindowMinChunk();
            if (glm::any(glm::lessThan(local, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(local, w.WindowSize()))) continue;
            if (const voxel::SetChunkResult r = w.SetChunkEncoded(c, bytes, voxel::InstallMode::Edit); r != voxel::SetChunkResult::Installed) {
                // The zone keeps its old copy (the castle's reset takes that risk as before; the idle regeneration asks
                // ZonesCanTake first). Logged: a later unload would write the edit back.
                Log::Warn("World: chunk ({}, {}, {}) not made again in zone {}: {}", c.x, c.y, c.z, z->id,
                          r == voxel::SetChunkResult::StoreFull ? "store full" : "not installed");
                continue;
            }
            w.ForgetEdits(c);   // pristine again: never saved back into the edit store
            if (!z->hashCache.empty()) z->hashStale.insert(c);
        }
        return bytes;
    }

    void Server::Impl::FinishCastleReset() {
        CastleWorld& cw = *castleEvent.world;
        // 4. The template's mechanisms and props again; the event back to Open.
        cw.resetTick = 0;
        fight.round = sim::Round{};
        fight.loggedPhase = sim::RoundPhase::Warmup;
        // The event's run back to its defaults (the view's resetTick 0: the HUD drops the reset line) and new marks for the
        // compass: one reset of the part, so no field of the run is missed (design/cleanup.md R8).
        castleEvent.ResetRun();
        for (const auto& [id, p] : PlayersBySlot()) fight.fighters[p->slot].team = sim::kSiegeAttackers;
        // BuildCastleBodies makes the mechanisms and props in the event zone (the lights stay: they never changed).
        BuildCastleBodies();
    }

    void Server::Impl::ReleaseResetHolds(PeerId id, Peer& p) {
        if (p.resetHold.empty()) return;
        // Every held chunk is sent and the bulk channel has drained: the client has its new copy before any later check.
        for (const glm::ivec3& c : p.resetHold)
            if (p.queued.contains(c)) return;
        if (transport.ChannelBytesInFlight(id, Channel::Bulk) != 0) return;
        p.resetHold.clear();
    }

    std::string Server::Impl::CastleWorldLine() const {
        if (!castleEvent.world) return {};
        const CastleWorld& cw = *castleEvent.world;
        uint32_t members = 0;
        for (const auto& [id, p] : peerTable.peers) members += p.player && InEventZone(p) ? 1u : 0u;
        const Zone* ez = EventZone();
        return std::format("Castle: world: event zone {} ({}), {} member(s), phase {}, loads {}, ends {} ({} for players' zones), enters {}, leaves {}, guard refused {}, "
                           "resets {} (last: {} chunks, {} bodies, {} moved out, {:.1f} KiB to {} client(s), {:.1f} ms over {} ticks, at most {} chunks and {:.1f} ms a tick){}, store {} slots",
                           cw.zoneId, cw.built ? "built" : ez ? "loading" : "none", members, sim::ToString(fight.round.phase), cw.stats.loads, cw.stats.ends, cw.stats.yields,
                           cw.stats.enters, cw.stats.leaves, cw.stats.guardRefused, cw.stats.resets, cw.stats.lastResetChunks,
                           cw.stats.lastResetBodies, cw.stats.lastResetMoved, static_cast<double>(cw.stats.lastResetBytes) / 1024.0,
                           cw.stats.lastResetClients, cw.stats.lastResetMs, cw.stats.lastResetTicks, cw.stats.lastResetMaxChunks,
                           cw.stats.lastResetMaxTickMs, cw.reset.running ? ", resetting" : "", ez ? ez->simulation->Chunks().UsedCount() : 0u);
    }

    uint32_t Server::EventZoneId() const { return m_Impl->castleEvent.world ? m_Impl->castleEvent.world->zoneId : 0u; }
    uint32_t Server::CastleResets() const { return m_Impl->castleEvent.world ? m_Impl->castleEvent.world->stats.resets : 0u; }
    std::string Server::CastleWorldLine() const { return m_Impl->CastleWorldLine(); }
    bool Server::ResetCastleNow() {
        Impl& s = *m_Impl;
        if (!s.castleEvent.world || !s.castleEvent.world->built) return false;
        Impl::CastleScope scope(s);
        if (s.castleEvent.world->resetTick == 0) s.castleEvent.world->resetTick = s.Tick();
        while (s.EventZone() != nullptr && !s.ResetCastle(std::numeric_limits<uint32_t>::max())) {}   // at once: every chunk, then the opening
        return true;
    }
    bool Server::StartCastleReset() {
        Impl& s = *m_Impl;
        if (!s.castleEvent.world || !s.castleEvent.world->built || s.castleEvent.world->reset.running) return false;
        Impl::CastleScope scope(s);
        s.castleEvent.world->resetTick = s.Tick();   // StepCastleWorldFight continues it from the next tick
        s.ResetCastle(kCastleResetChunksPerTick);
        return true;
    }
    bool Server::CastleResetRunning() const { return m_Impl->castleEvent.world && m_Impl->castleEvent.world->reset.running; }
}
