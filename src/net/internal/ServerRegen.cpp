module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <set>
#include <memory>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;
import :server_impl;

// Server::Impl: idle regeneration ([world-5], open-world.md "Idle regeneration"). On a world server with `idle_regen`, a
// cell of 8 x 8 chunk columns where no player was near for the idle time gets its edited chunks back from the generator:
// out of the modified map and the edit store, made again in every sim zone whose window holds them. No client holds
// such a chunk (a client window keeps its cell active), so no message goes out: a window that enters it later is told
// it is pristine and generates it, as the server's zones do.
namespace vortex::net {
    using namespace detail;

    namespace {
        int32_t FloorDiv(int32_t a, int32_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

        std::pair<int32_t, int32_t> CellOf(const glm::ivec3& c) { return {FloorDiv(c.x, kRegenCellChunks), FloorDiv(c.z, kRegenCellChunks)}; }

        /// A cell's chunk columns: [lo, hi) on x and z.
        void CellColumns(const std::pair<int32_t, int32_t>& key, glm::ivec2& lo, glm::ivec2& hi) {
            lo = glm::ivec2(key.first, key.second) * kRegenCellChunks;
            hi = lo + glm::ivec2(kRegenCellChunks);
        }

        bool Meets(const glm::ivec2& aLo, const glm::ivec2& aHi, const glm::ivec2& bLo, const glm::ivec2& bHi) {
            return aLo.x < bHi.x && bLo.x < aHi.x && aLo.y < bHi.y && bLo.y < aHi.y;
        }

        glm::ivec2 ColumnOf(const glm::vec3& p, double chunkMetres) {
            return glm::ivec2(static_cast<int32_t>(std::floor(static_cast<double>(p.x) / chunkMetres)),
                              static_cast<int32_t>(std::floor(static_cast<double>(p.z) / chunkMetres)));
        }
    }

    void Server::Impl::RegenTouch(const glm::ivec3& c) {
        if (ChunkInDome(c)) return;   // the castle's own reset makes the dome's chunks again
        IdleRegen::Cell& cell = regen.cells[CellOf(c)];
        cell.lastActive = Tick();
        cell.chunks.insert(c);
    }

    std::vector<std::pair<glm::ivec2, glm::ivec2>> Server::Impl::RegenKeepBoxes(int32_t margin) const {
        // Each player's client window as its last WindowUpdate holds it, and the default window round its feet (before its
        // first update, or a teleport the client has not answered yet), grown by `margin` chunks.
        std::vector<std::pair<glm::ivec2, glm::ivec2>> boxes;
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(SpawnZone().simulation->World().VoxelSize());
        for (const auto& [id, p] : peerTable.peers) {
            if (!p.player) continue;
            if (p.hasWindow)
                boxes.emplace_back(glm::ivec2(p.window.min.x, p.window.min.z) - margin, glm::ivec2(p.window.Max().x, p.window.Max().z) + margin);
            const glm::ivec2 feet = ColumnOf(p.player->state.position, chunkMetres);
            const int32_t half = (p.hasWindow ? ClientHalf(p) : JoinerHalf()) + 1 + margin;
            boxes.emplace_back(feet - half, feet + half + 1);
        }
        return boxes;
    }

