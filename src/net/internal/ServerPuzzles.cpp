module;

#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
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

// Server::Impl: puzzle sites ([pz-2], docs/design/puzzles.md "Where state lives"). Every sim zone holds a sim::DeviceSet:
// the devices of the sites near its own players, replicated as any mechanism. One zone holds a site; the state of every
// device lies in one store of the server, so a site moves between zones and loses nothing. A site's matter is laid once,
// as ordinary operations; the idle regeneration of a cell it meets takes the site back to its start.
namespace vortex::net {
    using namespace detail;

    namespace {
        /// The voxels of a site's matter one tick may write (about 4 ms): a whole site is up to 2 million.
        constexpr int64_t kLayVoxelsPerTick = 3 * int64_t{voxel::kChunkSize} * voxel::kChunkSize * voxel::kChunkSize;

        constexpr double kPuzzleStandMetres = 4.0;    ///< how far from a site's matter its players stand
        constexpr double kPuzzleClaimMetres = 16.0;   ///< a player so much nearer to a site takes it into their zone

        int64_t BoxVoxels(const sim::WorldOp& op) {
            const glm::i64vec3 size(op.max - op.min);
            return size.x * size.y * size.z;
        }

        /// The boxes of `ops` in their order, each cut at the chunk borders.
        std::vector<sim::WorldOp> ByChunks(std::span<const sim::WorldOp> ops) {
            std::vector<sim::WorldOp> out;
            for (const sim::WorldOp& op : ops) {
                const glm::ivec3 lo = voxel::VoxelToChunk(op.min), hi = voxel::VoxelToChunk(op.max - 1);
                for (int z = lo.z; z <= hi.z; ++z)
                    for (int y = lo.y; y <= hi.y; ++y)
                        for (int x = lo.x; x <= hi.x; ++x) {
                            const glm::ivec3 at = glm::ivec3(x, y, z) * voxel::kChunkSize;
                            out.push_back(sim::WorldOp::Box(glm::max(op.min, at), glm::min(op.max, at + voxel::kChunkSize), op.id));
                        }
            }
            return out;
        }
    }

