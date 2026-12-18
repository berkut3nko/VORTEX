module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <future>
#include <system_error>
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
import :zones;

// Server::Impl: the sim zones of a session with zone_window (docs/design/open-world.md "Zones", "Merge and split"):
// the current zone, the grouping, the moves of players between zones, the copies of changed chunks and the World line.
namespace vortex::net {
    using namespace detail;

    void Server::Impl::SwitchZone(Zone* z) {
        if (zone == z) return;
        // One NetId and one magic zone id counter for every sim zone: each simulation's is handed over.
        if (zone != nullptr && zone->simulation) {
            zoneSet.netIdCounter = std::max(zoneSet.netIdCounter, zone->simulation->Replication().nextNetId);
            zoneSet.magicZoneCounter = zone->castContext.nextZoneId;
        }
        zone = z;
        if (zone != nullptr && zone->simulation) {
            zone->simulation->Replication().nextNetId = zoneSet.netIdCounter;
            zone->castContext.nextZoneId = zoneSet.magicZoneCounter;
        }
    }

    Zone* Server::Impl::ZoneById(uint32_t id) const {
        for (const std::unique_ptr<Zone>& z : zoneSet.zones)
            if (z->id == id) return z.get();
        return nullptr;
    }

    Zone& Server::Impl::SpawnZone() const {
        Zone* z = ZoneById(zoneSet.spawnZoneId);
        return z != nullptr ? *z : *zoneSet.zones.front();
    }

    Zone& Server::Impl::ZoneOf(const Peer& p) const {
        Zone* z = ZoneById(p.zoneId);
        return z != nullptr ? *z : SpawnZone();
    }

    SyncBox Server::Impl::ZoneBox(const Zone& z) const {
        if (!MovingWindow()) return RegionSyncBox(region);
        const voxel::World& w = z.simulation->World();
        return SyncBox{w.WindowMinChunk(), w.WindowSize()};
    }

