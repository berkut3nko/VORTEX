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
// it loads when a player comes within 300 m and ends 60 s after the last one left, in Open only. A player whose feet
// come within 120 m (the band's outer edge) moves into it, and moves back into a world zone past 124 m. The world stays
// a sandbox: the event's rules run for the event zone's members only (CastleScope).
namespace vortex::net {
    using namespace detail;

    Server::Impl::CastleScope::CastleScope(Impl& impl) : s(impl), was(impl.castleScope) {
        if (Zone* z = s.EventZone()) zone.emplace(s, *z);
        if (!was) {
            s.castleScope = true;
            std::swap(s.tmpl, s.castleWorld->tmpl);
        }
    }

    Server::Impl::CastleScope::~CastleScope() {
        if (!was) {
            std::swap(s.tmpl, s.castleWorld->tmpl);
            s.castleScope = false;
        }
    }

    double Server::Impl::DomeDistance(const glm::vec3& feet) const {
        if (!castlePlan) return std::numeric_limits<double>::max();
        const glm::dvec2 d = glm::dvec2(feet.x, feet.z) - glm::dvec2(castlePlan->domeCentre);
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
        voxel::MaterialLibrary scratch;
        const voxel::FortPlan plan =
            voxel::PlanFort(*region.land, sim::RegionLandSettings(region, *region.land, voxel::RegisterDefaultWorldMaterials(scratch)));
        castlePlan = sim::MakeCastleEventPlan(plan);
        compass.emplace(sim::MakeSiegeCompassPlan(plan));
        // Team spawns are only the fallback of Respawn (the event's points come first): the first two attacker points.
        for (size_t t = 0; t < 2 && t < castlePlan->attackers.size(); ++t)
            cw.rules.teamSpawns[t] = glm::vec2(castlePlan->attackers[t].x, castlePlan->attackers[t].z);
        castleWorld = std::move(cw);
        Log::Info("Castle: the event on the world server: dome {:.0f} m round ({:.1f}, {:.1f}), the event zone {} x {} chunks loads within "
                  "{:.0f} m; {} mechanisms, {} props, {} lights; Live {} s, the reset {} s after the end",
                  castlePlan->domeRadius, castlePlan->domeCentre.x, castlePlan->domeCentre.y, kEventZoneChunks, kEventZoneChunks,
                  kEventLoadMetres, castleWorld->tmpl.mechanisms.size(), castleWorld->tmpl.objects.size(), castleWorld->tmpl.lights.size(),
                  castleWorld->rules.roundTicks / 60, settings.castleResetTicks / 60);
    }

    namespace {
        /// The chunks of the castle's curtain box, every row of the window: what must be loaded before the bodies are made.
        void CastleBox(const voxel::World& w, const sim::CastleEventPlan& plan, glm::ivec3& lo, glm::ivec3& hi) {
            const glm::ivec3 a = voxel::VoxelToChunk(w.WorldToVoxel(glm::dvec3(plan.curtain.min)));
            const glm::ivec3 b = voxel::VoxelToChunk(w.WorldToVoxel(glm::dvec3(plan.curtain.max)));
            lo = glm::ivec3(std::min(a.x, b.x) - 1, w.WindowMinChunk().y, std::min(a.z, b.z) - 1);
            hi = glm::ivec3(std::max(a.x, b.x) + 1, w.WindowMinChunk().y + w.WindowSize().y - 1, std::max(a.z, b.z) + 1);
        }

