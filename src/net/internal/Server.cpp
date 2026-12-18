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
#include <filesystem>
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

namespace vortex::net {
    using namespace detail;

    Server::Impl::Impl(ServerSettings s, ITransport& t) : settings(std::move(s)), transport(t), region(settings.session.region) {}

    Server::Impl::~Impl() {
        SaveQuests();
        // The scene is cleared when the simulation goes: no despawn may reach a zone already gone.
        for (const std::unique_ptr<Zone>& z : zoneSet.zones)
            if (z->simulation) z->simulation->Scene().Registry().on_destroy<scene::NetId>().disconnect<&Zone::OnNetIdDestroyed>(*z);
    }

    Zone* Server::Impl::MakeZone(int32_t size) {
        sim::SimulationConfig config = zoneSet.zoneConfig;
        if (size > 0) config.world.windowSize = glm::ivec3(size, config.world.windowSize.y, size);
        auto z = std::make_unique<Zone>();
        z->id = zoneSet.nextZoneId++;
        z->size = size;
        z->simulation = std::make_unique<sim::Simulation>(config);
        if (!z->simulation->Initialize(zoneSet.generator)) return nullptr;
        // All-or-nothing edits: an op that meets a chunk this zone has not loaded changes nothing (CheckOp).
        z->simulation->World().SetWholeEdits(true);
        sim::SetPlayAreaWalls(z->simulation->Physics(), playArea, settings.player);   // StepPlayer's walls (WP1)
        // Every destruction of a replicated entity becomes an EntityDespawn (stage 6).
        z->simulation->Scene().Registry().on_destroy<scene::NetId>().connect<&Zone::OnNetIdDestroyed>(*z);
        zoneSet.zones.push_back(std::move(z));
        return zoneSet.zones.back().get();
    }

    void Server::Impl::RefreshHashes(size_t budget) {
        for (auto it = zone->hashStale.begin(); it != zone->hashStale.end() && budget > 0; --budget) {
            (void)CachedHash(*it, *it + glm::ivec3(1));
            it = zone->hashStale.erase(it);
        }
    }

    voxel::WorldHashResult Server::Impl::CachedHash(const Zone& in, const glm::ivec3& min, const glm::ivec3& max) const {
        const voxel::World& w = in.simulation->World();
        const glm::ivec3 wmin = w.WindowMinChunk(), wsize = w.WindowSize();
        if (in.hashCache.size() != static_cast<size_t>(wsize.x) * static_cast<size_t>(wsize.y) * static_cast<size_t>(wsize.z))
            in.hashCache.assign(static_cast<size_t>(wsize.x) * static_cast<size_t>(wsize.y) * static_cast<size_t>(wsize.z), {});
        voxel::WorldHashResult result;
        for (int z = min.z; z < max.z; ++z)
            for (int y = min.y; y < max.y; ++y)
                for (int x = min.x; x < max.x; ++x) {
                    const glm::ivec3 c(x, y, z), local = c - wmin;
                    uint64_t hash = voxel::kAirChunkHash;
                    const uint64_t revision = w.ChunkRevision(c);
                    const bool inside = glm::all(glm::greaterThanEqual(local, glm::ivec3(0))) && glm::all(glm::lessThan(local, wsize));
                    if (revision == 0 || !inside) {
                        if (!voxel::ChunkHashAt(w, c, hash)) {
                            ++result.notLoaded;
                            continue;
                        }
                    } else {
                        HashEntry& e = in.hashCache[(static_cast<size_t>(local.z) * static_cast<size_t>(wsize.y) + static_cast<size_t>(local.y)) *
                                                      static_cast<size_t>(wsize.x) +
                                                  static_cast<size_t>(local.x)];
                        if (e.revision != revision) {
                            if (!voxel::ChunkHashAt(w, c, e.hash)) {
                                ++result.notLoaded;
                                continue;
                            }
                            e.revision = revision;
                            ++hashesComputed;
                        }
                        hash = e.hash;
                    }
                    if (hash == voxel::kAirChunkHash) continue;
                    result.hash += voxel::WorldHashTerm(c, hash);
                    ++result.solidChunks;
                }
        return result;
    }

    std::vector<glm::dvec3> Server::Impl::ColliderFocus() const {
        std::vector<glm::dvec3> focus = PlayerFocus();
        focus.push_back(glm::dvec3(tmpl.spawn));
        // [wp-7] The team spawns too: a join or a respawn finds their ground built.
        if (settings.session.fight.Active())
            for (const glm::vec2& at : settings.session.fight.teamSpawns)
                focus.push_back(glm::dvec3(at.x, static_cast<double>(tmpl.spawn.y), at.y));
        return focus;
    }

    SyncBox Server::Impl::ServerBox() const { return ZoneBox(*zone); }

    glm::dvec3 Server::Impl::WindowFocus() const {
        // The middle of the joined players' feet (x / z box), at the rows' middle height; the region's focus without any.
        glm::dvec3 focus = sim::RegionWindowFocus(region);
        bool any = false;
        glm::dvec2 lo(0.0), hi(0.0);
        for (const auto& [id, p] : peerTable.peers) {
            if (!p.joined || !p.player) continue;
            const glm::dvec2 at(p.player->state.position.x, p.player->state.position.z);
            lo = any ? glm::min(lo, at) : at;
            hi = any ? glm::max(hi, at) : at;
            any = true;
        }
        if (any) {
            focus.x = (lo.x + hi.x) * 0.5;
            focus.z = (lo.y + hi.y) * 0.5;
        }
        return focus;
    }

    std::string Server::Impl::WorldLine() const {
        if (Zoned()) return ZonesWorldLine();
        const voxel::World& w = zone->simulation->World();
        const voxel::WorldStats ws = w.Stats();
        const SyncBox box = ServerBox();
        return std::format("World: zones 1, window ({}, {})..({}, {}) chunks, tick {}, chunks {} dense / {} packed, store {} / {} slots, "
                           "edited {}, kept {} in the edit store, {} recenters, {} pending, {} ticks leashed",
                           box.min.x, box.min.z, box.Max().x, box.Max().z, zone->simulation->Tick(), ws.denseChunks, ws.packedChunks,
                           zone->simulation->Chunks().UsedCount(), zone->simulation->Chunks().Capacity(), eventLog.modified.size(), ws.keptChunks, ws.recenters,
                           ws.pendingChunks, zoneSet.leashedTicks);
    }

    void Server::Impl::LeashPlayer(Peer& peer) {
        // The client's window (its feet's chunk +- half of it, one chunk of slack) and the flood margin stay inside the
        // server's window: past that the feet are held at the edge (a correction for the client; open-world.md [world-2a]).
        Player& pl = *peer.player;
        if (LeashSpares(peer)) return;
        const SyncBox box = ServerBox();
        const int32_t clientWindow = ClientWindowOf(peer);
        // [castle-8] The loose leash: a member's client window may stand past the event zone's fixed window (its chunks
        // there come from the edit store, or the client makes them); only the move box and one chunk stay inside.
        const int32_t inset = LooseLeash(peer) ? sim::kServerWindowMarginChunks + 3 : clientWindow / 2 + 1 + sim::kServerWindowMarginChunks + 1;
        const double chunk = static_cast<double>(voxel::kChunkSize) * static_cast<double>(zone->simulation->World().VoxelSize());
        const double x0 = (box.min.x + inset) * chunk, x1 = (box.Max().x - inset) * chunk;
        const double z0 = (box.min.z + inset) * chunk, z1 = (box.Max().z - inset) * chunk;
        glm::vec3 p = pl.state.position;
        if (x0 >= x1 || z0 >= z1) return;
        const glm::vec3 held(static_cast<float>(std::clamp<double>(p.x, x0, x1)), p.y, static_cast<float>(std::clamp<double>(p.z, z0, z1)));
        if (held == p) return;
        // The owner's playtest of 2026-12-05 ("some weak force pulls players to each other"): the leash held a member who
        // walked away from the others at its zone's edge (its group still fit the zone, so no plan split it), and its
        // client was corrected back toward them tick after tick. A member the leash would hold leaves its group: the
        // plan at the start of the next tick (StepZones; never inside the zones' steps, where a new zone would miss this
        // tick) gives it a zone of its own centred on its feet, which spares it. Meanwhile it is not held: one tick's
        // step past the leash stays inside the leash's slack chunk. Only a refused zone (the store budget) still holds
        // it, as a wall.
        if (Zoned() && peer.targetZone == 0 && Tick() >= peer.leashPlanAfter) {
            peer.leashHeld = true;
            zoneSet.leashPlanWanted = true;
            return;
        }
        pl.state.position = held;
        pl.state.velocity.x = 0.0f;
        pl.state.velocity.z = 0.0f;
        sim::RestorePlayer(zone->simulation->Physics(), pl.character, pl.state);
        ++zoneSet.leashedTicks;
        peer.leashWallTick = Tick();
    }