    Zone& Server::Impl::ZoneHolding(const SyncBox& box) const {
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            const SyncBox zb = ZoneBox(*z);
            if (glm::all(glm::greaterThanEqual(box.min, zb.min)) && glm::all(glm::lessThanEqual(box.Max(), zb.Max()))) return *z;
        }
        return SpawnZone();
    }

    int32_t Server::Impl::ClientWindowCap() const {
        return MaxClientWindowChunks(settings.session.serverWindowChunks, settings.session.zoneWindowChunks);
    }

    int32_t Server::Impl::ClientWindowOf(const Peer& p) const {
        // A client takes min(its own, the cap) from its Welcome; one that names a wider window gets the leash and the
        // zones of the cap, so it cannot narrow the room of everyone else's zone.
        const int32_t own = p.hasWindow ? std::max(p.window.size.x, p.window.size.z) : static_cast<int32_t>(kDefaultClientWindowChunks);
        const int32_t cap = ClientWindowCap();
        return cap > 0 ? std::min(own, cap) : own;
    }

    int32_t Server::Impl::JoinerHalf() const {
        const int32_t cap = ClientWindowCap();
        return (cap > 0 ? cap : static_cast<int32_t>(kDefaultClientWindowChunks)) / 2;
    }

    int32_t Server::Impl::ClientHalf(const Peer& p) const {
        return ClientWindowOf(p) / 2;
    }

    Audience Server::Impl::ZoneAudience() const {
        Audience a;
        a.kind = Audience::Kind::Slots;
        for (const auto& [id, p] : peerTable.peers)
            if (p.joined && p.player && p.zoneId == zone->id) a.slots.set(p.slot);
        return a;
    }

    glm::dvec3 Server::Impl::ZoneFocus(Zone& z) const {
        if (FixedZone(z)) return z.focus;   // [castle-8] the event zone and the village zone never move
        // The middle of the feet of everyone it holds or will hold (its players, those moving to it, the spawn while it
        // is the spawn's), if one window holds them all; else the middle of those it keeps (the leavers are leashed);
        // else where it was.
        struct Box {
            bool any = false;
            glm::dvec2 lo{0.0}, hi{0.0};
            void Add(const glm::dvec3& at) {
                const glm::dvec2 xz(at.x, at.z);
                lo = any ? glm::min(lo, xz) : xz;
                hi = any ? glm::max(hi, xz) : xz;
                any = true;
            }
        } all, kept;
        int32_t half = 0;
        for (const auto& [id, p] : peerTable.peers) {
            if (!p.player) continue;
            half = std::max(half, ClientHalf(p));
            const glm::dvec3 feet(p.player->state.position);
            const uint32_t wanted = p.targetZone != 0 ? p.targetZone : p.zoneId;
            if (p.zoneId == z.id || wanted == z.id) all.Add(feet);
            if (wanted == z.id) kept.Add(feet);
        }
        const uint32_t spawnWanted = zoneSet.spawnTarget != 0 ? zoneSet.spawnTarget : zoneSet.spawnZoneId;
        if (z.id == zoneSet.spawnZoneId || z.id == spawnWanted) all.Add(glm::dvec3(tmpl.spawn));
        if (z.id == spawnWanted) kept.Add(glm::dvec3(tmpl.spawn));
        const voxel::World& w = z.simulation->World();
        const double chunk = static_cast<double>(voxel::kChunkSize) * static_cast<double>(w.VoxelSize());
        if (half == 0) half = kDefaultClientWindowChunks / 2;
        // In chunks, as the leash and net::PlanZones count them: the feet's chunks span at most `room` chunks (less the
        // window's follow slack on each side, so a centred window never holds a member at its edge).
        const int32_t room = w.WindowSize().x - 2 * (half + 1 + sim::kServerWindowMarginChunks + 1) - 2 * kZoneFollowSlackChunks;
        const auto fits = [room, chunk](const Box& b) {
            if (!b.any) return false;
            const glm::dvec2 lo = glm::floor(b.lo / chunk), hi = glm::floor(b.hi / chunk);
            return std::max(hi.x - lo.x, hi.y - lo.y) <= static_cast<double>(room);
        };
        // Neither fits (members wider than the window: the plan gives them a wider zone): the middle of those it keeps,
        // so the window still follows them and the leash holds only the outliers (a fixed window would hold them all).
        const Box* use = fits(all) ? &all : fits(kept) ? &kept : kept.any ? &kept : all.any ? &all : nullptr;
        if (use != nullptr) {
            z.focus = sim::RegionWindowFocus(region);
            z.focus.x = (use->lo.x + use->hi.x) * 0.5;
            z.focus.z = (use->lo.y + use->hi.y) * 0.5;
        }
        return z.focus;
    }

    std::vector<glm::dvec3> Server::Impl::ZoneColliderFocus(const Zone& z) const {
        std::vector<glm::dvec3> focus;
        for (const auto& [id, p] : peerTable.peers)
            if (p.player && p.zoneId == z.id) focus.push_back(glm::dvec3(p.player->state.position));
        if (z.id == zoneSet.spawnZoneId) focus.push_back(glm::dvec3(tmpl.spawn));
        return focus;
    }

    void Server::Impl::MirrorChunks(const std::vector<glm::ivec3>& changed) {
        // open-world.md "Zones", one terrain: every changed chunk goes to the edit store at once and whole into every
        // other sim zone whose window holds it (a cell still loading takes it and drops its generation).
        if (!zoneSet.editStore) return;
        const voxel::World& w = zone->simulation->World();
        std::vector<uint8_t> bytes;
        for (const glm::ivec3& c : changed) {
            if (!w.EncodeChunkAt(c, bytes)) continue;
            for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
                if (z.get() == zone) continue;
                const voxel::SetChunkResult r = z->simulation->World().SetChunkEncoded(c, bytes, voxel::InstallMode::Edit);
                if (r == voxel::SetChunkResult::StoreFull) {
                    // That zone keeps its old copy: it is never saved over the newer store entry below (logged: its clients'
                    // checks repair from it until the zone reloads the chunk).
                    z->simulation->World().ForgetEdits(c);
                    ++zoneSet.zoneStats.mirrorsFull;
                    Log::Warn("World: zone {} has no store slot for the copy of chunk ({}, {}, {}): its old copy is kept unsaved", z->id, c.x,
                              c.y, c.z);
                }
                if (r != voxel::SetChunkResult::Installed) continue;
                ++zoneSet.zoneStats.mirrored;
                if (!z->hashCache.empty()) z->hashStale.insert(c);
            }
            zoneSet.editStore->Save(c, bytes);
        }
    }

    bool Server::Impl::ZoneBudgetAllows(int32_t size, uint64_t& estimate, uint64_t& used) const {
        // A zone still loading counts its estimate (it will take that much; its use now is lower), a loaded one its use.
        // The density (dense chunks per window column) comes from the loaded zones (2.1, the land's, before any is).
        uint64_t columns = 0, loadedUse = 0;
        used = 0;
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            const uint64_t use = z->simulation->Chunks().UsedCount();
            const bool loading = z->simulation->World().Stats().pendingChunks > 0;
            used += loading ? std::max(use, z->slotEstimate) : use;
            if (loading) continue;
            loadedUse += use;
            const glm::ivec3 ws = z->simulation->World().WindowSize();
            columns += static_cast<uint64_t>(ws.x) * static_cast<uint64_t>(ws.z);
        }
        const double density = columns > 0 && loadedUse > 0 ? static_cast<double>(loadedUse) / static_cast<double>(columns) : 2.1;
        estimate = static_cast<uint64_t>(std::ceil(density * static_cast<double>(size) * static_cast<double>(size)));
        return (used + estimate) * 100 <= static_cast<uint64_t>(zoneSet.zoneConfig.chunkCapacity) * 95;
    }

    bool Server::Impl::BoxLoaded(const voxel::World& w, const glm::ivec3& lo, const glm::ivec3& hi) {
        for (int32_t x = lo.x; x <= hi.x; ++x)
            for (int32_t z = lo.z; z <= hi.z; ++z)
                for (int32_t y = lo.y; y <= hi.y; ++y) {
                    const voxel::CellState state = w.StateOf({x, y, z});
                    if (state == voxel::CellState::Unloaded || state == voxel::CellState::Loading) return false;
                }
        return true;
    }

    std::optional<glm::dvec3> Server::Impl::GroundFeet(const voxel::World& w, double x, double z) const {
        const voxel::WorldRayHit hit = w.Raycast(glm::dvec3(x, static_cast<double>(region.heightRange.y) - 0.5, z), glm::vec3(0.0f, -1.0f, 0.0f), 256.0f);
        if (!hit.hit) return std::nullopt;
        return glm::dvec3(x, hit.position.y + 0.05, z);
    }

    Zone* Server::Impl::NewZone(int32_t size, uint64_t estimate, const char* failWhy) {
        Zone* z = MakeZone(size);
        if (z == nullptr) {
            Fail(failWhy);
            return nullptr;
        }
        z->simulation->SetTick(Tick());
        z->slotEstimate = estimate;
        // Every sim zone holds every magic zone (Emit inserts a new one into all): a new one starts with them.
        for (const sim::Zone& live : SpawnZone().simulation->Zones().All()) z->simulation->Zones().Insert(live);
        {
            ZoneScope scope(*this, *z);
            InitCastContext();
            // One magic zone id counter for the server: a new sim zone continues it (the scope hands it back).
            zone->castContext.nextZoneId = zoneSet.magicZoneCounter;
        }
        return z;
    }

    bool Server::Impl::ZoneHolds(const Zone& z, const glm::dvec3& feet, int32_t half) const {
        // The player's reach and the flood margin are loaded, and its feet are inside the leash.
        const voxel::World& w = z.simulation->World();
        const glm::ivec3 c = voxel::VoxelToChunk(w.WorldToVoxel(feet));
        const glm::ivec3 wmin = w.WindowMinChunk(), ws = w.WindowSize();
        // [castle-8] The loose leash: in the event zone only the move box and one chunk more stay inside its window.
        const int32_t inset = FixedZone(z) ? sim::kServerWindowMarginChunks + 3 : half + 1 + sim::kServerWindowMarginChunks + 1;
        if (c.x < wmin.x + inset || c.x >= wmin.x + ws.x - inset || c.z < wmin.z + inset || c.z >= wmin.z + ws.z - inset) return false;
        // Only the reach and the flood margin must be loaded: the rest of the client's box loads after the move (a hash
        // check skips a chunk the zone has not loaded, bulk waits for it), so a leaver waits a short time in its old zone,
        // whose window may move away from it meanwhile. MovePending asks the zone to load this box first.
        glm::ivec3 lo, hi;
        MoveBox(w, feet, lo, hi);
        return BoxLoaded(w, lo, hi);
    }

    void Server::Impl::MoveBox(const voxel::World& w, const glm::dvec3& feet, glm::ivec3& lo, glm::ivec3& hi) {
        const glm::ivec3 c = voxel::VoxelToChunk(w.WorldToVoxel(feet));
        const glm::ivec3 wmin = w.WindowMinChunk(), ws = w.WindowSize();
        const int32_t r = sim::kServerWindowMarginChunks + 2;
        lo = glm::ivec3(c.x - r, wmin.y, c.z - r);
        hi = glm::ivec3(c.x + r, wmin.y + ws.y - 1, c.z + r);
    }

    void Server::Impl::StepZones() {
        const uint32_t t = Tick();
        StepCastleWorld();   // [castle-8] the event zone's load, build and end
        StepVillage();       // the village's gate doors once their chunks are loaded
        if (t % 30 == 0 || zoneSet.leashPlanWanted) {
            PlanZonesNow();
            if (zoneSet.leashPlanWanted) {
                // The members the leash would have held: a zone of their own spares them; refused, the leash holds them
                // and asks again with the regular plan.
                zoneSet.leashPlanWanted = false;
                for (auto& [id, p] : peerTable.peers) {
                    if (!p.leashHeld) continue;
                    p.leashHeld = false;
                    if (!LeashSpares(p)) p.leashPlanAfter = t + 30;
                }
            }
            // open-world.md "The edit store": over the cap the server refuses new casts and logs it once.
            zoneSet.editStoreBytes = zoneSet.editStore ? zoneSet.editStore->StoredBytes() : 0u;
            const bool full = zoneSet.editStoreBytes > settings.editStoreCapBytes;
            if (full && !zoneSet.editStoreFull)
                Log::Warn("World: edit store full: {:.1f} MiB of {:.1f} MiB; casts and spells are refused", static_cast<double>(zoneSet.editStoreBytes) / 1048576.0,
                          static_cast<double>(settings.editStoreCapBytes) / 1048576.0);
            zoneSet.editStoreFull = full;
        }
        if (t % 10 == 5) {
            MovePending();
            EndIdleZones();
        }
        if (RegenOn()) StepRegen();   // [world-5] idle cells get their edited chunks back from the generator
    }

    void Server::Impl::PlanZonesNow() {
        const auto chunkOf = [this](const glm::dvec3& at) {
            const glm::ivec3 c = voxel::VoxelToChunk(SpawnZone().simulation->World().WorldToVoxel(at));
            return glm::ivec2(c.x, c.z);
        };
        std::vector<ZoneMember> members;
        // The village zone holds the spawn for good: the spawn is no member then.
        if (!village) members.push_back({kSpawnMember, chunkOf(glm::dvec3(tmpl.spawn)), zoneSet.spawnTarget != 0 ? zoneSet.spawnTarget : zoneSet.spawnZoneId});
        Zone* villageZone = village ? &SpawnZone() : nullptr;
        std::vector<uint8_t> toVillage;
        int32_t half = 0;                // the widest client window's half (the default without a client)
        // [castle-8] The event zone is no world zone: its members are planned only once they walk out past 108 m (their
        // world zone loads while they play on in the event), and a player within 120 m of a built castle goes to it.
        const Zone* eventZone = EventZone();
        const bool eventReady = eventZone != nullptr && castleEvent.world->built;
        std::vector<uint8_t> toEvent;
        for (auto& [id, p] : peerTable.peers) {
            if (!p.joined || !p.player) continue;
            half = std::max(half, ClientHalf(p));
            const double dome = DomeDistance(p.player->state.position);
            if (eventZone != nullptr && p.zoneId == eventZone->id) {
                if (dome <= kEventPlanOutMetres) {
                    p.targetZone = 0;
                    p.moveAsked = 0;
                    continue;
                }
                members.push_back({p.slot, chunkOf(glm::dvec3(p.player->state.position)), p.targetZone, p.leashHeld});
                continue;
            }
            if (eventReady && dome <= kEventInMetres) {
                toEvent.push_back(p.slot);
                continue;
            }
            if (villageZone != nullptr) {
                const double out = VillageDistance(p.player->state.position);
                if (p.zoneId == villageZone->id) {
                    if (out <= kVillagePlanOutMetres) {
                        p.targetZone = 0;
                        p.moveAsked = 0;
                        continue;
                    }
                    members.push_back({p.slot, chunkOf(glm::dvec3(p.player->state.position)), p.targetZone, p.leashHeld});
                    continue;
                }
                if (out <= kVillageInMetres) {
                    toVillage.push_back(p.slot);
                    continue;
                }
            }
            members.push_back({p.slot, chunkOf(glm::dvec3(p.player->state.position)), p.targetZone != 0 ? p.targetZone : p.zoneId, p.leashHeld});
        }
        for (const uint8_t slot : toEvent)
            if (Peer* q = PlayerPeer(slot); q != nullptr && q->targetZone != eventZone->id) {
                Peer& p = *q;
                p.targetZone = eventZone->id;
                p.moveAsked = Tick();
                const glm::vec3 at = p.player->state.position;
                Log::Info("World: slot {} at ({:.0f}, {:.0f}) m is to move from zone {} to the event zone {} (tick {})", p.slot, at.x, at.z,
                          p.zoneId, eventZone->id, Tick());
            }
        for (const uint8_t slot : toVillage)
            if (Peer* q = PlayerPeer(slot); q != nullptr && q->targetZone != villageZone->id) {
                Peer& p = *q;
                p.targetZone = villageZone->id;
                p.moveAsked = Tick();
                const glm::vec3 at = p.player->state.position;
                Log::Info("World: slot {} at ({:.0f}, {:.0f}) m is to move from zone {} to the village zone {} (tick {})", p.slot, at.x, at.z,
                          p.zoneId, villageZone->id, Tick());
            }
        if (half == 0) half = kDefaultClientWindowChunks / 2;
        std::vector<ZoneInfo> infos;
        for (const std::unique_ptr<Zone>& z : zoneSet.zones)
            if (z.get() != eventZone && z.get() != villageZone) infos.push_back({z->id, z->size});
        ZoneRules rules;
        rules.lone = static_cast<int32_t>(settings.session.zoneWindowChunks);
        rules.wide = static_cast<int32_t>(settings.session.serverWindowChunks);
        rules.inset = half + 1 + sim::kServerWindowMarginChunks + 1;
        // The split leaves 14 chunks of a wide window for the new zone to load before the leash holds anyone.
        rules.splitChunks = std::max(2, rules.Capacity(rules.wide) - 14);
        rules.mergeChunks = std::max(1, rules.splitChunks - 4);
        rules.followSlack = kZoneFollowSlackChunks;
        rules.loneSplitChunks = std::max(2, rules.Capacity(rules.lone) - 2 * rules.followSlack);
        rules.loneMergeChunks = std::max(1, rules.loneSplitChunks - 4);
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(SpawnZone().simulation->World().VoxelSize());
        for (const ZoneGroup& g : PlanZones(members, infos, rules)) {
            Zone* z = g.zone != 0 ? ZoneById(g.zone) : nullptr;
            if (z == nullptr) {
                uint64_t estimate = 0, used = 0;
                // Players come first: a castle event zone that nobody uses gives its slots (YieldEventZone).
                if (!ZoneBudgetAllows(g.size, estimate, used) && !(YieldEventZone() && ZoneBudgetAllows(g.size, estimate, used))) {
                    if (zoneSet.refusedGroups.insert(g.keys).second) {
                        ++zoneSet.zoneStats.refused;
                        Log::Warn("World: zone budget: no new {}-chunk zone for {} member(s) at chunk ({}, {}): {} slots in use and about {} more "
                                  "would pass 95 % of {}; they stay in their zones (the leash holds them at the edge)",
                                  g.size, g.keys.size(), g.middle.x, g.middle.y, used, estimate, zoneSet.zoneConfig.chunkCapacity);
                    }
                    continue;
                }
                z = NewZone(g.size, estimate, "a sim zone's physics could not be started");
                if (z == nullptr) return;
                z->focus = sim::RegionWindowFocus(region);
                z->focus.x = (static_cast<double>(g.middle.x) + 0.5) * chunkMetres;
                z->focus.z = (static_cast<double>(g.middle.y) + 0.5) * chunkMetres;
                z->simulation->UpdateStreaming(z->focus, {});   // its window is placed now: the leash and the moves read it
                ++zoneSet.zoneStats.made;
                std::string keys;
                for (const int32_t key : g.keys) keys += std::format("{}{}", keys.empty() ? "" : " ", key == kSpawnMember ? std::string("spawn") : std::to_string(key));
                Log::Info("World: zone {} made at tick {}: {} x {} chunks around chunk ({}, {}) for {}, about {} slots", z->id, Tick(), g.size,
                          g.size, g.middle.x, g.middle.y, keys, estimate);
            }
            for (const int32_t key : g.keys) {
                if (key == kSpawnMember) {
                    zoneSet.spawnTarget = z->id != zoneSet.spawnZoneId ? z->id : 0u;
                    continue;
                }
                if (key < 0 || key > 255) continue;
                if (Peer* q = PlayerPeer(static_cast<uint8_t>(key)); q != nullptr) {
                    Peer& p = *q;
                    const uint32_t target = p.zoneId != z->id ? z->id : 0u;
                    if (target != 0 && target != p.targetZone) {
                        p.moveAsked = Tick();
                        const glm::vec3 at = p.player->state.position;
                        Log::Info("World: slot {} at ({:.0f}, {:.0f}) m is to move from zone {} to zone {} (tick {})", p.slot, at.x, at.z, p.zoneId,
                                  target, Tick());
                    }
                    p.targetZone = target;
                }
            }
        }
    }

    void Server::Impl::Relocate(Peer& p) {
        PlanZonesNow();
        if (!p.player || p.targetZone == 0) return;
        if (Zone* to = ZoneById(p.targetZone); to != nullptr && ZoneHolds(*to, glm::dvec3(p.player->state.position), ClientHalf(p))) MovePlayer(p, *to);
    }

    void Server::Impl::MovePending() {
        for (auto& [id, p] : peerTable.peers) {
            if (!p.joined || !p.player || p.targetZone == 0) continue;
            Zone* to = ZoneById(p.targetZone);
            if (to == nullptr || to->id == p.zoneId) {
                p.targetZone = 0;
                p.moveAsked = 0;
                continue;
            }
            const glm::dvec3 feet(p.player->state.position);
            // [castle-8] A member of the event leaves it only past 124 m; its world zone loads meanwhile.
            const bool held = (InEventZone(p) && DomeDistance(p.player->state.position) <= kEventOutMetres) ||
                              (InVillageZone(p) && VillageDistance(p.player->state.position) <= kVillageOutMetres);
            if (!held && ZoneHolds(*to, feet, ClientHalf(p))) {
                MovePlayer(p, *to);
            } else {
                // The new zone loads the leaver's box before the rest of its window: in the World's own order (every
                // surface, then the caves) the box's lowest rows come last, about 10 s for a lone zone. Until the move
                // the leaver walks on in its old zone, whose window may follow the players it keeps: a leaver past that
                // window's colliders is held, and its client corrects.
                glm::ivec3 lo, hi;
                MoveBox(to->simulation->World(), feet, lo, hi);
                to->simulation->World().RequestLoad(lo, hi);
            }
        }
        if (zoneSet.spawnTarget != 0) {
            Zone* to = ZoneById(zoneSet.spawnTarget);
            if (to == nullptr) {
                zoneSet.spawnTarget = 0;
            } else if (ZoneHolds(*to, glm::dvec3(tmpl.spawn), JoinerHalf())) {   // a joiner's window: at most the limit
                Log::Info("World: the spawn moved from zone {} to zone {} at tick {}", zoneSet.spawnZoneId, zoneSet.spawnTarget, Tick());
                zoneSet.spawnZoneId = zoneSet.spawnTarget;
                zoneSet.spawnTarget = 0;
            }
        }
    }

    void Server::Impl::EndIdleZones() {
        std::vector<uint32_t> idle;
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            if (z->id == zoneSet.spawnZoneId || z->id == zoneSet.spawnTarget) continue;
            if (castleEvent.world && z->id == castleEvent.world->zoneId) continue;   // [castle-8] StepCastleWorld ends it
            bool used = false;
            for (const auto& [id, p] : peerTable.peers) used = used || (p.player && (p.zoneId == z->id || p.targetZone == z->id));
            // Conjured matter waiting to expire keeps its zone (its expiry is that zone's operation).
            if (!used && z->castContext.schedule.empty()) idle.push_back(z->id);
        }
        for (const uint32_t id : idle) EndZone(id);
    }

    void Server::Impl::EndZone(uint32_t id) {
        const auto it = std::find_if(zoneSet.zones.begin(), zoneSet.zones.end(), [id](const std::unique_ptr<Zone>& z) { return z->id == id; });
        if (it == zoneSet.zones.end()) return;
        Zone& z = **it;
        if (zone == &z) SwitchZone(&SpawnZone());
        // [foe-5] The smugglers' goods outlive it where another zone holds their place.
        std::vector<uint32_t> crates;
        for (const auto& [netId, end] : goods) crates.push_back(netId);
        for (const uint32_t netId : crates) {
            glm::vec3 at(0.0f);
            {
                ZoneScope scope(*this, z);
                const scene::Entity crate = EntityOf(netId);
                if (crate == scene::kNoEntity) continue;
                at = zone->simulation->Scene().TryGet<scene::Transform>(crate)->current.position;
            }
            if (Zone* other = FoeZone(at, &z)) MoveGoods(netId, z, *other, nullptr);
        }
        // Nobody is in it: its bodies go without events (every client that knew them was sent their despawns when it left).
        z.simulation->Scene().Registry().on_destroy<scene::NetId>().disconnect<&Zone::OnNetIdDestroyed>(z);
        ++zoneSet.zoneStats.ended;
        sim::SavePuzzles(z.devices.puzzles);   // [pz-2] the zone that builds its sites next goes on from here
        // [spread-S2] Its burning chunks go to a zone that holds them; a chunk no zone holds keeps its ids in the store
        // and waits on the orphan list for the first zone that loads it.
        const std::vector<glm::ivec3> burning = z.spread.IndexedChunks();
        for (const glm::ivec3& c : HandOverFire(z, burning))
            if (std::find(orphanFire.begin(), orphanFire.end(), c) == orphanFire.end()) orphanFire.push_back(c);
        Log::Info("World: zone {} ended at tick {} ({} queued cast(s) dropped)", z.id, Tick(), z.queue.size());
        // Nothing reaches its simulation any more (its NetId observer is disconnected, no zone or peer names it): it is
        // freed on a thread of its own, off the tick (design/cleanup.md P0).
        std::erase_if(zoneSet.retiring, [](const std::future<void>& f) { return f.wait_for(std::chrono::seconds(0)) == std::future_status::ready; });
        try {
            zoneSet.retiring.push_back(std::async(std::launch::async, [simulation = std::move(z.simulation)]() mutable { simulation.reset(); }));
        } catch (const std::system_error&) {
            z.simulation.reset();   // no thread to spare: freed here, as before
        }
        zoneSet.zones.erase(it);
    }

    void Server::Impl::HandOverBodies(const Peer& p, Zone& from, Zone& to) {
        // open-world.md "Zones", bodies: every body stays in its sim zone. The mover's client drops its copies of the
        // zone it leaves (EntityDespawn, audience: that client) and gets the bodies of the zone it enters as they are now
        // (EntitySpawn, as its baseline would hold them). DespawnReason::Left leaves no tombstone: a client takes a later
        // spawn of that NetId.
        Audience one;
        one.kind = Audience::Kind::Slots;
        one.slots.set(p.slot);
        const auto netIdsOf = [](Zone& z) {
            std::vector<uint32_t> ids;
            for (const auto [entity, netId] : z.simulation->Scene().Registry().view<const scene::NetId>().each()) ids.push_back(netId.value);
            for (const auto& [netId, rope] : z.ropes) ids.push_back(netId);   // [mech-2] ropes go and come as bodies do
            std::sort(ids.begin(), ids.end());
            return ids;
        };
        {
            ZoneScope scope(*this, from);
            for (const uint32_t netId : netIdsOf(from)) {
                Emit(EntityDespawn{netId, scene::DespawnReason::Left}, &one);
                ++zoneSet.zoneStats.bodiesLeft;
            }
        }
        ZoneScope scope(*this, to);
        for (const uint32_t netId : netIdsOf(to)) {
            BaselineEntity e;
            if (!MakeBaselineEntity(netId, e)) continue;
            Emit(e.spawn, &one);
            ++zoneSet.zoneStats.bodiesMet;
        }
    }

    void Server::Impl::MovePlayer(Peer& p, Zone& to) {
        const auto start = std::chrono::steady_clock::now();
        Zone& from = ZoneOf(p);
        Player& pl = *p.player;
        const uint8_t key = static_cast<uint8_t>(p.slot + 1);
        // What it holds stays in the zone it leaves and falls there (HolderGone); a crate of goods goes with it.
        uint32_t carried = 0;
        if (pl.held != scene::kNoEntity) {
            ZoneScope scope(*this, from);
            carried = GoodsHeldBy(p);
            LetGo(p);
        }
        HandOverBodies(p, from, to);
        std::optional<sim::CasterState> caster;
        std::optional<decltype(sim::CastContext::burning)::mapped_type> burn;
        std::optional<sim::Frost> frost;
        std::vector<uint8_t> characterState;
        {
            ZoneScope scope(*this, from);
            if (const auto c = zone->castContext.casters.find(key); c != zone->castContext.casters.end()) {
                caster = c->second;
                zone->castContext.casters.erase(c);
            }
            if (const auto b = zone->castContext.burning.find(key); b != zone->castContext.burning.end()) {
                burn = b->second;
                zone->castContext.burning.erase(b);
            }
            if (const auto f = zone->castContext.frost.find(key); f != zone->castContext.frost.end()) {
                frost = f->second;
                zone->castContext.frost.erase(f);
            }
            // The client keeps its one character: the new one goes on from this one's state, not from a refresh, or the
            // next steps on stairs differ (physics::PhysicsWorld::TakeCharacterState).
            characterState = zone->simulation->Physics().SaveCharacterState(pl.character);
            zone->simulation->Physics().DestroyCharacter(pl.character);
        }
        p.zoneId = to.id;
        p.targetZone = 0;
        SendRoster();   // its shared area changed (open-world.md "Shared areas")
        p.priority.clear();
        pl.groundEntity = scene::kNoEntity;
        {
            ZoneScope scope(*this, to);
            physics::PhysicsWorld& physics = zone->simulation->Physics();
            pl.character = physics.CreateCharacter(sim::PlayerCharacterDesc(pl.state.position, settings.player));
            sim::RestorePlayer(physics, pl.character, pl.state);
            physics.TakeCharacterState(pl.character, characterState);
            zone->castContext.casters[key] = caster ? *caster : sim::CasterState{};
            if (burn) zone->castContext.burning[key] = *burn;
            if (frost) zone->castContext.frost[key] = *frost;
            tickFlushCooks += zone->simulation->Terrain().FlushBox(sim::PlayerReach(pl.state.position, settings.player));
        }
        if (carried != 0) MoveGoods(carried, from, to, &pl.state.position);
        const double ms = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() * 1000.0;
        ++zoneSet.zoneStats.moves;
        zoneSet.zoneStats.maxMoveMs = std::max(zoneSet.zoneStats.maxMoveMs, ms);
        const uint32_t waited = p.moveAsked != 0 ? Tick() - p.moveAsked : 0u;
        zoneSet.zoneStats.maxMoveWaitTicks = std::max(zoneSet.zoneStats.maxMoveWaitTicks, waited);
        p.moveAsked = 0;
        Log::Info("World: slot {} moved from zone {} to zone {} at tick {} after {} ticks of loading ({:.1f} ms)", p.slot, from.id, to.id, Tick(),
                  waited, ms);
        if (castleEvent.world) CastleMoved(p, from.id, to.id);   // [castle-8] into or out of the event
    }

    std::string Server::Impl::ZonesWorldLine() const {
        uint64_t used = 0, dense = 0;
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            used += z->simulation->Chunks().UsedCount();
            dense += z->simulation->World().Stats().denseChunks;
        }
        std::string out = std::format("World: zones {}, chunks {} dense, store {} / {} slots, edited {}, kept {} in the edit store ({:.1f} MiB{}), {} moves, {} made, {} "
                                      "ended, {} refused, {} mirrored, {} bodies left / {} met at moves, {} ticks leashed, spawn in zone {}",
                                      zoneSet.zones.size(), dense, used, zoneSet.zoneConfig.chunkCapacity, eventLog.modified.size(),
                                      zoneSet.editStore ? zoneSet.editStore->StoredChunkCount() : 0u, static_cast<double>(zoneSet.editStoreBytes) / 1048576.0,
                                      zoneSet.editStoreFull ? ", full: casts refused" : "", zoneSet.zoneStats.moves, zoneSet.zoneStats.made, zoneSet.zoneStats.ended,
                                      zoneSet.zoneStats.refused, zoneSet.zoneStats.mirrored, zoneSet.zoneStats.bodiesLeft, zoneSet.zoneStats.bodiesMet, zoneSet.leashedTicks, zoneSet.spawnZoneId);
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            const voxel::World& w = z->simulation->World();
            const voxel::WorldStats ws = w.Stats();
            const SyncBox box = ZoneBox(*z);
            uint32_t players = 0;
            for (const auto& [id, p] : peerTable.peers) players += p.player && p.zoneId == z->id ? 1u : 0u;
            out += std::format("\nWorld: zone {}: {} player(s), window ({}, {})..({}, {}) chunks, size {}, chunks {} dense / {} packed, store {} slots, "
                               "{} pending",
                               z->id, players, box.min.x, box.min.z, box.Max().x, box.Max().z, z->size, ws.denseChunks, ws.packedChunks,
                               z->simulation->Chunks().UsedCount(), ws.pendingChunks);
        }
        if (RegenOn()) out += "\n" + RegenLine();   // [world-5]
        return out;
    }
}