    void Server::Impl::ScanRegen() {
        const auto start = std::chrono::steady_clock::now();
        const uint32_t t = Tick();
        std::vector<std::pair<glm::ivec2, glm::ivec2>> keep = RegenKeepBoxes(kRegenMarginChunks);
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(SpawnZone().simulation->World().VoxelSize());
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            // Conjured matter waiting to expire (or a moving front): its expiry must find its matter.
            if (!z->castContext.schedule.empty()) {
                const SyncBox box = ZoneBox(*z);
                keep.emplace_back(glm::ivec2(box.min.x, box.min.z), glm::ivec2(box.Max().x, box.Max().z));
            }
            // A body that moves or is held keeps its cell.
            const scene::Scene& scene = z->simulation->Scene();
            const physics::PhysicsWorld& physics = z->simulation->Physics();
            for (const auto [entity, id, body] : z->simulation->Scene().Registry().view<const scene::NetId, const scene::RigidBody>().each()) {
                if (scene.TryGet<scene::Mechanism>(entity)) continue;
                if (!scene.TryGet<scene::Held>(entity) && !sim::IsAwake(physics, body.body)) continue;
                const scene::Transform* tf = scene.TryGet<scene::Transform>(entity);
                if (!tf) continue;
                const glm::ivec2 col = ColumnOf(tf->current.position, chunkMetres);
                keep.emplace_back(col, col + 1);
            }
        }
        // The cells the boxes cover (about 100 for a player's), looked up once per cell: the scan costs the edited cells
        // plus the boxes' cells, never their product. A cell whose chunks the castle's reset made pristine goes when its
        // turn comes (FinishRegenCell).
        std::set<std::pair<int32_t, int32_t>> covered;
        for (const auto& [a, b] : keep)
            for (int32_t z = FloorDiv(a.y, kRegenCellChunks); z <= FloorDiv(b.y - 1, kRegenCellChunks); ++z)
                for (int32_t x = FloorDiv(a.x, kRegenCellChunks); x <= FloorDiv(b.x - 1, kRegenCellChunks); ++x) covered.emplace(x, z);
        for (auto& [key, cell] : regen.cells) {
            if (covered.contains(key)) {
                cell.lastActive = t;
            } else if (!cell.due && t - cell.lastActive >= settings.session.idleRegenTicks) {
                cell.due = true;
                regen.queue.push_back(key);
            }
        }
        regen.stats.lastScanMs = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() * 1000.0;
    }

    void Server::Impl::BeginRegenCell(const std::pair<int32_t, int32_t>& key) {
        const auto it = regen.cells.find(key);
        if (it == regen.cells.end()) return;
        IdleRegen::Cell& cell = it->second;
        const uint32_t t = Tick();
        if (t - cell.lastActive < settings.session.idleRegenTicks) {   // an operation landed since the scan
            cell.due = false;
            return;
        }
        glm::ivec2 lo, hi;
        CellColumns(key, lo, hi);
        // A player who came near since the scan (a respawn, a teleport): nothing goes, and the cell is active again.
        for (const auto& [a, b] : RegenKeepBoxes(0))
            if (Meets(lo, hi, a, b)) {
                cell.due = false;
                cell.lastActive = t;
                ++regen.stats.held;
                return;
            }
        IdleRegen::Running& run = regen.run;
        run = IdleRegen::Running{};
        run.active = true;
        run.key = key;
        run.startTick = t;
        run.idleTicks = t - cell.lastActive;
        for (const glm::ivec3& c : cell.chunks)
            if (eventLog.modified.contains(c) && !ChunkInDome(c)) run.chunks.push_back(c);
        std::sort(run.chunks.begin(), run.chunks.end(), [](const glm::ivec3& a, const glm::ivec3& b) { return std::tie(a.y, a.z, a.x) < std::tie(b.y, b.z, b.x); });
        // The bodies and ropes in the cell, in every sim zone whose window meets it: ropes anchored in it or holding a body
        // that goes, then the bodies at rest (mechanisms, their chains and held bodies stay), with the usual despawns to the
        // zone's members.
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(SpawnZone().simulation->World().VoxelSize());
        for (const std::unique_ptr<Zone>& zp : zoneSet.zones) {
            const SyncBox box = ZoneBox(*zp);
            if (!Meets(lo, hi, glm::ivec2(box.min.x, box.min.z), glm::ivec2(box.Max().x, box.Max().z))) continue;
            ZoneScope scope(*this, *zp);
            const auto [bodies, ropes] = ClearBodies(
                [&](const glm::dvec3& at) {
                    const glm::ivec2 col = ColumnOf(at, chunkMetres);
                    return col.x >= lo.x && col.x < hi.x && col.y >= lo.y && col.y < hi.y;
                },
                true);
            run.bodies += bodies;
            run.ropes += ropes;
        }
    }