    bool Server::Impl::LeashSpares(const Peer& peer) const {
        // [world-2b] A player on its way to another sim zone whose window holds it is not held back.
        const Zone* to = peer.targetZone != 0 ? ZoneById(peer.targetZone) : nullptr;
        if (to == nullptr || !peer.player) return false;
        const glm::ivec3 c = voxel::VoxelToChunk(to->simulation->World().WorldToVoxel(glm::dvec3(peer.player->state.position)));
        return ZoneBox(*to).Contains(c);
    }

    uint32_t Server::Impl::Emit(const Event& event, const Audience* audience) {
        // [world-2b] Who gets it (open-world.md "Zones"): with zone_window a magic zone acts where it lies, so every
        // client and every sim zone gets it; any other event of a zone goes to that zone's clients.
        Audience to = audience != nullptr ? *audience : Audience{};
        if (audience == nullptr && Zoned()) {
            if (const ZoneStartEvent* start = std::get_if<ZoneStartEvent>(&event)) {
                for (const std::unique_ptr<Zone>& z : zoneSet.zones)
                    if (z.get() != zone) z->simulation->Zones().Insert(start->zone);
            } else if (const ZoneCancelEvent* cancel = std::get_if<ZoneCancelEvent>(&event)) {
                for (const std::unique_ptr<Zone>& z : zoneSet.zones)
                    if (z.get() != zone) z->simulation->Zones().Cancel(cancel->zoneId, cancel->endTick);
            } else {
                to = ZoneAudience();
            }
        }
        ByteWriter w;
        WriteEvent(w, event);
        const size_t bytes = w.Size();
        // Zone events and CastFx follow from a spell's integers, as its operations do: the cast queue's credit pays them.
        const bool entity = !std::holds_alternative<sim::WorldOp>(event) && !std::holds_alternative<ZoneStartEvent>(event) &&
                            !std::holds_alternative<ZoneCancelEvent>(event) && !std::holds_alternative<CastFx>(event);
        if (bytes > settings.eventBurstBytes) {
            ++stats.oversizeEvents;
            Log::Warn("Server: event {} is {} bytes, more than the {}-byte event burst (sent anyway)", eventLog.lastOpSeq + 1, bytes,
                      settings.eventBurstBytes);
        }
        if (eventLog.backlog.empty()) eventLog.backlogFirst = eventLog.lastOpSeq + 1;
        std::vector<uint8_t> encoded = w.Take();
        if (!encoded.empty() && encoded[0] < stats.eventBytesByKind.size()) {
            // Stage 8: bytes by event kind (the first byte of an event is its kind).
            stats.eventBytesByKind[encoded[0]] += bytes;
            ++stats.eventsByKind[encoded[0]];
            stats.maxEventBytesByKind[encoded[0]] = std::max<uint32_t>(stats.maxEventBytesByKind[encoded[0]], static_cast<uint32_t>(bytes));
        }
        eventLog.backlog.push_back({Tick(), MaskVoxels(event), std::move(encoded), to, {}});
        eventLog.backlogBytes += bytes;
        ++eventLog.lastOpSeq;
        ++stats.events;
        stats.eventBytes += bytes;
        if (entity) {
            stats.entityEventBytes += bytes;
            entityCredit -= static_cast<int64_t>(bytes);
        } else if (spreadEmitting) {
            stats.spreadBytes += bytes;   // [spread-S2] the fire's own byte credit paid it (SpreadDriver)
        } else {
            eventCredit -= static_cast<int64_t>(bytes);
        }
        return LastOpSeq();
    }

    uint32_t Server::Impl::EmitOp(const sim::WorldOp& op, const sim::OpResult& result) {
        // [world-2b] An operation goes to the clients whose window meets the chunks it changed; a Detach's body is its
        // zone's, so the other clients get it without its NetId (their copy is client rubble).
        Audience to;
        if (Zoned()) {
            to = ZoneAudience();
            to.kind = Audience::Kind::Window;
            const std::vector<glm::ivec3>& changed = result.report.changed;
            to.min = changed.empty() ? glm::ivec3(0) : changed.front();
            to.max = to.min;
            for (const glm::ivec3& c : changed) {
                to.min = glm::min(to.min, c);
                to.max = glm::max(to.max, c);
            }
            to.max += changed.empty() ? glm::ivec3(0) : glm::ivec3(1);
        }
        const uint32_t seq = Emit(op, &to);
        if (Zoned() && op.kind == sim::WorldOpKind::Detach && op.netId != 0) {
            sim::WorldOp rubble = op;
            rubble.netId = 0;
            ByteWriter w;
            WriteEvent(w, rubble);
            eventLog.backlog.back().otherBytes = w.Take();
        }
        if (Zoned()) MirrorChunks(result.report.changed);
        for (const glm::ivec3& c : result.report.changed) {
            eventLog.modified[c] = seq;
            eventLog.recentChanged.emplace_back(seq, c);
            if (RegenOn()) RegenTouch(c);   // [world-5] its cell is active
            if (!zone->hashCache.empty()) zone->hashStale.insert(c);
            // [castle-7] The compass hears each changed chunk (its box in world metres).
            if (castleEvent.compass) {
                const float side = static_cast<float>(voxel::kChunkSize) * zone->simulation->World().VoxelSize();
                const glm::vec3 lo = glm::vec3(c) * side;
                castleEvent.compass->OnOperation(lo, lo + glm::vec3(side), Tick(), castleEvent.opCaster);
            }
        }
        if (!fragileLights.empty() && !result.report.changed.empty()) {
            glm::ivec3 lo, hi;
            op.Bounds(lo, hi);
            PutOutLights(lo, hi);
        }
        constexpr size_t kRecentChanged = 64;
        if (eventLog.recentChanged.size() > kRecentChanged)
            eventLog.recentChanged.erase(eventLog.recentChanged.begin(), eventLog.recentChanged.begin() + static_cast<std::ptrdiff_t>(eventLog.recentChanged.size() - kRecentChanged));
        return seq;
    }

    std::vector<uint32_t> Server::Impl::SpawnLights(sim::Simulation& sim, const std::vector<sim::TemplateLight>& all, std::span<const uint32_t> fragile,
                                                    const Audience* to) {
        std::vector<uint32_t> ids;
        for (size_t i = 0; i < all.size(); ++i) {
            EntitySpawn spawn;
            spawn.netId = sim::AllocateNetId(sim);
            spawn.light = all[i];
            lights[spawn.netId] = all[i];
            ids.push_back(spawn.netId);
            if (std::find(fragile.begin(), fragile.end(), uint32_t(i)) != fragile.end()) fragileLights.insert(spawn.netId);
            if (to != nullptr) Emit(spawn, to);
            else Emit(spawn);
        }
        return ids;
    }