    void Server::Impl::SetPuzzles(std::span<const PuzzleSiteDesc> sites) {
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            if (z->devices.Live() == 0) continue;
            ZoneScope scope(*this, *z);
            z->devices.Remove(*zone->simulation, {}, {});
            DrainDespawns();
        }
        for (const auto& [key, ids] : puzzleLights) DespawnLights(ids);
        puzzleLights.clear();
        puzzleLays.clear();
        puzzleStore = sim::PuzzleStore{};
        puzzlePlan.clear();
        const sim::Simulation& sim = *SpawnZone().simulation;
        for (const sim::PuzzlePlacement& p : landPuzzles) {
            if (const char* why = BadPuzzlePlace(p.t)) Log::Warn("Puzzle: server: site {} ({}) is refused: {}", p.key, p.t.name, why);
            else puzzlePlan.push_back(p);
        }
        for (const PuzzleSiteDesc& d : sites) {
            sim::PuzzlePlacement p;
            p.key = d.key;
            const bool taken = std::any_of(puzzlePlan.begin(), puzzlePlan.end(), [&](const sim::PuzzlePlacement& q) { return q.key == d.key; });
            if (taken || !sim::BuildPuzzleTemplate(d.name, sim.WorldMaterialIds(), sim.World().VoxelSize(), d.origin, p.t)) {
                Log::Warn("Puzzle: server: site {} ({}) is refused: {}", d.key, d.name, taken ? "its key is taken" : "no such template");
                continue;
            }
            if (const char* why = BadPuzzlePlace(p.t)) {
                Log::Warn("Puzzle: server: site {} ({}) is refused: {}", d.key, d.name, why);
                continue;
            }
            puzzlePlan.push_back(std::move(p));
        }
        sim::SetSealQuests(questPlan, puzzlePlan);
        const sim::DeviceBudget budget;
        Log::Info("Puzzle: server: {} sites planned; a zone builds them within {:.0f} m of its players, at most {} devices, and takes them away past {:.0f} m",
                  puzzlePlan.size(), budget.buildMetres, budget.maxLive, budget.dropMetres);
    }

    const char* Server::Impl::BadPuzzlePlace(const sim::PuzzleTemplate& t) const {
        const auto meets = [&](const glm::ivec3& lo, const glm::ivec3& hi) { return t.min.x < hi.x && t.max.x > lo.x && t.min.z < hi.z && t.max.z > lo.z; };
        const glm::ivec2 playMin = region.playMinChunk * voxel::kChunkSize, playMax = region.playMaxChunk * voxel::kChunkSize;
        if (t.min.x < playMin.x || t.min.z < playMin.y || t.max.x > playMax.x || t.max.z > playMax.y) return "it leaves the play area";
        for (const sim::SpawnArea& a : SpawnZone().castContext.spawns)
            if (meets(a.min, a.max)) return "a spawn area refuses its spells";
        // The places where a player stands at the site: a zone border among them would put two players at one puzzle into two
        // sim zones, and only one zone holds its devices.
        const double vs = static_cast<double>(SpawnZone().simulation->World().VoxelSize());
        const glm::dvec2 lo = glm::dvec2(t.min.x, t.min.z) * vs - kPuzzleStandMetres, hi = glm::dvec2(t.max.x, t.max.z) * vs + kPuzzleStandMetres;
        const auto nearest = [&](const glm::dvec2& c) { return glm::length(glm::clamp(c, lo, hi) - c); };
        const auto farthest = [&](const glm::dvec2& c) { return glm::length(glm::max(glm::abs(lo - c), glm::abs(hi - c))); };
        // The castle's event zone builds no site, and its reset takes every edit in the dome.
        if (castleEvent.world && nearest(glm::dvec2(castleEvent.plan->domeCentre)) <= kEventOutMetres) return "the castle's event takes its players";
        if (village && nearest(village->centre) <= kVillageOutMetres && farthest(village->centre) > kVillageInMetres) return "the village's border would part its players";
        for (const sim::PuzzlePlacement& q : puzzlePlan)
            if (meets(q.t.min, q.t.max)) return "it meets another site";
        return nullptr;
    }

    bool Server::Impl::LayPuzzle(const sim::PuzzlePlacement& p) {
        const auto start = std::chrono::steady_clock::now();
        const double vs = static_cast<double>(zone->simulation->World().VoxelSize());
        // Nobody is buried: a player at its matter keeps it waiting.
        for (const auto& [id, peer] : peerTable.peers)
            if (peer.player && sim::NearPuzzleMatter(p.t, glm::dvec3(peer.player->state.position), zone->simulation->World().VoxelSize())) return false;
        PuzzleLay& work = puzzleLays[p.key];
        if (work.ops.empty()) {
            work.ops = ByChunks(p.t.region.ops);
            work.startTick = Tick();
        }
        while (work.next < work.ops.size() && puzzleLayVoxels > 0) {
            const sim::WorldOp& op = work.ops[work.next];
            const sim::OpResult r = sim::ApplyOp(zone->simulation->World(), op);
            if (!CheckOp(r)) {   // refused whole in a sim zone: nothing of it changed; it is tried again
                if (!failed) ++puzzleStats.refused;
                return false;
            }
            if (r.changed != 0) EmitOp(op, r);
            puzzleLayVoxels -= BoxVoxels(op);
            ++work.next;
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        work.maxMs = std::max(work.maxMs, ms);
        puzzleStats.maxLayMs = std::max(puzzleStats.maxLayMs, ms);
        puzzleStats.layMs += ms;
        ++puzzleStats.layTicks;
        if (work.next < work.ops.size()) {
            puzzleLaying = true;
            return false;
        }
        const Audience all;   // to every client, as the template's lights (Start)
        puzzleLights[p.key] = SpawnLights(*zone->simulation, p.t.region.lights, {}, &all);
        for (sim::PuzzlePlacement& q : puzzlePlan)
            if (q.key == p.key) q.matter = true;
        ++puzzleStats.laid;
        Log::Info("Puzzle: server: {} (site {}) laid at ({:.1f}, {:.1f}, {:.1f}) in zone {} at tick {}: {} operations in {} ticks, at most {:.1f} ms a tick", p.t.name,
                  p.key, p.t.origin.x * vs, p.t.origin.y * vs, p.t.origin.z * vs, zone->id, Tick(), work.ops.size(), Tick() - work.startTick + 1, work.maxMs);
        puzzleLays.erase(p.key);
        return true;
    }

    void Server::Impl::DespawnLights(std::span<const uint32_t> ids) {
        const Audience all;
        for (const uint32_t id : ids) {
            if (lights.erase(id) == 0) continue;
            fragileLights.erase(id);
            Emit(EntityDespawn{id, scene::DespawnReason::Destroyed}, &all);
        }
    }

    void Server::Impl::StepPuzzleSites() {
        // While a site's matter goes down, every tick.
        if (puzzlePlan.empty() || (Tick() % sim::kDoorStepTicks != 3 && !puzzleLaying)) return;
        puzzleLaying = false;
        puzzleLayVoxels = kLayVoxelsPerTick;
        const Zone* event = EventZone();
        const auto feetOf = [&](const Zone& z) {
            std::vector<glm::dvec3> feet;
            for (const uint8_t s : peerTable.joinedSlots)
                if (const Peer& p = *peerTable.slotPeer[s]; p.player && &ZoneOf(p) == &z) feet.emplace_back(p.player->state.position);
            return feet;
        };
        // Where a zone border passes near a site, its players can be in two zones: the site goes to the zone of a player who is
        // nearer to it by kPuzzleClaimMetres (so two zones never take it from each other in turn).
        struct Nearest {
            const Zone* zone;
            std::vector<glm::dvec3> feet;
        };
        std::vector<Nearest> players;
        for (const std::unique_ptr<Zone>& z : zoneSet.zones)
            if (z.get() != event) players.push_back({z.get(), feetOf(*z)});
        const double vs = static_cast<double>(SpawnZone().simulation->World().VoxelSize());
        const auto claimed = [&](const Zone& z, uint32_t key) {
            const auto p = std::find_if(puzzlePlan.begin(), puzzlePlan.end(), [&](const sim::PuzzlePlacement& q) { return q.key == key; });
            if (p == puzzlePlan.end()) return false;
            const glm::dvec2 at = glm::dvec2(p->t.origin.x, p->t.origin.z) * vs;
            double own = 1.0e9, other = 1.0e9;
            for (const Nearest& n : players)
                for (const glm::dvec3& f : n.feet) {
                    double& d = n.zone == &z ? own : other;
                    d = std::min(d, glm::length(glm::dvec2(f.x, f.z) - at));
                }
            return other <= sim::DeviceBudget{}.buildMetres && other + kPuzzleClaimMetres < own;
        };
        // First every zone gives up the sites its players left, then the zones build: a site that changes its zone does both
        // in one step.
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            if (z->devices.Live() == 0) continue;
            ZoneScope scope(*this, *z);
            puzzleStats.removed += z->devices.Remove(*zone->simulation, puzzlePlan, feetOf(*z), [&](uint32_t key) { return claimed(*z, key); }).removed.size();
            DrainDespawns();
        }
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            if (failed) return;
            if (z.get() == event) continue;   // the castle event zone keeps its own bodies (its reset clears them)
            const std::vector<glm::dvec3> feet = feetOf(*z);
            if (feet.empty()) continue;
            ZoneScope scope(*this, *z);
            sim::Simulation& sim = *zone->simulation;
            z->devices.puzzles.shared = &puzzleStore;
            const sim::DeviceStepResult r = z->devices.Build(
                sim, puzzlePlan, feet,
                [&](uint32_t key) {
                    return claimed(*z, key) || std::any_of(zoneSet.zones.begin(), zoneSet.zones.end(), [&](const std::unique_ptr<Zone>& q) { return q->devices.Holds(key); });
                },
                [&](const sim::PuzzlePlacement& p) { return LayPuzzle(p); });
            for (const uint32_t key : r.built)
                for (const sim::PuzzleSite& site : z->devices.puzzles.sites)
                    if (site.key == key) ReplicateSite(site);
            puzzleStats.built += r.built.size();
            puzzleStats.maxLive = std::max(puzzleStats.maxLive, static_cast<uint32_t>(z->devices.Live()));
        }
    }

    void Server::Impl::ReplicateSite(const sim::PuzzleSite& site) {
        sim::Simulation& sim = *zone->simulation;
        std::vector<uint32_t> ids;
        for (const sim::PuzzleDevice& d : site.devices) ids.push_back(sim::Replicate(sim, d.entity, false));
        for (size_t i = 0; i < site.devices.size(); ++i) {
            if (scene::Mechanism* m = sim.Scene().TryGet<scene::Mechanism>(site.devices[i].entity))
                for (uint8_t k = 0; k < m->inputCount; ++k) m->inputNetIds[k] = NetIdOf(m->inputs[k]);
            EmitMechanismSpawn(ids[i], site.devices[i].entity);
        }
    }

    void Server::Impl::StepPuzzles() {
        if (failed || zone->devices.puzzles.sites.empty()) return;
        const auto start = std::chrono::steady_clock::now();
        std::vector<glm::vec3> feet;
        for (const uint8_t s : peerTable.joinedSlots) {
            const Peer& p = *peerTable.slotPeer[s];
            if (!p.player || !InZone(p)) continue;
            const sim::FighterState& f = fight.fighters[p.slot];
            if (Lives() && (f.dead || !f.spawned)) continue;
            feet.push_back(p.player->state.position);
        }
        std::vector<sim::MechanismChange> changes;
        std::vector<sim::WorldOp> ops;
        const std::vector<sim::PuzzleEvent> events =
            sim::StepPuzzles(*zone->simulation, zone->devices.puzzles, Tick(), feet, RopeLead(), &changes, &ops);
        for (const sim::WorldOp& op : ops) {
            const sim::OpResult r = sim::ApplyOp(zone->simulation->World(), op);
            if (!CheckOp(r)) break;
            EmitOp(op, r);
            ++puzzleStats.ops;
        }
        // The crates of the hatches, as any new body: no player collides with one until it rests.
        for (const scene::Entity crate : zone->devices.puzzles.crates) {
            if (failed) break;
            if (const scene::RigidBody* body = zone->simulation->Scene().TryGet<scene::RigidBody>(crate))
                zone->simulation->Physics().SetLayer(body->body, physics::Layer::Rubble);
            EmitObjectSpawn(NetIdOf(crate), crate);
            ++puzzleStats.crates;
        }
        DrainDespawns();
        EmitMechanismChanges(changes);
        puzzleStats.moves += changes.size();
        for (const sim::PuzzleEvent& e : events) {
            const auto p = std::find_if(puzzlePlan.begin(), puzzlePlan.end(), [&](const sim::PuzzlePlacement& q) { return q.key == e.site; });
            if (p == puzzlePlan.end()) continue;
            const sim::PuzzleDeviceSpec& d = p->t.devices[e.device];
            const std::string name = sim::DeviceName(d.element, d.form, d.kind);
            switch (e.kind) {
                case sim::PuzzleEvent::Kind::Lit:
                    ++puzzleStats.lit;
                    Log::Info("Puzzle: server: {} (site {}): {} lit at tick {}", p->t.name, e.site, name, e.tick);
                    break;
                case sim::PuzzleEvent::Kind::Dark:
                    ++puzzleStats.dark;
                    Log::Info("Puzzle: server: {} (site {}): {} dark at tick {}", p->t.name, e.site, name, e.tick);
                    break;
                case sim::PuzzleEvent::Kind::Reset:
                    ++puzzleStats.wrongOrders;
                    Log::Info("Puzzle: server: {} (site {}): a wrong order at tick {}", p->t.name, e.site, e.tick);
                    break;
                case sim::PuzzleEvent::Kind::Opened: break;
                case sim::PuzzleEvent::Kind::Solved:
                    ++puzzleStats.solved;
                    Log::Info("Puzzle: server: {} (site {}) solved at tick {}", p->t.name, e.site, e.tick);
                    break;
            }
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        puzzleStats.maxStepMs = std::max(puzzleStats.maxStepMs, ms);
        puzzleStats.stepMs += ms;
        ++puzzleStats.steps;
    }

    void Server::Impl::ForgetPuzzles(const glm::ivec2& lo, const glm::ivec2& hi) {
        for (sim::PuzzlePlacement& p : puzzlePlan) {
            if (!p.matter && !puzzleLays.contains(p.key)) continue;
            const glm::ivec3 a = voxel::VoxelToChunk(p.t.min), b = voxel::VoxelToChunk(p.t.max - 1);
            if (b.x < lo.x || a.x >= hi.x || b.z < lo.y || a.z >= hi.y) continue;
            puzzleLays.erase(p.key);
            p.matter = false;
            for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
                if (!z->devices.Holds(p.key)) continue;
                ZoneScope scope(*this, *z);
                sim::RemovePuzzle(*zone->simulation, z->devices.puzzles, p.key);
                DrainDespawns();
            }
            puzzleStore.ForgetSite(p.key);   // after the site is gone: taking it away writes its state
            if (const auto it = puzzleLights.find(p.key); it != puzzleLights.end()) {
                DespawnLights(it->second);
                puzzleLights.erase(it);
            }
            ++puzzleStats.forgotten;
            Log::Info("Puzzle: server: {} (site {}) is back at its start at tick {}", p.t.name, p.key, Tick());
        }
    }

    bool Server::Impl::PuzzleSolved(uint32_t key) const {
        for (const sim::PuzzlePlacement& p : puzzlePlan) {
            if (p.key != key) continue;
            bool any = false;
            for (uint32_t i = 0; i < p.t.devices.size(); ++i) {
                if (p.t.devices[i].kind != scene::MechanismKind::Seal) continue;
                const sim::PuzzleStore::Entry* e = puzzleStore.Find(key, i);
                if (!e || (e->flags & sim::PuzzleEntry_Open) == 0) return false;
                any = true;
            }
            return any;
        }
        return false;
    }

    std::string Server::Impl::PuzzleLine() const {
        if (puzzlePlan.empty()) return {};
        size_t live = 0, sites = 0, solved = 0;
        uint64_t scans = 0;
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            live += z->devices.Live();
            sites += z->devices.puzzles.sites.size();
            scans += z->devices.puzzles.stats.voxelTests;
        }
        for (const sim::PuzzlePlacement& p : puzzlePlan) solved += PuzzleSolved(p.key) ? 1u : 0u;
        const PuzzleServerStats& s = puzzleStats;
        return std::format("Puzzle: server: {} sites planned, laid {} (refused {}), built {}, taken away {}, forgotten {}, {} solved now ({} times), lit {}, dark {}, "
                           "wrong orders {}, moves {}, ops {}, crates {}, live {} devices of {} sites in {} zones, at most {} in one zone, {} voxel scans, lay mean {:.2f} ms a tick, at most {:.1f} ms, step mean {:.4f} ms, at most {:.3f} ms",
                           puzzlePlan.size(), s.laid, s.refused, s.built, s.removed, s.forgotten, solved, s.solved, s.lit, s.dark, s.wrongOrders, s.moves, s.ops, s.crates, live,
                           sites, zoneSet.zones.size(), s.maxLive, scans, s.layTicks > 0 ? s.layMs / static_cast<double>(s.layTicks) : 0.0, s.maxLayMs,
                           s.steps > 0 ? s.stepMs / static_cast<double>(s.steps) : 0.0, s.maxStepMs);
    }

    void Server::SetPuzzles(std::span<const PuzzleSiteDesc> sites) { m_Impl->SetPuzzles(sites); }

    std::string Server::PuzzlePlaceProblem(const PuzzleSiteDesc& site) const {
        const sim::Simulation& sim = *m_Impl->SpawnZone().simulation;
        sim::PuzzleTemplate t;
        if (!sim::BuildPuzzleTemplate(site.name, sim.WorldMaterialIds(), sim.World().VoxelSize(), site.origin, t)) return "no such template";
        const char* why = m_Impl->BadPuzzlePlace(t);
        return why ? why : "";
    }

    std::span<const sim::PuzzlePlacement> Server::Puzzles() const { return m_Impl->puzzlePlan; }

    bool Server::PuzzleBuilt(uint32_t key) const {
        const auto& zones = m_Impl->zoneSet.zones;
        return std::any_of(zones.begin(), zones.end(), [&](const auto& z) { return z->devices.Holds(key); });
    }

    bool Server::PuzzleHeldFor(uint8_t slot, uint32_t key) const {
        const Impl& s = *m_Impl;
        for (const uint8_t sl : s.peerTable.joinedSlots)
            if (const Peer& p = *s.peerTable.slotPeer[sl]; p.slot == slot && p.player) return s.ZoneOf(p).devices.Holds(key);
        return false;
    }

    bool Server::PuzzleSolved(uint32_t key) const { return m_Impl->PuzzleSolved(key); }

    std::string Server::PuzzleLine() const { return m_Impl->PuzzleLine(); }

    size_t Server::PuzzleDevicesLive(uint8_t slot) const {
        const Impl& s = *m_Impl;
        for (const uint8_t sl : s.peerTable.joinedSlots)
            if (const Peer& p = *s.peerTable.slotPeer[sl]; p.slot == slot && p.player) return s.ZoneOf(p).devices.Live();
        return 0;
    }
}