    std::pair<uint32_t, uint32_t> Server::Impl::ClearBodies(const std::function<bool(const glm::dvec3&)>& in, bool resting) {
        scene::Scene& scene = zone->simulation->Scene();
        const double voxelMetres = static_cast<double>(zone->simulation->World().VoxelSize());
        std::vector<scene::Entity> bodies;
        for (const auto [entity, id] : scene.Registry().view<const scene::NetId>().each()) {
            if (scene.TryGet<scene::Mechanism>(entity) || scene.TryGet<scene::Held>(entity)) continue;
            if (const scene::RigidBody* rb = scene.TryGet<scene::RigidBody>(entity); resting && rb && sim::IsAwake(zone->simulation->Physics(), rb->body)) continue;
            if (const scene::Transform* tf = scene.TryGet<scene::Transform>(entity); tf && in(glm::dvec3(tf->current.position))) bodies.push_back(entity);
        }
        std::vector<scene::Entity> ropes;
        for (const auto& [netId, rope] : zone->ropes) {
            const scene::Rope* r = scene.TryGet<scene::Rope>(rope);
            if (!r || (r->flags & scene::RopeFlag_Chain) != 0 || (r->load != scene::kNoEntity && scene.TryGet<scene::Mechanism>(r->load))) continue;
            if (in((glm::dvec3(r->anchorVoxel) + 0.5) * voxelMetres) || std::find(bodies.begin(), bodies.end(), r->load) != bodies.end()) ropes.push_back(rope);
        }
        for (const scene::Entity rope : ropes) {
            // The cut takes the rope's constraint: an entity destroyed with it in place leaves a load that stays outside
            // the area tied to nothing. No RopeCut goes out: the despawn follows on the same tick.
            sim::CutRope(*zone->simulation, rope, 0.0f, sim::RopeCutCause::Released, zone->simulation->Tick());
            scene.Destroy(rope);
            DespawnRope(rope);
        }
        uint32_t gone = 0;
        for (const scene::Entity e : bodies) {
            if (!scene.Registry().valid(e)) continue;
            sim::Despawn(*zone->simulation, e, scene::DespawnReason::Destroyed);
            ++gone;
        }
        DrainDespawns();
        stats.ropes = static_cast<uint32_t>(zone->ropes.size());
        return {gone, static_cast<uint32_t>(ropes.size())};
    }

    void Server::Impl::FinishRegenCell(bool held) {
        IdleRegen::Running& run = regen.run;
        const auto it = regen.cells.find(run.key);
        const uint32_t done = run.made + run.forgotten;
        glm::ivec2 lo, hi;
        CellColumns(run.key, lo, hi);
        // [pz-2] A puzzle site that lost any of its matter starts again (also when the cell stops half-way).
        if (!held || done > 0) ForgetPuzzles(lo, hi);
        if (held) {
            ++regen.stats.held;
            Log::Info("Regen: cell ({}, {}) waits at tick {} after {} of {} chunks (a player came near, or a zone store is full)", run.key.first, run.key.second, Tick(), done,
                      run.chunks.size());
        } else {
            ++regen.stats.cellsReset;
            // Its houses are whole again: so are the doors damage destroyed in it (mechanisms.md "Building doors").
            RestoreDoors(lo, hi);
            Log::Info("Regen: cell ({}, {}) after {} s idle: {} chunks ({} made in zones, {} forgotten), {} bodies, {} ropes, {} ticks, {:.2f} ms",
                      run.key.first, run.key.second, run.idleTicks / 60, done, run.made, run.forgotten, run.bodies, run.ropes, run.ticks, run.ms);
        }
        if (it != regen.cells.end()) {
            IdleRegen::Cell& cell = it->second;
            cell.due = false;
            if (held) cell.lastActive = Tick();
            std::erase_if(cell.chunks, [&](const glm::ivec3& c) { return !eventLog.modified.contains(c); });
            if (cell.chunks.empty()) regen.cells.erase(it);
        }
        run = IdleRegen::Running{};
    }