    void Server::Impl::PutOutLights(const glm::ivec3& lo, const glm::ivec3& hi) {
        // [castle-5] A blast or a spell near a fragile light puts it out (castle-siege.md "Other interactions": the tunnel
        // is dark when its torches are out); a joiner's baseline no longer holds it.
        const voxel::World& w = zone->simulation->World();
        const glm::dvec3 a = w.VoxelToWorld(lo), b = w.VoxelToWorld(hi);
        for (auto it = fragileLights.begin(); it != fragileLights.end();) {
            const auto light = lights.find(*it);
            if (light == lights.end()) {
                it = fragileLights.erase(it);
                continue;
            }
            const glm::dvec3 p = light->second.position;
            const glm::dvec3 nearest = glm::clamp(p, a, b);
            if (glm::distance(p, nearest) > static_cast<double>(sim::kLightPutOutMetres)) {
                ++it;
                continue;
            }
            Log::Info("Light: {} put out at ({:.1f}, {:.1f}, {:.1f}) at tick {}", *it, p.x, p.y, p.z, Tick());
            Audience all;   // to every client, as the light's spawn (a player outside the event zone sees the castle too)
            Emit(EntityDespawn{*it, scene::DespawnReason::Destroyed}, &all);
            outLights.push_back(light->second);
            lights.erase(light);
            ++stats.lightsPutOut;
            it = fragileLights.erase(it);
        }
    }

    void Server::Impl::RelightLights(sim::Simulation& sim, const Audience* to) {
        if (outLights.empty()) return;
        std::vector<uint32_t> all(outLights.size());
        for (size_t i = 0; i < all.size(); ++i) all[i] = uint32_t(i);
        const std::vector<sim::TemplateLight> out = std::move(outLights);
        outLights.clear();
        SpawnLights(sim, out, all, to);
        Log::Info("Light: {} lit again at tick {}", out.size(), Tick());
    }

    bool Server::Impl::CheckOp(const sim::OpResult& r, const sim::WorldOp* op) {
        if (r.Complete()) return true;
        if (r.report.refusedWhole && !Zoned()) {
            // A fixed window holds every op (sim::CastFitsRegion and the margins): a refusal there is a broken session.
            ++stats.incompleteOps;
            Fail("an operation met chunks that are not loaded in the server's fixed window");
            return false;
        }
        if (r.report.refusedWhole) {
            // A chunk it touches is not loaded in this sim zone (a moving zone's loading strip): the world refused it
            // whole (World::SetWholeEdits), so nothing changed here; it is not sent, and no client applies it either.
            ++stats.opsRefusedNotLoaded;
            if (stats.opsRefusedNotLoaded <= 20 || stats.opsRefusedNotLoaded % 100 == 0) {
                const glm::ivec3 c = r.report.skipped.empty() ? glm::ivec3(0) : r.report.skipped.front();
                const voxel::World& w = zone->simulation->World();
                const glm::ivec3 lo = w.WindowMinChunk(), hi = lo + w.WindowSize() - glm::ivec3(1);
                const bool inside = glm::all(glm::greaterThanEqual(c, lo)) && glm::all(glm::lessThanEqual(c, hi));
                const char* where = !inside ? "outside the window" : w.StateOf(c) == voxel::CellState::Loading ? "loading" : "not loaded";
                Log::Warn("Server: an operation{}{} in zone {} at tick {} touches {} chunk(s) that are not loaded, first ({}, {}, {}) {} "
                          "(window ({}, {}, {})..({}, {}, {})): refused whole, not sent ({} so far)",
                          op != nullptr ? " of kind " : "", op != nullptr ? std::to_string(static_cast<int>(op->kind)) : std::string{}, zone->id,
                          Tick(), r.report.skipped.size(), c.x, c.y, c.z, where, lo.x, lo.y, lo.z, hi.x, hi.y, hi.z,
                          stats.opsRefusedNotLoaded);
            }
            return false;
        }
        ++stats.incompleteOps;
        Fail("an operation met chunks that are not loaded or have no store slot in the server's own window");
        return false;
    }

    void Server::Impl::Fail(const char* why) {
        if (failed) return;
        Log::Error("Server: the session is broken: {}; ending it ({} client(s) disconnected)", why, JoinedCount());
        failed = true;
        for (auto& [id, p] : peerTable.peers) {
            stats.clientsDisconnected += p.joined ? 1u : 0u;
            DropPlayer(p);
            transport.Disconnect(id);
        }
        ClearPeers();
        zone->queue.clear();
        zone->despawned.clear();
    }

    void Server::Impl::Send(PeerId peer, Channel channel, const std::vector<uint8_t>& bytes) {
        transport.Send(peer, channel, bytes);
        stats.sentBytes += bytes.size();
        if (channel == Channel::Events)
            if (const auto it = peerTable.peers.find(peer); it != peerTable.peers.end()) it->second.eventBytesSince += bytes.size();
    }

    int Server::Impl::Reaches(const LoggedEvent& e, const Peer& p) const {
        switch (e.audience.kind) {
            case Audience::Kind::All: return 1;
            case Audience::Kind::Slots: return e.audience.slots.test(p.slot) ? 1 : 0;
            case Audience::Kind::Window: {
                if (!p.hasWindow) return 0;
                const glm::ivec3 lo = glm::max(e.audience.min, p.window.min), hi = glm::min(e.audience.max, p.window.Max());
                if (lo.x >= hi.x || lo.y >= hi.y || lo.z >= hi.z) return 0;
                return e.otherBytes.empty() || e.audience.slots.test(p.slot) ? 1 : 2;
            }
        }
        return 1;
    }

    uint32_t Server::Impl::SendBatch(PeerId peer, uint32_t from, uint32_t to) {
        const uint32_t seq = from + 1;
        const auto at = [this](uint32_t opSeq) -> const LoggedEvent& { return eventLog.backlog[opSeq - eventLog.backlogFirst]; };
        const Peer& p = peerTable.peers.at(peer);
        const uint32_t tick = at(seq).tick;
        std::vector<uint8_t> bytes;
        uint64_t maskVoxels = 0;
        uint32_t count = 0;
        uint32_t skipped = 0;         // a run of events for other clients, sent as one SkipEvent
        const auto flushSkip = [&] {
            if (skipped == 0) return;
            ByteWriter w;
            WriteEvent(w, SkipEvent{static_cast<uint16_t>(skipped)});
            bytes.insert(bytes.end(), w.Data().begin(), w.Data().end());
            ++count;
            stats.skippedEvents += skipped;
            skipped = 0;
        };
        uint32_t s = seq;
        while (s <= to && at(s).tick == tick && count + (skipped > 0 ? 1u : 0u) < kMaxBatchEvents) {
            const LoggedEvent& e = at(s);
            const int reach = Reaches(e, p);
            const std::vector<uint8_t>& eventBytes = reach == 2 ? e.otherBytes : e.bytes;
            if (reach == 0) {
                ++skipped;
                ++s;
                if (skipped == 0xFFFFu) flushSkip();
                continue;
            }
            if (count + (skipped > 0 ? 1u : 0u) > 0 &&
                (bytes.size() + eventBytes.size() > settings.maxBatchBytes || maskVoxels + e.maskVoxels > kMaxMaskVoxels))
                break;
            flushSkip();
            bytes.insert(bytes.end(), eventBytes.begin(), eventBytes.end());
            maskVoxels += e.maskVoxels;
            ++count;
            ++s;
        }
        flushSkip();
        Send(peer, Channel::Events, EncodeBatch(seq, tick, count, bytes));
        return s - 1;
    }

    void Server::Impl::Pump(PeerId id, Peer& p) {
        const uint32_t last = LastOpSeq();
        const size_t limit = settings.maxEventBytesInFlight;
        while (p.sentUpTo < last) {
            if (limit > 0 && transport.ReliableBytesInFlight(id) >= limit) {
                ++stats.sendsHeld;
                break;
            }
            p.sentUpTo = SendBatch(id, p.sentUpTo, last);
        }
        stats.maxBacklogEvents = std::max(stats.maxBacklogEvents, last - p.sentUpTo);
    }