        bool BoxLoaded(const voxel::World& w, const glm::ivec3& lo, const glm::ivec3& hi) {
            for (int32_t x = lo.x; x <= hi.x; ++x)
                for (int32_t z = lo.z; z <= hi.z; ++z)
                    for (int32_t y = lo.y; y <= hi.y; ++y) {
                        const voxel::CellState state = w.StateOf({x, y, z});
                        if (state == voxel::CellState::Unloaded || state == voxel::CellState::Loading) return false;
                    }
            return true;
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
        if (!castleWorld || !castlePlan) return;
        CastleWorld& cw = *castleWorld;
        const uint32_t t = Tick();
        bool near = false;
        for (const auto& [id, p] : peers)
            if (p.joined && p.player && DomeDistance(p.player->state.position) <= kEventLoadMetres) near = true;
        if (near) cw.lastNearTick = t;
        Zone* ez = EventZone();
        if (ez == nullptr) {
            if (near && t % 30 == 0) MakeEventZone();
            return;
        }
        if (!cw.built) {
            glm::ivec3 lo, hi;
            CastleBox(ez->simulation->World(), *castlePlan, lo, hi);
            if (t % 10 == 0 && BoxLoaded(ez->simulation->World(), lo, hi)) BuildCastleBodies();
            return;
        }
        // The zone ends only in Open, with nobody in it or on the way to it, 60 s after the last player left 300 m.
        if (cw.resetTick != 0 || castleState.phase != sim::CastlePhase::Open || round.phase != sim::RoundPhase::Warmup) return;
        if (t - cw.lastNearTick < kEventEndTicks) return;
        for (const auto& [id, p] : peers)
            if (p.player && (p.zoneId == cw.zoneId || p.targetZone == cw.zoneId)) return;
        if (!ez->castContext.schedule.empty()) return;   // conjured matter waiting to expire keeps it (open-world.md)
        const uint32_t id = cw.zoneId;
        EndZone(id);
        cw.zoneId = 0;
        cw.built = false;
        castleState = sim::CastleEventState{};
        ++cw.stats.ends;
        Log::Info("Castle: the event zone {} ended at tick {}: nobody within {:.0f} m for {} s", id, t, kEventLoadMetres, kEventEndTicks / 60);
    }

    void Server::Impl::MakeEventZone() {
        CastleWorld& cw = *castleWorld;
        uint64_t estimate = 0, used = 0;
        if (!ZoneBudgetAllows(kEventZoneChunks, estimate, used)) {
            if (!cw.refusedLogged)
                Log::Warn("Castle: zone budget: no event zone yet: {} slots in use and about {} more would pass 95 % of {}", used, estimate,
                          zoneConfig.chunkCapacity);
            cw.refusedLogged = true;
            return;
        }
        Zone* z = MakeZone(kEventZoneChunks);
        if (z == nullptr) {
            Fail("the event zone's physics could not be started");
            return;
        }
        z->simulation->SetTick(Tick());
        z->slotEstimate = estimate;
        for (const sim::Zone& live : SpawnZone().simulation->Zones().All()) z->simulation->Zones().Insert(live);
        {
            ZoneScope scope(*this, *z);
            InitCastContext();
            zone->castContext.nextZoneId = magicZoneCounter;
        }
        // A fixed window round the dome's centre (ZoneFocus keeps it there).
        z->focus = sim::RegionWindowFocus(region);
        z->focus.x = castlePlan->domeCentre.x;
        z->focus.z = castlePlan->domeCentre.y;
        z->simulation->UpdateStreaming(z->focus, {});
        glm::ivec3 lo, hi;
        CastleBox(z->simulation->World(), *castlePlan, lo, hi);
        z->simulation->World().RequestLoad(lo, hi);
        cw.zoneId = z->id;
        cw.madeTick = Tick();
        cw.built = false;
        ++cw.stats.loads;
        ++zoneStats.made;
        Log::Info("Castle: the event zone {} made at tick {}: {} x {} chunks round ({:.0f}, {:.0f}), about {} slots", z->id, Tick(), kEventZoneChunks,
                  kEventZoneChunks, castlePlan->domeCentre.x, castlePlan->domeCentre.y, estimate);
    }