    void Server::Impl::StepRegen() {
        const uint32_t t = Tick();
        if (t % kRegenScanTicks == 17) ScanRegen();
        // The castle's reset keeps priority: no work of ours in a tick of it.
        if (castleEvent.world && castleEvent.world->reset.running) return;
        if (!regen.run.active && regen.queue.empty()) return;
        const auto start = std::chrono::steady_clock::now();
        if (regen.run.active) ++regen.run.ticks;
        const std::vector<std::pair<glm::ivec2, glm::ivec2>> windows = RegenKeepBoxes(0);
        uint32_t made = 0, forgotten = 0, starts = 0;
        const auto lap = [&] {
            const double ms = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() * 1000.0;
            return ms;
        };
        double before = 0.0;   // the time of the cells finished this tick
        while (true) {
            if (!regen.run.active) {
                if (regen.queue.empty() || starts == kRegenStartsPerTick) break;
                ++starts;
                const std::pair<int32_t, int32_t> key = regen.queue.front();
                regen.queue.pop_front();
                const double at = lap();
                BeginRegenCell(key);
                if (!regen.run.active) continue;
                regen.run.ticks = 1;
                before = at;
            }
            IdleRegen::Running& run = regen.run;
            const auto cell = regen.cells.find(run.key);
            if (cell == regen.cells.end()) {   // nothing of it left
                run = IdleRegen::Running{};
                continue;
            }
            bool held = cell->second.lastActive >= run.startTick;   // an operation landed in it since (or later in its first tick)
            bool spent = false;
            while (!held && run.next < run.chunks.size()) {
                const glm::ivec3 c = run.chunks[run.next];
                if (!eventLog.modified.contains(c)) {
                    ++run.next;
                    continue;
                }
                // A client window holds it now (a teleport or a respawn since the scan): it waits, and the cell is active.
                const glm::ivec2 col(c.x, c.z);
                for (const auto& [a, b] : windows) held = held || Meets(col, col + 1, a, b);
                if (held) break;
                const bool install = AnyZoneHolds(c);
                // A zone without a free store slot could not take the chunk again and would keep its edit: the cell waits.
                if (install && !ZonesCanTake(c)) {
                    ++regen.stats.storeFull;
                    held = true;
                    break;
                }
                if (install ? made >= kRegenMadePerTick : forgotten >= kRegenForgottenPerTick) {
                    spent = true;
                    break;
                }
                MakeChunkPristine(c, install);
                ++(install ? made : forgotten);
                ++(install ? run.made : run.forgotten);
                ++run.next;
            }
            if (spent) break;
            const double now = lap();
            run.ms += now - before;
            before = now;
            regen.stats.made += run.made;
            regen.stats.forgotten += run.forgotten;
            regen.stats.bodies += run.bodies;
            regen.stats.ropes += run.ropes;
            FinishRegenCell(held);
        }
        const double ms = lap();
        if (regen.run.active) regen.run.ms += ms - before;
        regen.stats.maxTickMs = std::max(regen.stats.maxTickMs, ms);
    }

    std::string Server::Impl::RegenLine() const {
        if (!RegenOn()) return {};
        const IdleRegen::Stats& st = regen.stats;
        return std::format("Regen: idle {} s, {} cells waiting, {} cells reset, {} chunks ({} made in zones, {} forgotten), {} bodies, {} ropes, {} held "
                           "by a client window, {} by a full store, at most {:.2f} ms a tick (scan {:.2f} ms)",
                           settings.session.idleRegenTicks / 60, regen.cells.size(), st.cellsReset, st.made + st.forgotten, st.made, st.forgotten,
                           st.bodies, st.ropes, st.held - std::min(st.held, st.storeFull), st.storeFull, st.maxTickMs, st.lastScanMs);
    }

    std::string Server::RegenLine() const { return m_Impl->RegenLine(); }
    uint32_t Server::RegenCellsReset() const { return m_Impl->regen.stats.cellsReset; }
}