    void Server::Impl::Receive() {
        TransportEvent e;
        std::vector<PeerId> broken;
        while (transport.Poll(e)) {
            switch (e.type) {
                case TransportEvent::Type::Connected: {
                    Peer peer;
                    peer.id = e.peer;
                    peer.connectTick = Tick();
                    if (const auto old = peerTable.peers.find(e.peer); old != peerTable.peers.end()) Unindex(old->second);
                    peerTable.peers[e.peer] = std::move(peer);
                    break;
                }
                case TransportEvent::Type::Disconnected:
                    if (const auto it = peerTable.peers.find(e.peer); it != peerTable.peers.end()) {
                        if (it->second.joined) {
                            ++stats.clientsDisconnected;
                            Log::Info("Server: client {} left (slot {})", e.peer, it->second.slot);
                            tickEvents |= kTickLeave;
                            if (onClientLeft) onClientLeft(it->second.slot);
                        }
                        DropPlayer(it->second);
                        ErasePeer(it);
                    }
                    break;
                case TransportEvent::Type::Received: {
                    const auto it = peerTable.peers.find(e.peer);
                    if (it == peerTable.peers.end() || it->second.closing) break;
                    // [world-2b] A peer's messages are handled in its sim zone; a join in the spawn's.
                    ZoneScope scope(*this, it->second.joined ? ZoneOf(it->second) : SpawnZone());
                    if (!it->second.joined && e.channel == Channel::Events) {
                        if (PeekType(e.data) == MessageType::Hello) OnHello(e.peer, it->second, e.data);
                        else Refuse(e.peer, it->second, RefuseReason::Malformed);
                    } else if (it->second.joined && e.channel == Channel::State) {
                        // Unreliable: anything that is not a valid InputBatch is counted and ignored.
                        OnInputs(it->second, e.data);
                    } else if (it->second.joined && e.channel == Channel::Events) {
                        // Chunk sync (stage 7a). A broken reliable stream ends the peer's session.
                        const std::optional<MessageType> type = PeekType(e.data);
                        bool ok = false;
                        if (type == MessageType::WindowUpdate) ok = OnWindowUpdate(e.peer, it->second, e.data);
                        else if (type == MessageType::ChunkRequest) ok = OnChunkRequest(it->second, e.data);
                        else if (type == MessageType::ModelRequest) ok = OnModelRequest(it->second, e.data);
                        else if (type == MessageType::EntityListRequest) ok = OnEntityListRequest(it->second, e.data);

                        else if (type == MessageType::SpellGesture) ok = OnSpellGesture(it->second, e.data);
                        else if (type == MessageType::PartyInvite) ok = OnPartyInvite(it->second, e.data);
                        else if (type == MessageType::PartyAnswer) ok = OnPartyAnswer(it->second, e.data);
                        else if (type == MessageType::SpawnChoice) ok = OnSpawnChoice(it->second, e.data);
                        if (!ok) {
                            ++stats.malformedRequests;
                            Log::Warn("Server: client {} sent a malformed or out-of-order sync message: disconnected", e.peer);
                            broken.push_back(e.peer);
                        }
                    }
                    break;
                }
            }
        }
        for (const PeerId id : broken) DropPeer(id);
        // A refused peer is disconnected once its refusal has left (ENet's disconnect_later), or
        // after a grace period; a peer that never says Hello, after the Hello timeout.
        std::vector<PeerId> close;
        const uint32_t now = Tick();
        for (const auto& [id, p] : peerTable.peers) {
            const bool refusedGone = p.closing && transport.ReliableBytesInFlight(id) == 0;
            const bool refusedStuck = p.closing && now - p.closingTick >= settings.closeGraceTicks;
            const bool silent = !p.joined && !p.closing && now - p.connectTick >= settings.helloTimeoutTicks;
            if (!refusedGone && (refusedStuck || silent)) {
                ++stats.peersTimedOut;
                Log::Info("Server: disconnected peer {}: {}", id, silent ? "no Hello in time" : "its refusal was never taken");
            }
            if (refusedGone || refusedStuck || silent) close.push_back(id);
        }
        for (const PeerId id : close) {
            transport.Disconnect(id);
            const auto it = peerTable.peers.find(id);
            if (it == peerTable.peers.end()) continue;
            DropPlayer(it->second);
            ErasePeer(it);
        }
    }

    void Server::Impl::ReceiveFailed() {
        TransportEvent e;
        while (transport.Poll(e))
            if (e.type == TransportEvent::Type::Connected) transport.Disconnect(e.peer);
    }

    void Server::Impl::DropPeer(PeerId id) {
        const auto it = peerTable.peers.find(id);
        if (it == peerTable.peers.end()) return;
        if (it->second.joined) {
            ++stats.clientsDisconnected;
            Log::Info("Server: client {} left (slot {})", id, it->second.slot);
            if (onClientLeft) onClientLeft(it->second.slot);
        }
        transport.Disconnect(id);
        DropPlayer(it->second);
        ErasePeer(it);
    }

    void Server::Impl::Flush() {
        encodeTickSeconds = 0.0;
        std::vector<PeerId> slow;
        for (auto& [id, p] : peerTable.peers) {
            if (!p.joined) continue;
            if (transport.ReliableBytesInFlight(id) > settings.maxPeerBacklogBytes) {
                slow.push_back(id);
                continue;
            }
            Pump(id, p);
            ZoneScope scope(*this, ZoneOf(p));
            if (!failed) SendChecks(id, p);
            PumpBulk(id, p);
        }
        for (const PeerId id : slow) {
            ++stats.peersTooSlow;
            Log::Warn("Server: client {} takes nothing: over {:.1f} MiB in flight to it, disconnected", id,
                      static_cast<double>(settings.maxPeerBacklogBytes) / 1048576.0);
            DropPeer(id);
        }
        stats.maxEncodeSecondsPerTick = std::max(stats.maxEncodeSecondsPerTick, encodeTickSeconds);
        TrimBacklog();
    }

    void Server::Impl::TrimBacklog() {
        uint32_t keepAfter = eventLog.lastOpSeq;
        for (const auto& [id, p] : peerTable.peers)
            if (p.joined) keepAfter = std::min(keepAfter, p.sentUpTo);
        while (!eventLog.backlog.empty() && eventLog.backlogFirst <= keepAfter) {
            eventLog.backlogBytes -= eventLog.backlog.front().bytes.size();
            eventLog.backlog.pop_front();
            ++eventLog.backlogFirst;
        }
    }