    void Server::Impl::BuildCastleBodies() {
        CastleWorld& cw = *castleWorld;
        Zone* ez = EventZone();
        if (ez == nullptr) return;
        const auto start = std::chrono::steady_clock::now();
        ZoneScope scope(*this, *ez);
        sim::Simulation& sim = *zone->simulation;
        const sim::RegionTemplate& castle = castleScope ? tmpl : cw.tmpl;   // a CastleScope holds it in `tmpl`
        tickFlushCooks += sim.Terrain().FlushBox(sim::PlayerReach(glm::vec3(castlePlan->hall.min), settings.player));
        uint32_t props = 0;
        for (const scene::Entity entity : sim::CreateTemplateObjects(sim, castle))
            if (entity != scene::kNoEntity) {
                EmitObjectSpawn(sim::Replicate(sim, entity, false), entity);
                ++props;
            }
        zone->mechanisms = sim::CreateTemplateMechanisms(sim, castle);
        std::vector<uint32_t> ids;
        for (const scene::Entity e : zone->mechanisms) ids.push_back(sim::Replicate(sim, e, false));
        for (size_t i = 0; i < zone->mechanisms.size(); ++i) {
            if (scene::Mechanism* m = sim.Scene().TryGet<scene::Mechanism>(zone->mechanisms[i])) m->linkedNetId = NetIdOf(m->linked);
            EmitMechanismSpawn(ids[i], zone->mechanisms[i]);
        }
        // The lights go to every client once and stay (presentation only: no check counts them, no zone holds them).
        if (!cw.lightsMade) {
            Audience all;
            for (const sim::TemplateLight& light : castle.lights) {
                EntitySpawn spawn;
                spawn.netId = sim::AllocateNetId(sim);
                spawn.light = light;
                lights[spawn.netId] = light;
                Emit(spawn, &all);
            }
            cw.lightsMade = true;
        }
        // The castle stands open: G2's portcullises up (the claim drops them).
        CastleLever(1);
        CastleLever(3);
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
        if (!castleWorld || castleWorld->zoneId == 0) return;
        CastleWorld& cw = *castleWorld;
        PeerId self = 0;
        for (const auto& [id, q] : peers)
            if (&q == &p) self = id;
        sim::FighterState& f = fighters[p.slot];
        const glm::vec3 feet = p.player->state.position;
        if (to == cw.zoneId) {
            // A member: an attacker side unless its side defends (castle-siege.md "Roles": a side keeps its role for the event).
            const auto side = castleState.slotSide.find(p.slot);
            f.team = side != castleState.slotSide.end() && castleState.defenders != 0 && side->second == castleState.defenders ? sim::kSiegeDefenders
                                                                                                                            : sim::kSiegeAttackers;
            ++cw.stats.enters;
            Log::Info("Castle: slot {} enters the event zone at tick {}, {:.1f} m from the centre (team {}, phase {})", p.slot, Tick(),
                      DomeDistance(feet), f.team, sim::ToString(round.phase));
            CastleScope scope(*this);
            Send(self, Channel::Events, Encode(MakeRoundUpdate()));
            SendRoster();
        } else if (from == cw.zoneId) {
            f.team = sim::kNoTeam;
            ++cw.stats.leaves;
            Log::Info("Castle: slot {} leaves the event zone at tick {}, {:.1f} m from the centre", p.slot, Tick(), DomeDistance(feet));
            Send(self, Channel::Events, Encode(RoundUpdate{}));   // the world's sandbox again
            CastleScope scope(*this);
            SendRoster();
        }
    }

    int Server::Impl::CastleDamageOf(const sim::DamageEvent& event) const {
        if (!castleWorld || castleWorld->zoneId == 0 || event.target == 0) return 0;
        if (event.cause == static_cast<uint8_t>(sim::DamageCause::Goblin)) return 0;
        const auto peerOf = [this](uint8_t player) -> const Peer* {
            for (const auto& [id, p] : peers)
                if (p.joined && p.player && p.slot + 1u == player) return &p;
            return nullptr;
        };
        const Peer* victim = peerOf(event.target);
        if (victim == nullptr || !InEventZone(*victim)) return 0;
        // A member in the band takes none, and a player outside the dome deals none (castle-siege.md "The event in the open world as built").
        if (round.phase != sim::RoundPhase::Live || !sim::InDome(*castlePlan, victim->player->state.position)) return 2;
        if (event.source != 0 && event.source != event.target) {
            const Peer* source = peerOf(event.source);
            if (source == nullptr || !InEventZone(*source) || !sim::InDome(*castlePlan, source->player->state.position)) return 2;
        }
        return 1;
    }

    bool Server::Impl::CastleCaster(uint8_t player) const {
        if (!castleWorld || castleScope || castleWorld->zoneId == 0 || player == 0) return false;
        for (const auto& [id, p] : peers)
            if (p.joined && p.player && p.slot + 1u == player) return InEventZone(p) && sim::InDome(*castlePlan, p.player->state.position);
        return false;
    }

    bool Server::Impl::CastleEnvironment(uint8_t slot) const {
        if (!castleWorld || castleWorld->zoneId == 0 || round.phase != sim::RoundPhase::Live) return false;
        for (const auto& [id, p] : peers)
            if (p.joined && p.player && p.slot == slot) return InEventZone(p) && sim::InDome(*castlePlan, p.player->state.position);
        return false;
    }

    glm::dvec3 Server::Impl::SpellAimPoint(const sim::ActionRequest& request) const {
        const glm::dvec3 eye = request.eye;
        const glm::vec3 dir = glm::length(request.dir) > 0.0f ? glm::normalize(request.dir) : glm::vec3(0.0f, -1.0f, 0.0f);
        const voxel::WorldRayHit hit = zone->simulation->World().Raycast(eye, dir, settings.player.castRange);
        return hit.hit ? hit.position : eye + glm::dvec3(dir) * static_cast<double>(settings.player.castRange);
    }

    bool Server::Impl::DomeGuardRefuses(uint8_t player, const glm::dvec3& point, double reach) {
        if (!castleWorld || !castlePlan || player == 0) return false;
        const Peer* p = PeerOfSlot(player);
        if (p == nullptr) return false;
        // A member in the dome shapes the castle under the event's rules; everyone else is outside.
        if (InEventZone(*p) && sim::InDome(*castlePlan, p->player->state.position)) return false;
        const glm::dvec2 d = glm::dvec2(point.x, point.z) - glm::dvec2(castlePlan->domeCentre);
        const double limit = static_cast<double>(castlePlan->domeRadius) + reach;
        if (d.x * d.x + d.y * d.y > limit * limit) return false;
        if (++castleWorld->stats.guardRefused <= 8)
            Log::Info("Castle: the dome guard refuses a cast of slot {} at tick {}: its aim ({:.1f}, {:.1f}) is {:.1f} m from the centre", player - 1,
                      Tick(), point.x, point.z, std::sqrt(d.x * d.x + d.y * d.y));
        return true;
    }

    void Server::Impl::StepCastleWorldFight() {
        if (!castleWorld || !castleWorld->built) return;
        CastleWorld& cw = *castleWorld;
        const uint32_t t = Tick();
        CastleScope scope(*this);
        if (cw.resetTick == 0) {
            StepCastle();
            if (sessionOver) {
                // The Ended phase ran out: no session ends here; the castle resets in place after the warning (the HUD reads
                // the Ended phase and its end tick).
                sessionOver = false;
                endNow = false;
                cw.resetTick = t + std::max<uint32_t>(settings.castleResetTicks, 1);
                round.phaseEndTick = cw.resetTick;
                castleView.resetTick = cw.resetTick;   // the HUD shows the reset line while it is not 0
                Log::Info("Castle: the event ended at tick {}; Hollowkeep resets at tick {} ({} s)", t, cw.resetTick, settings.castleResetTicks / 60);
                SendRound();
            }
        } else {
            // The warning: the dead stand up at their points; nothing else runs until the reset.
            for (const auto& [id, p] : PlayersBySlot()) {
                const sim::FighterState& f = fighters[p->slot];
                if (f.spawned && f.dead && t >= f.respawnTick) Respawn(p->slot);
            }
            if (t >= cw.resetTick) ResetCastle();
        }
        FlushRoster();
    }