    void Server::Impl::CheckStore() {
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            const voxel::WorldStats s = z->simulation->World().Stats();
            if (s.storeFullLoads > 0 || s.storeFullDecodes > 0) return Fail("the chunk store is full");
        }
    }

    Server::Server(ServerSettings settings, ITransport& transport) : m_Impl(std::make_unique<Impl>(std::move(settings), transport)) {}
    Server::~Server() = default;

    bool Server::Start() {
        Impl& s = *m_Impl;
        if (s.started) return true;
        voxel::MaterialLibrary scratch;
        const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
        s.region.terrain.materials = ids;
        std::string why;
        if (!sim::IsValid(s.region, &why)) {
            Log::Error("Server: invalid region: {}", why);
            return false;
        }
        // The region's world first, then ServerConfig: its metre thresholds (the replicated piece
        // size) are taken in voxels of the session's size (review of stage 6: they were the default
        // size's, 262 voxels in a 0.1 m session instead of 512).
        sim::SimulationConfig config = s.settings.simulation;
        voxel::WorldConfig world = config.world;
        world.packHidden = s.settings.session.packHidden;
        config.world = sim::RegionWorldConfig(s.region, world);
        if (s.MovingWindow()) {
            // [world-2a] open-world.md "The world mode": a window of W x W chunks that follows the players; edits that
            // leave it wait in the world's edit store and come back with it.
            const auto w = static_cast<int32_t>(s.settings.session.serverWindowChunks);
            config.world.windowSize = glm::ivec3(w, config.world.windowSize.y, w);
            config.world.keepUnloadedEdits = true;
            config.world.recenterSlackChunks = 2;
        }
        if (s.Zoned()) {
            // [world-2b] open-world.md "Zones": every sim zone keeps its edits in one store, written at every change.
            s.zoneSet.editStore = std::make_shared<voxel::RegionStore>(std::filesystem::path(), config.world.voxelSize);
            config.world.editStore = s.zoneSet.editStore;
            // A lone zone's window holds the feet 3 chunks either side of its middle: it moves after 1 chunk, before the
            // leash would hold a walker at the border of the next.
            config.world.recenterSlackChunks = kZoneFollowSlackChunks;
        }
        config = sim::ServerConfig(config);
        config.chunkCapacity = s.settings.session.chunkCapacity != 0 ? s.settings.session.chunkCapacity : sim::RegionChunkCapacity(s.region);
        s.zoneSet.zoneConfig = config;
        s.zoneSet.generator = sim::MakeRegionGenerator(s.region, ids);
        s.playArea = sim::PlayAreaOf(s.region, s.settings.player);
        s.aimRules = sim::SessionAimRules(s.settings.player, s.region);
        s.aimRules.insideWindow = s.MovingWindow();   // [world-2a]
        s.zone = s.MakeZone(s.MovingWindow() ? static_cast<int32_t>(s.settings.session.serverWindowChunks) : 0);
        if (!s.zone) {
            Log::Error("Server: the simulation could not be started");
            return false;
        }
        s.zoneSet.spawnZoneId = s.zone->id;
        const std::shared_ptr<voxel::IWorldGenerator>& generator = s.zoneSet.generator;
        s.buildHash = BuildHash(s.zone->simulation->Materials());
        s.entityCredit = static_cast<int64_t>(s.settings.entityEventBurstBytes);

        const auto start = std::chrono::steady_clock::now();
        voxel::World& w = s.zone->simulation->World();
        w.LoadBlocking(s.MovingWindow() ? s.WindowFocus() : sim::RegionWindowFocus(s.region));
        s.stats.preloadSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        const glm::ivec3 expect = sim::RegionWindowMinChunk(s.region);
        if (!s.MovingWindow() && !sim::WindowIsRegions(w, s.region)) {
            Log::Error("Server: the window landed at ({}, {}, {}), not at the region's ({}, {}, {})", w.WindowMinChunk().x,
                       w.WindowMinChunk().y, w.WindowMinChunk().z, expect.x, sim::RegionRows(s.region).x, expect.z);
            return false;
        }
        s.started = true;
        s.StartMagic();
        s.StartGoblins();   // [chr-3] a land region's dungeon
        s.StartGang();      // [foe-3] the session key `gang`'s camp
        s.StartBoss();      // the session key `boss`: the dragon of the summit tower
        if (s.Zoned()) s.StartCastleWorld();   // [castle-8] castle_event: Hollowkeep's event on this world server

        // The template: operations 1..k, lights as EntitySpawn, objects as server bodies.
        s.tmpl = sim::BuildRegionTemplate(*s.zone->simulation, s.region);
        if (!s.tmpl.sited) {
            Log::Error("Server: the template found no site for itself inside the play bounds (a playground needs level ground above "
                       "the sea within about 30 m of the origin; hollowkeep needs the castle's site on the map and its keep and gate "
                       "inside the play bounds)");
            return false;
        }
        if (s.settings.session.fight.mode == sim::GameMode::Siege) {
            if (!s.tmpl.hasSanctum) {
                Log::Error("Server: mode siege needs the hollowkeep template's sanctum");
                return false;
            }
            // A spawn area (6 m round a team spawn, sim::SpawnAreasOf) refuses the enemy's spells: none may cover the sanctum.
            const float vs = w.VoxelSize();
            for (size_t t = 0; t < 2; ++t) {
                const glm::vec2 p = s.settings.session.fight.teamSpawns[t];
                const glm::vec2 lo = glm::vec2(s.tmpl.sanctumMin.x, s.tmpl.sanctumMin.z) * vs - glm::vec2(6.0f);
                const glm::vec2 hi = glm::vec2(s.tmpl.sanctumMax.x, s.tmpl.sanctumMax.z) * vs + glm::vec2(6.0f);
                if (p.x > lo.x && p.y > lo.y && p.x < hi.x && p.y < hi.y) {
                    Log::Error("Server: team_spawn_{} at ({:.1f}, {:.1f}) is within 6 m of the sanctum", t + 1, p.x, p.y);
                    return false;
                }
            }
        }
        if (s.region.templateId == sim::RegionTemplateId::Hollowkeep) {
            const float vs = w.VoxelSize();
            const glm::vec3 lo = glm::vec3(s.tmpl.sanctumMin) * vs, hi = glm::vec3(s.tmpl.sanctumMax) * vs;
            const glm::vec3 gate = s.tmpl.mechanisms.empty() ? glm::vec3(0.0f) : glm::vec3(s.tmpl.mechanisms.front().spawnVoxel) * vs;
            Log::Info("Hollowkeep: keep at ({:.1f}, {:.1f}, {:.1f}) m, sanctum ({:.1f}, {:.1f}, {:.1f})..({:.1f}, {:.1f}, {:.1f}) m, "
                      "portcullis at ({:.1f}, {:.1f}, {:.1f}) m, the road past the bridge at ({:.1f}, {:.1f}, {:.1f}) m, {} props, {} lights, "
                      "{} mechanisms",
                      glm::vec3(s.tmpl.anchor).x * vs, glm::vec3(s.tmpl.anchor).y * vs, glm::vec3(s.tmpl.anchor).z * vs, lo.x, lo.y, lo.z,
                      hi.x, hi.y, hi.z, gate.x, gate.y, gate.z, s.tmpl.spawn.x, s.tmpl.spawn.y, s.tmpl.spawn.z, s.tmpl.objects.size(),
                      s.tmpl.lights.size(), s.tmpl.mechanisms.size());
        }
        for (const sim::WorldOp& op : s.tmpl.ops) ApplyOp(op);
        s.stats.templateOps = static_cast<uint32_t>(s.tmpl.ops.size());
        if (s.failed) return false;
        // [wp-7] Felling: each team's tower, stream operations after the template's (team 1's, then team 2's).
        s.BuildFellingTowers();
        if (s.failed) return false;
        if (s.settings.session.fight.Active())
            Log::Info("Fight: mode {}, score limit {}, round {} s, respawn {} ticks, {} charges every {} ticks, {} players to start",
                      sim::ToString(s.settings.session.fight.mode), s.settings.session.fight.scoreLimit, s.settings.session.fight.roundTicks / 60,
                      s.settings.session.fight.respawnTicks, s.settings.session.fight.maxCharges, s.settings.session.fight.chargeTicks,
                      s.settings.session.fight.minPlayers);
        s.SpawnLights(*s.zone->simulation, s.tmpl.lights, s.tmpl.fragileLights, nullptr);
        // The template's objects (the crates) are replicated server bodies (stage 6).
        for (const scene::Entity entity : sim::CreateTemplateObjects(*s.zone->simulation, s.tmpl))
            if (entity != scene::kNoEntity) s.EmitObjectSpawn(sim::Replicate(*s.zone->simulation, entity, false), entity);
        // [mech-1] The mechanism yard (session key `mechanisms`).
        s.BuildYard();
        if (s.failed) return false;
        s.StartVillage();   // the village zone and its gate doors (a land world server with sim zones)
        s.StartDoors();     // the building doors of the land structures (a land world server with sim zones), and its quests
        s.LoadQuests();
        s.probes = ProbeChunks(s.region, *generator);
        // Stage 8: the spawn's colliders, built once now and kept (ColliderFocus): a join never cooks them.
        {
            const auto cookStart = std::chrono::steady_clock::now();
            const uint64_t builtBefore = s.zone->simulation->Terrain().Stats().built;
            s.zone->simulation->Terrain().Update(s.ColliderFocus(), s.zone->simulation->Config().colliderRadius);
            s.zone->simulation->Terrain().Flush();
            s.stats.spawnColliders = static_cast<uint32_t>(s.zone->simulation->Terrain().Stats().built - builtBefore);
            s.stats.spawnColliderSeconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - cookStart).count();
        }
        s.CheckStore();
        const voxel::WorldStats ws = w.Stats();
        Log::Info("Server: region of {} x {} chunks (+{} margin), {} rows at {} m, loaded in {:.2f} s: {} dense / {} packed chunks "
                  "({:.1f} MiB RLE), {} template operations, {} lights, {} objects",
                  s.region.playMaxChunk.x - s.region.playMinChunk.x, s.region.playMaxChunk.y - s.region.playMinChunk.y,
                  sim::kServerWindowMarginChunks, w.WindowSize().y, w.VoxelSize(), s.stats.preloadSeconds, ws.denseChunks, ws.packedChunks,
                  static_cast<double>(ws.packedBytes) / (1024.0 * 1024.0), s.tmpl.ops.size(), s.tmpl.lights.size(), s.tmpl.objects.size());
        return !s.failed;
    }

    void Server::Tick() {
        Impl& s = *m_Impl;
        if (!s.started) return;
        if (s.failed) return s.ReceiveFailed();
        // [wp-7] A session whose round ended with end_session is over: nobody joins it again, nothing runs.
        if (s.fight.sessionOver && s.settings.session.fight.endSession) return s.ReceiveFailed();
        const auto start = std::chrono::steady_clock::now();
        // Wall clock per phase of this tick (ServerStats::kTickPhaseNames; design/cleanup.md P0). Logged only.
        std::array<double, ServerStats::kTickPhases> phase{};
        auto mark = start;
        const auto lap = [&](size_t i) {
            const auto now = std::chrono::steady_clock::now();
            phase[i] += std::chrono::duration<double>(now - mark).count();
            mark = now;
        };
        s.tickEvents = 0;
        s.tickFlushCooks = 0;
        s.Receive();
        lap(0);
        if (s.Zoned() && !s.failed) s.StepZones();   // [world-2b] the grouping, the moves, the ends
        if (!s.failed) s.StepDoors();                 // the building doors near each zone's players
        if (!s.failed) s.StepPuzzleSites();           // [pz-2] the puzzle sites near each zone's players
        if (!s.failed) s.StepTraps();                 // [trap-1] the blades' zones ahead and this tick's strikes
        // [world-2b] Every sim zone in turn, on one clock (a session without zone_window has one).
        std::vector<Zone*> order;
        for (const std::unique_ptr<Zone>& z : s.zoneSet.zones) order.push_back(z.get());
        if (s.MovingWindow() && s.Tick() % 600 == 0) Log::Info("{}", s.WorldLine());
        if (s.buildingDoors && s.Tick() > 0 && s.Tick() % 600 == 0) Log::Info("{}", s.DoorLine());
        if (s.buildingDoors && s.Tick() > 0 && s.Tick() % 600 == 0) Log::Info("{}", s.TrapLine());
        lap(1);
        for (Zone* z : order) {
            Impl::ZoneScope scope(s, *z);
            if (s.Zoned()) {
                z->simulation->UpdateStreaming(s.ZoneFocus(*z), s.ZoneColliderFocus(*z));
            } else {
                const std::vector<glm::dvec3> focus = s.ColliderFocus();
                if (s.MovingWindow()) z->simulation->UpdateStreaming(s.WindowFocus(), focus);   // [world-2a]
                else z->simulation->UpdateStreaming(focus);
            }
            lap(2);
            // Fight order per tick (fight.md "Rules"; ServerImpl.cppm): StepPlayers, the casts, StepFight, snapshots.
            s.StepPlayers();
            lap(3);
            if (z == order.front()) s.RefillCredits();
            s.RunCasts();
            s.RunScheduledSpells();
            s.RunSpread();
            s.StepPuzzles();   // [pz-2] after the spells and the fire of this tick
            lap(4);
        }
        {
            Impl::ZoneScope scope(s, s.SpawnZone());
            s.StepFight();
        }
        s.StepGoblins();   // [chr-3] after the fight: they see this tick's players (in the sim zone that holds the dungeon)
        s.StepGang();      // [foe-3] the gang, in the sim zone that holds its camp
        s.StepBoss();
        s.StepQuests();    // [pz-3] after the fight: the dead make no progress
        s.SendGoblins();   // every 6th tick, the goblins and the gang near each client
        lap(5);
        const uint32_t tick = s.Tick();
        s.steppedTick = tick;
        for (Zone* z : order) {
            Impl::ZoneScope scope(s, *z);
            // [mech-1] Held bodies are dragged toward their holders, then the mechanisms' motion of this physics step
            // (crushed bodies are despawned by DrainDespawns below).
            s.StepHolds();
            s.StepTethers();        // [mech-5] the rope tool's tethers reel and pull
            s.StepRopeCuts(tick);   // [mech-2] lost anchors and loads, before the mechanisms' step
            s.StepWinches(tick);    // [mech-3] the crews of the winches
            if (s.HasMechanisms(*z)) {
                const sim::MechanismStepResult moved = sim::StepMechanisms(*z->simulation, tick, true);
                s.stats.mechanismCrushed += moved.crushed;
                s.EmitMechanismChanges(moved.changes);
            }
            s.CrushPlayers(tick);   // [mech-5] landing gates and falling loads
            lap(6);
            z->simulation->StepPhysics();
            lap(7);
            z->simulation->UpdateLifetimes(z->simulation->FixedTimeStep());
            // What fell out of the world is despawned; what came to rest is announced (stage 6).
            s.DrainDespawns();
            if (!s.failed) s.TrackBodies(tick);
            lap(8);
        }
        s.Flush();
        lap(9);
        if (tick % 2 == 0 && !s.failed) s.SendSnapshots(tick);
        if (s.fight.endNow) {
            // [wp-7] One round per session (fight.md "Decision"): the last RoundUpdate went with this Flush; every
            // peer is disconnected and nobody joins this session again.
            s.fight.endNow = false;
            std::vector<PeerId> ids;
            for (const auto& [id, p] : s.peerTable.peers) ids.push_back(id);
            for (const PeerId id : ids) s.DropPeer(id);
        }
        lap(10);
        // World::Stats walks every cell (about 0.3 ms for a 250 m region): twice a second is enough,
        // an edit that found no slot is caught at once by CheckOp.
        if (tick % 30 == 0) s.CheckStore();
        for (Zone* z : order) {
            Impl::ZoneScope scope(s, *z);
            s.RefreshHashes(32);
        }
        s.SwitchZone(&s.SpawnZone());   // what the public calls see between ticks
        lap(11);
        const double seconds = std::chrono::duration<double>(mark - start).count();
        const bool slow = seconds > 1.0 / 60.0;
        for (size_t i = 0; i < ServerStats::kTickPhases; ++i) {
            s.stats.phaseSeconds[i] += phase[i];
            if (slow) s.stats.phaseSlowSeconds[i] += phase[i];
            s.stats.phaseMaxSeconds[i] = std::max(s.stats.phaseMaxSeconds[i], phase[i]);
        }
        if (slow && s.stats.slowTicksLogged < 20) {
            ++s.stats.slowTicksLogged;
            std::string parts;
            for (size_t i = 0; i < ServerStats::kTickPhases; ++i) {
                if (phase[i] < 0.0001) continue;
                parts += std::format("{}{} {:.2f}", parts.empty() ? "" : ", ", ServerStats::kTickPhaseNames[i], phase[i] * 1000.0);
            }
            Log::Info("Ticks: slow tick {} took {:.2f} ms ({} zone(s)): {} ms", s.Tick() - 1, seconds * 1000.0, order.size(), parts);
        }
        s.stats.tickSeconds += seconds;
        s.stats.maxTickSeconds = std::max(s.stats.maxTickSeconds, seconds);
        ++s.stats.ticksTimed;
        s.stats.ticksOverBudget += seconds > 1.0 / 60.0 ? 1u : 0u;
        ++s.stats.tickHistogram[std::min<size_t>(static_cast<size_t>(seconds / 0.00025), s.stats.tickHistogram.size() - 1)];
        // Stage 8: join and leave ticks apart (the owner's 126 ms join and 207 ms leave passes).
        s.stats.flushBoxCooks += s.tickFlushCooks;
        if (s.tickEvents != 0) {
            const uint32_t t = s.Tick() - 1;
            if (s.tickEvents & kTickHello) {
                ++s.stats.helloTicks;
                s.stats.maxHelloTickSeconds = std::max(s.stats.maxHelloTickSeconds, seconds);
                s.stats.maxHelloTickCooks = std::max(s.stats.maxHelloTickCooks, s.tickFlushCooks);
            }
            if (s.tickEvents & kTickFirstWindow) {
                ++s.stats.firstWindowTicks;
                s.stats.maxFirstWindowTickSeconds = std::max(s.stats.maxFirstWindowTickSeconds, seconds);
            }
            if (s.tickEvents & kTickLeave) {
                ++s.stats.leaveTicks;
                s.stats.maxLeaveTickSeconds = std::max(s.stats.maxLeaveTickSeconds, seconds);
            }
            Log::Info("Ticks: tick {} ({}{}{}) took {:.2f} ms, {} collider(s) cooked on this thread", t,
                      (s.tickEvents & kTickHello) ? "a join" : "", (s.tickEvents & kTickFirstWindow) ? ((s.tickEvents & kTickHello) ? ", a first window" : "a first window") : "",
                      (s.tickEvents & kTickLeave) ? ((s.tickEvents & (kTickHello | kTickFirstWindow)) ? ", a leave" : "a leave") : "", seconds * 1000.0,
                      s.tickFlushCooks);
        }
    }

    uint32_t Server::Advance(double seconds, uint32_t maxTicks, uint32_t maxBacklogTicks) {
        Impl& s = *m_Impl;
        if (!s.started) return 0;
        const double dt = static_cast<double>(s.zone->simulation->FixedTimeStep());
        s.accumulator += seconds;
        uint32_t ran = 0;
        while (s.accumulator >= dt && ran < maxTicks) {
            Tick();
            s.accumulator -= dt;
            ++ran;
        }
        s.accumulator = std::min(s.accumulator, static_cast<double>(maxBacklogTicks) * dt);
        return ran;
    }

    uint32_t Server::ApplyOp(const sim::WorldOp& op) {
        Impl& s = *m_Impl;
        if (!s.started || s.failed) return 0;
        // [world-2b] In the sim zone whose window holds it (the spawn's when none does).
        glm::ivec3 lo(0), hi(0);
        Zone& target = s.Zoned() && sim::OpChunkRange(op, lo, hi) ? s.ZoneHolding(SyncBox{lo, hi - lo + glm::ivec3(1)}) : *s.zone;
        Impl::ZoneScope scope(s, target);
        const sim::OpResult r = sim::ApplyOp(s.zone->simulation->World(), op);
        if (!s.CheckOp(r)) return 0;
        return s.EmitOp(op, r);
    }

    bool Server::QueueCast(const voxel::SphereQ& sphere, uint16_t power) {
        Impl& s = *m_Impl;
        if (!s.started || s.failed) return false;
        return s.Queue(sphere, power, 0);
    }

    bool Server::QueueCast(const sim::BlastDesc& desc) {
        Impl& s = *m_Impl;
        if (!s.started) return false;
        const double vs = static_cast<double>(s.zone->simulation->World().VoxelSize());
        return QueueCast(voxel::QuantizeSphere(desc.center / vs, static_cast<double>(desc.radius) / vs), voxel::QuantizePower(desc.power));
    }

    size_t Server::QueuedCasts() const { return m_Impl->zone->queue.size(); }

    uint32_t Server::SpawnCrate(const glm::dvec3& origin) {
        Impl& s = *m_Impl;
        if (!s.started || s.failed) return 0;
        return s.SpawnCrateAt(origin, nullptr);
    }

    uint32_t Server::SpawnObject(std::shared_ptr<voxel::VoxelModel> model, const glm::dvec3& origin) {
        Impl& s = *m_Impl;
        if (!s.started || s.failed || !model || model->SolidCount() == 0) return 0;
        return s.SpawnObjectAt(model, origin, nullptr);
    }

    uint32_t Server::ClearBodies(const glm::dvec3& min, const glm::dvec3& max) {
        Impl& s = *m_Impl;
        if (!s.started || s.failed) return 0;
        std::vector<scene::Entity> found;
        s.zone->simulation->Scene().QueryBodies(math::AABB(glm::vec3(min), glm::vec3(max)), found);
        uint32_t n = 0;
        for (const scene::Entity e : found) {
            if (!s.zone->simulation->Scene().TryGet<scene::NetId>(e)) continue;
            sim::Despawn(*s.zone->simulation, e, scene::DespawnReason::Destroyed);
            ++n;
        }
        s.DrainDespawns();
        return n;
    }

    std::vector<EntityInfo> Server::Entities() const { return m_Impl->EntitiesIn(*m_Impl->zone); }

    std::vector<EntityInfo> Server::Entities(uint8_t slot) const {
        const Impl& s = *m_Impl;
        if (const Peer* p = s.PlayerPeer(slot)) return s.EntitiesIn(s.ZoneOf(*p));
        return s.EntitiesIn(s.SpawnZone());
    }

    // [castle-8] The event zone is not a world zone: it is not counted here (Server::EventZoneId names it).
    size_t Server::ZoneCount() const { return m_Impl->zoneSet.zones.size() - (m_Impl->EventZone() != nullptr ? 1u : 0u); }
    uint32_t Server::ZoneMoves() const { return m_Impl->zoneSet.zoneStats.moves; }

    voxel::WorldHashResult Server::StoredHash(const SyncBox& box) const {
        // The voxels of `box` as a sim zone that loads it now gets them: the edit store's chunk, else the generator's.
        const Impl& s = *m_Impl;
        voxel::WorldHashResult out;
        static thread_local voxel::Chunk chunk;
        for (int z = box.min.z; z < box.Max().z; ++z)
            for (int y = box.min.y; y < box.Max().y; ++y)
                for (int x = box.min.x; x < box.Max().x; ++x) {
                    const glm::ivec3 c(x, y, z);
                    voxel::ChunkKind kind = voxel::ChunkKind::Empty;
                    uint8_t id = 0;
                    chunk.Clear();
                    const std::optional<std::vector<uint8_t>> bytes = s.zoneSet.editStore ? s.zoneSet.editStore->Load(c) : std::nullopt;
                    if (bytes) {
                        if (!voxel::DecodeChunk(*bytes, kind, id, chunk)) {
                            ++out.notLoaded;
                            continue;
                        }
                    } else {
                        const voxel::ChunkContent content = s.zoneSet.generator->Generate(c, chunk);
                        kind = content.kind;
                        id = content.uniformId;
                        if (kind == voxel::ChunkKind::Dense) chunk.RebuildOccupancy();
                    }
                    const uint64_t hash = voxel::ChunkHash(kind, id, kind == voxel::ChunkKind::Dense ? &chunk : nullptr);
                    if (hash == voxel::kAirChunkHash) continue;
                    out.hash += voxel::WorldHashTerm(c, hash);
                    ++out.solidChunks;
                }
        return out;
    }

    ZoneCopies Server::CompareZoneCopies() const {
        // Every edited chunk: each sim zone that holds it, and the edit store, hold the same voxels.
        const Impl& s = *m_Impl;
        ZoneCopies out;
        for (const auto& [c, seq] : s.eventLog.modified) {
            ++out.chunks;
            bool any = false;
            uint64_t first = 0;
            bool differs = false;
            const auto take = [&](uint64_t h) {
                ++out.copies;
                if (!any) first = h;
                differs = differs || (any && h != first);
                any = true;
            };
            for (const std::unique_ptr<Zone>& z : s.zoneSet.zones) {
                uint64_t h = 0;
                if (voxel::ChunkHashAt(z->simulation->World(), c, h)) take(h);
            }
            if (s.zoneSet.editStore) {
                if (const std::optional<std::vector<uint8_t>> bytes = s.zoneSet.editStore->Load(c)) {
                    static thread_local voxel::Chunk chunk;
                    voxel::ChunkKind kind = voxel::ChunkKind::Empty;
                    uint8_t id = 0;
                    if (voxel::DecodeChunk(*bytes, kind, id, chunk))
                        take(voxel::ChunkHash(kind, id, kind == voxel::ChunkKind::Dense ? &chunk : nullptr));
                }
            }
            out.differ += differs ? 1u : 0u;
        }
        return out;
    }

    uint32_t Server::ZoneOfSlot(uint8_t slot) const {
        const Peer* p = m_Impl->PlayerPeer(slot);
        return p != nullptr ? p->zoneId : 0u;
    }

    sim::Simulation& Server::SimulationOf(uint8_t slot) {
        Impl& s = *m_Impl;
        if (const Peer* p = s.PlayerPeer(slot)) return *s.ZoneOf(*p).simulation;
        return *s.SpawnZone().simulation;
    }

    std::vector<EntityInfo> Server::Impl::EntitiesIn(const Zone& z) const {
        std::vector<EntityInfo> out;
        if (!z.simulation) return out;
        const physics::PhysicsWorld& physics = const_cast<sim::Simulation&>(*z.simulation).Physics();
        const entt::registry& registry = z.simulation->Scene().Registry();
        for (const auto [entity, id, voxels, body] : registry.view<const scene::NetId, const scene::VoxelBody, const scene::RigidBody>().each()) {
            if (!voxels.model) continue;
            const physics::BodyState state = physics.GetState(body.body);
            EntityInfo e;
            e.netId = id.value;
            e.modelHash = VolumeHash(voxels.model->Volume());
            e.position = state.position;
            e.rotation = state.rotation;
            const auto it = z.tracks.find(id.value);
            e.resting = it != z.tracks.end() && it->second.resting && !it->second.held;
            out.push_back(e);
        }
        std::sort(out.begin(), out.end(), [](const EntityInfo& a, const EntityInfo& b) { return a.netId < b.netId; });
        return out;
    }

    size_t Server::AwakeBodies() const {
        size_t n = 0;
        for (const auto& [id, t] : m_Impl->zone->tracks) n += t.resting ? 0u : 1u;   // a held body is dragged: awake
        return n;
    }

    size_t Server::PlayerCount() const {
        size_t n = 0;
        for (const auto& [id, p] : m_Impl->peerTable.peers) n += p.player ? 1u : 0u;
        return n;
    }

    std::optional<sim::PlayerState> Server::GetPlayer(uint8_t slot) const {
        // A player exists only from the join on (p.player implies p.joined).
        if (const Peer* p = m_Impl->PlayerPeer(slot)) return p->player->state;
        return std::nullopt;
    }

    bool Server::TeleportPlayer(uint8_t slot, const glm::vec3& feet) {
        Impl& s = *m_Impl;
        if (!std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z)) return false;
        Peer* p = s.PlayerPeer(slot);
        if (p == nullptr) return false;
        Impl::ZoneScope scope(s, s.ZoneOf(*p));
        p->player->state.position = feet;
        p->player->state.velocity = glm::vec3(0.0f);
        p->player->state.flags = 0;
        sim::RestorePlayer(s.zone->simulation->Physics(), p->player->character, p->player->state);
        if (s.Zoned()) s.Relocate(*p);   // [world-2b2] its zone is decided, and it moves there if that zone holds it
        return true;
    }
    uint32_t Server::TickNumber() const { return m_Impl->Tick(); }
    uint32_t Server::LastOpSeq() const { return m_Impl->LastOpSeq(); }
    size_t Server::ClientCount() const { return m_Impl->JoinedCount(); }
    void Server::SetOnClientLeft(std::function<void(uint8_t)> callback) { m_Impl->onClientLeft = std::move(callback); }
    bool Server::Failed() const { return m_Impl->failed; }
    sim::Simulation& Server::Simulation() { return *m_Impl->zone->simulation; }
    const sim::RegionDesc& Server::Region() const { return m_Impl->region; }
    const sim::RegionTemplate& Server::Template() const { return m_Impl->tmpl; }
    const std::vector<ProbeHash>& Server::Probes() const { return m_Impl->probes; }
    uint64_t Server::BuildHashValue() const { return m_Impl->buildHash; }
    voxel::WorldHashResult Server::Hash() const {
        const SyncBox box = m_Impl->ServerBox();
        return m_Impl->CachedHash(box.min, box.Max());
    }
    voxel::WorldHashResult Server::HashOver(const SyncBox& box) const {
        return m_Impl->CachedHash(m_Impl->ZoneHolding(box), box.min, box.Max());
    }
    std::string Server::WorldLine() const { return m_Impl->MovingWindow() ? m_Impl->WorldLine() : std::string(); }
    uint64_t Server::ChunkHashesComputed() const { return m_Impl->hashesComputed; }
    size_t Server::JoiningClients() const {
        size_t n = 0;
        for (const auto& [id, p] : m_Impl->peerTable.peers) n += p.joined && !p.join.done ? 1u : 0u;
        return n;
    }
    const ServerStats& Server::Stats() const { return m_Impl->stats; }
    const std::deque<CastRecord>& Server::Casts() const { return m_Impl->casts; }
    size_t Server::BacklogBytes() const { return m_Impl->eventLog.backlogBytes; }
    voxel::WorldHashResult Server::Hash(const SyncBox& box) const { return m_Impl->CachedHash(m_Impl->ZoneHolding(box), box.min, box.Max()); }
    size_t Server::ModifiedChunks() const { return m_Impl->eventLog.modified.size(); }
    bool Server::IsModified(const glm::ivec3& chunk) const { return m_Impl->eventLog.modified.contains(chunk); }
    std::vector<std::pair<uint32_t, glm::ivec3>> Server::RecentChanged() const { return m_Impl->eventLog.recentChanged; }
    std::vector<std::pair<glm::ivec3, uint32_t>> Server::ChunkRequestCounts() const {
        return {m_Impl->requestCounts.begin(), m_Impl->requestCounts.end()};
    }
    void Server::SetMaxBulkBytesPerSecond(double bytesPerSecond) { m_Impl->settings.maxBulkBytesPerSecond = std::max(0.0, bytesPerSecond); }

    TerrainPeerCost Server::TerrainCost(uint8_t slot) const {
        const Impl& s = *m_Impl;
        TerrainPeerCost out;
        if (const Peer* found = s.JoinedPeer(slot); found != nullptr && found->terrainMode) {
            const Peer& p = *found;
            out.terrainMode = true;
            out.firstSeq = p.terrainFirstSeq;
            out.joinAckBytes = p.terrainJoinAckBytes;
            out.joinDataBytes = p.terrainJoinDataBytes;
            out.joinChunks = p.terrainJoinChunks;
            out.joinUniform = p.terrainJoinUniform;
            out.steps = p.terrainStepCount;
            out.stepBytes = p.terrainStepBytes;
            out.maxStepBytes = p.terrainMaxStepBytes;
            for (const auto& [seq, step] : p.terrainSteps) {      // updates still sending
                if (seq == p.terrainFirstSeq) continue;
                ++out.steps;
                out.stepBytes += step.bytes;
                out.maxStepBytes = std::max(out.maxStepBytes, step.bytes);
            }
            out.queuedChunks = static_cast<uint32_t>(p.queued.size());
            for (const glm::ivec3& c : p.chunks) out.queuedOutsideWindow += p.window.Contains(c) ? 0u : 1u;
            out.maxQueuedChunks = p.maxQueued;
            out.ackSteps = p.ackSteps;
            out.ackStepBytes = p.ackStepBytes;
            out.maxAckStepBytes = p.maxAckStepBytes;
        }
        return out;
    }

    bool Server::LastHashChecked(uint8_t slot, const glm::ivec3& chunk, uint32_t& tick) const {
        const Peer* p = m_Impl->JoinedPeer(slot);
        return p != nullptr && p->planner.LastChecked(chunk, tick);
    }

    bool Server::ClientJoinPoint(uint8_t slot, uint32_t& opSeq, uint32_t& tick) const {
        const Peer* p = m_Impl->JoinedPeer(slot);
        if (p == nullptr) return false;
        opSeq = p->join.joinOpSeq;
        tick = p->join.joinTick;
        return true;
    }

    SyncBox Server::ClientSyncBox(uint8_t slot) const {
        const Impl& s = *m_Impl;
        const Peer* p = s.JoinedPeer(slot);
        if (p == nullptr) return {};
        return p->hasWindow ? Intersect(p->window, s.ZoneBox(s.ZoneOf(*p))) : SyncBox{};
    }
}