    void Server::Impl::ResetCastle() {
        CastleWorld& cw = *castleWorld;
        Zone* ez = EventZone();
        if (ez == nullptr) return;
        const auto start = std::chrono::steady_clock::now();
        const uint32_t tick = Tick();
        // Inside a CastleScope (StepCastleWorldFight): the current zone is the event zone.
        voxel::World& ew = zone->simulation->World();
        // A respawn teleport (a new life: the client takes the state, never a correction).
        const auto newLife = [&](Peer& p, const glm::dvec3& feet) {
            Player& pl = *p.player;
            if (pl.held != scene::kNoEntity) ReleaseGone(p);
            sim::FighterState& f = fighters[p.slot];
            sim::StartLife(f, Rules(), tick);
            pl.state = sim::PlayerState{};
            pl.state.position = glm::vec3(feet);
            pl.state.lastButtons = sim::kPlayerButtonMask;
            sim::StartFreshLife(pl.state);
            pl.lateJump = false;
            sim::RestorePlayer(zone->simulation->Physics(), pl.character, pl.state);
            tickFlushCooks += zone->simulation->Terrain().FlushBox(sim::PlayerReach(pl.state.position, settings.player));
            pl.Store(tick);
        };
        // 1. Players still inside the castle's box go to the nearest attacker point.
        uint32_t moved = 0;
        for (const auto& [id, p] : PlayersBySlot()) {
            Player& pl = *p->player;
            if (!castlePlan->curtain.Holds(pl.state.position)) continue;
            std::optional<glm::dvec3> best;
            double bestD = std::numeric_limits<double>::max();
            for (const glm::vec3& a : castlePlan->attackers) {
                const voxel::WorldRayHit hit = ew.Raycast(glm::dvec3(a.x, static_cast<double>(region.heightRange.y) - 0.5, a.z), glm::vec3(0.0f, -1.0f, 0.0f), 256.0f);
                if (!hit.hit) continue;
                const double d = glm::length(glm::dvec2(a.x - pl.state.position.x, a.z - pl.state.position.z));
                if (d < bestD) {
                    bestD = d;
                    best = glm::dvec3(a.x, hit.position.y + 0.05, a.z);
                }
            }
            if (!best) continue;
            newLife(*p, *best);
            ++moved;
            Log::Info("Castle: slot {} moved out of the castle to ({:.1f}, {:.1f}, {:.1f}) for the reset, life {}", p->slot, best->x, best->y, best->z,
                      fighters[p->slot].lifeSeq);
        }
        // 2. The event zone's bodies go (every hold first), with the usual despawns to its members.
        for (const auto& [id, p] : PlayersBySlot())
            if (p->player->held != scene::kNoEntity) ReleaseGone(*p);
        std::vector<scene::Entity> bodies;
        for (const auto [entity, netId] : zone->simulation->Scene().Registry().view<const scene::NetId>().each()) bodies.push_back(entity);
        for (const scene::Entity e : bodies) sim::Despawn(*zone->simulation, e, scene::DespawnReason::Destroyed);
        zone->mechanisms.clear();
        DrainDespawns();
        // 3. The dome's edited chunks: out of the edit store and the modified map, made again by the generator (the castle is
        // stamped by it) in every sim zone that holds them, and sent as ChunkData to every client whose window holds them.
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(ew.VoxelSize());
        std::vector<glm::ivec3> chunks;
        for (const auto& [c, seq] : modified)
            if (ChunkMeetsDome(c, chunkMetres, *castlePlan)) chunks.push_back(c);
        std::sort(chunks.begin(), chunks.end(), [](const glm::ivec3& a, const glm::ivec3& b) { return std::tie(a.y, a.z, a.x) < std::tie(b.y, b.z, b.x); });
        auto scratch = std::make_unique<voxel::Chunk>();
        uint64_t bytesOut = 0;
        std::set<uint8_t> clients;
        for (const glm::ivec3& c : chunks) {
            *scratch = voxel::Chunk{};
            const voxel::ChunkContent content = generator->Generate(c, *scratch);
            const std::vector<uint8_t> bytes = voxel::EncodeChunk(content.kind, content.uniformId, scratch.get());
            modified.erase(c);
            if (editStore) editStore->Erase(c);
            for (const std::unique_ptr<Zone>& z : zones) {
                voxel::World& w = z->simulation->World();
                const glm::ivec3 local = c - w.WindowMinChunk();
                if (glm::any(glm::lessThan(local, glm::ivec3(0))) || glm::any(glm::greaterThanEqual(local, w.WindowSize()))) continue;
                if (w.SetChunkEncoded(c, bytes, voxel::InstallMode::Edit) != voxel::SetChunkResult::Installed) continue;
                w.ForgetEdits(c);   // pristine again: never saved back into the edit store
                if (!z->hashCache.empty()) z->hashStale.insert(c);
            }
            for (auto& [id, p] : peers) {
                if (!p.joined || !p.hasWindow || !p.window.Contains(c)) continue;
                QueueChunk(p, c);
                p.resetHold.insert(c);
                bytesOut += bytes.size() + 16;
                clients.insert(p.slot);
            }
        }
        std::erase_if(recentChanged, [&](const std::pair<uint32_t, glm::ivec3>& r) { return ChunkMeetsDome(r.second, chunkMetres, *castlePlan); });
        // 3b. A member whose body the made-again terrain now holds (a crater filled again) stands on its top: a new life
        // there, the first free place at most 50 m up.
        if (!chunks.empty() && ew.Materials() != nullptr) {
            const voxel::MaterialLibrary& materials = *ew.Materials();
            const float step = ew.VoxelSize();
            const auto blocked = [&](const glm::vec3& feet) {
                for (const float h : {0.1f, 0.6f, 1.1f, 1.6f})
                    if (sim::WalkSolid(materials, ew.GetVoxel(ew.WorldToVoxel(glm::dvec3(feet.x, feet.y + h, feet.z))))) return true;
                return false;
            };
            for (const auto& [id, p] : PlayersBySlot()) {
                glm::vec3 feet = p->player->state.position;
                if (!blocked(feet)) continue;
                for (int k = 0; k < 400 && blocked(feet); ++k) feet.y += step;
                if (blocked(feet)) continue;
                newLife(*p, glm::dvec3(feet) + glm::dvec3(0.0, 0.05, 0.0));
                ++moved;
                Log::Info("Castle: slot {} stood in the made-again terrain: lifted to ({:.1f}, {:.1f}, {:.1f}) for the reset", p->slot, feet.x, feet.y,
                          feet.z);
            }
        }
        // 4. The template's mechanisms and props again; the event back to Open.
        const size_t despawned = bodies.size();
        cw.resetTick = 0;
        round = sim::Round{};
        loggedPhase = sim::RoundPhase::Warmup;
        castleState = sim::CastleEventState{};
        castleTickets.clear();
        castleWasDead = {};
        castleSpawnChoice = {};
        castleHoldSide = 0;
        castleEscaped = 0;
        castleWinnerSide = 0;
        castleSidesKept = 0;
        castleMembers.clear();
        castleMarkTo = {};
        castleView = sim::CastleEventView{};   // resetTick 0: the HUD drops the reset line
        castleViewSent = sim::CastleEventView{};
        {
            voxel::MaterialLibrary lib;
            const voxel::FortPlan plan =
                voxel::PlanFort(*region.land, sim::RegionLandSettings(region, *region.land, voxel::RegisterDefaultWorldMaterials(lib)));
            compass.emplace(sim::MakeSiegeCompassPlan(plan));
        }
        for (const auto& [id, p] : PlayersBySlot()) fighters[p->slot].team = sim::kSiegeAttackers;
        // BuildCastleBodies makes the mechanisms and props in the event zone (the lights stay: they never changed).
        BuildCastleBodies();
        const double ms = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() * 1000.0;
        ++cw.stats.resets;
        cw.stats.lastResetChunks = static_cast<uint32_t>(chunks.size());
        cw.stats.lastResetBodies = static_cast<uint32_t>(despawned);
        cw.stats.lastResetMoved = moved;
        cw.stats.lastResetClients = static_cast<uint32_t>(clients.size());
        cw.stats.lastResetBytes = bytesOut;
        cw.stats.lastResetMs = ms;
        Log::Info("Castle: reset at tick {}: {} moved out, {} bodies despawned, {} edited chunks made again, {:.1f} KiB of ChunkData to {} client(s) "
                  "({:.1f} KiB each at most), {:.1f} ms; open",
                  tick, moved, despawned, chunks.size(), static_cast<double>(bytesOut) / 1024.0, clients.size(),
                  clients.empty() ? 0.0 : static_cast<double>(bytesOut) / 1024.0 / static_cast<double>(clients.size()), ms);
        SendRound();
        SendRoster();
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
        if (!castleWorld) return {};
        const CastleWorld& cw = *castleWorld;
        uint32_t members = 0;
        for (const auto& [id, p] : peers) members += p.player && InEventZone(p) ? 1u : 0u;
        const Zone* ez = EventZone();
        return std::format("Castle: world: event zone {} ({}), {} member(s), phase {}, loads {}, ends {}, enters {}, leaves {}, guard refused {}, "
                           "resets {} (last: {} chunks, {} bodies, {} moved out, {:.1f} KiB to {} client(s), {:.1f} ms), store {} slots",
                           cw.zoneId, cw.built ? "built" : ez ? "loading" : "none", members, sim::ToString(round.phase), cw.stats.loads, cw.stats.ends,
                           cw.stats.enters, cw.stats.leaves, cw.stats.guardRefused, cw.stats.resets, cw.stats.lastResetChunks,
                           cw.stats.lastResetBodies, cw.stats.lastResetMoved, static_cast<double>(cw.stats.lastResetBytes) / 1024.0,
                           cw.stats.lastResetClients, cw.stats.lastResetMs, ez ? ez->simulation->Chunks().UsedCount() : 0u);
    }

    uint32_t Server::EventZoneId() const { return m_Impl->castleWorld ? m_Impl->castleWorld->zoneId : 0u; }
    uint32_t Server::CastleResets() const { return m_Impl->castleWorld ? m_Impl->castleWorld->stats.resets : 0u; }
    std::string Server::CastleWorldLine() const { return m_Impl->CastleWorldLine(); }
    bool Server::ResetCastleNow() {
        Impl& s = *m_Impl;
        if (!s.castleWorld || !s.castleWorld->built) return false;
        Impl::CastleScope scope(s);
        s.ResetCastle();
        return true;
    }
}
