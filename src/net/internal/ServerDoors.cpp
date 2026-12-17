module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <set>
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

// Server::Impl: the open world's building doors (mechanisms.md "Building doors"). Every sim zone holds a sim::DoorSet:
// the doors of the land structures' doorways near its own players, built once their chunks are loaded, replicated as
// any mechanism (an EntitySpawn to the zone's members), taken away (EntityDespawn{Destroyed}) when every member is far,
// never more than the budget. Doors far from every player are no entities and cost no tick.
namespace vortex::net {
    using namespace detail;

    void Server::Impl::SetBuildingDoors(std::vector<sim::BuildingDoor> doors) {
        buildingDoorIndex.clear();
        for (size_t i = 0; i < doors.size(); ++i) buildingDoorIndex[doors[i].key] = i;
        buildingDoors = std::make_shared<const std::vector<sim::BuildingDoor>>(std::move(doors));
        brokenDoors.clear();
        // Every zone takes the new plan; the doors it holds stay until the step's drop finds no plan entry for them.
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            ZoneScope scope(*this, *z);
            for (const auto& [key, entity] : z->doors.Doors())
                if (zone->simulation->Scene().IsValid(entity)) sim::Despawn(*zone->simulation, entity, scene::DespawnReason::Destroyed);
            z->doors = sim::DoorSet(buildingDoors);
            z->traps = sim::TrapSet(buildingDoors);
            DrainDespawns();
        }
    }

    void Server::Impl::StartDoors() {
        if (!Zoned() || !region.land) return;
        Zone& spawn = SpawnZone();
        const voxel::LandStructures structures =
            voxel::PlanLandStructures(*region.land, sim::RegionLandSettings(region, *region.land, spawn.simulation->WorldMaterialIds()));
        std::vector<sim::BuildingDoor> doors =
            sim::PlanBuildingDoors(structures, spawn.simulation->World().VoxelSize(), spawn.simulation->WorldMaterialIds());
        std::map<voxel::LandStructureKind, uint32_t> byKind;
        for (const sim::BuildingDoor& d : doors) ++byKind[d.kind];
        std::string kinds;
        for (const auto& [kind, n] : byKind) kinds += std::format("{}{} {}", kinds.empty() ? "" : ", ", n, voxel::LandStructureName(kind));
        const sim::DoorBudget budget;
        Log::Info("Doors: {} building doors planned ({}); a zone builds them within {:.0f} m of its players, at most {}, and takes them away past {:.0f} m",
                  doors.size(), kinds, budget.buildMetres, budget.maxLive, budget.dropMetres);
        // The nearest to the spawn (the drill's `--spawn-at` for a walk through a house door).
        const sim::BuildingDoor* nearest = nullptr;
        double best = 1.0e30;
        for (const sim::BuildingDoor& d : doors) {
            const double dx = d.middle.x - tmpl.spawn.x, dz = d.middle.z - tmpl.spawn.z;
            if (dx * dx + dz * dz < best) {
                best = dx * dx + dz * dz;
                nearest = &d;
            }
        }
        if (nearest)
            Log::Info("Doors: the nearest to the spawn: {} {} at ({:.1f}, {:.1f}, {:.1f}) m, {:.0f} m away", voxel::LandStructureName(nearest->kind), nearest->key,
                      nearest->middle.x, nearest->middle.y, nearest->middle.z, std::sqrt(best));
        SetBuildingDoors(std::move(doors));
        StartQuests(structures);
        // [pz-5] The puzzles of the tally shrines and of the ruins' cellars.
        landPuzzles = sim::PlanLandPuzzles(structures, spawn.simulation->WorldMaterialIds(), spawn.simulation->World().VoxelSize());
        if (!landPuzzles.empty()) SetPuzzles({});
    }

    void Server::Impl::StepDoors() {
        if (!buildingDoors || Tick() % sim::kDoorStepTicks != 7) return;
        const auto start = std::chrono::steady_clock::now();
        Zone* event = EventZone();
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            if (z.get() == event) continue;   // the castle event zone keeps its own bodies (its reset clears them)
            if (!z->doors.Planned()) {
                z->doors = sim::DoorSet(buildingDoors);
                z->traps = sim::TrapSet(buildingDoors);
            }
            std::vector<glm::dvec3> feet;
            for (const uint8_t s : peerTable.joinedSlots)
                if (const Peer& p = *peerTable.slotPeer[s]; p.player && &ZoneOf(p) == z.get()) feet.emplace_back(p.player->state.position);
            if (feet.empty() && z->doors.Live() == 0) continue;
            ZoneScope scope(*this, *z);
            sim::Simulation& sim = *zone->simulation;
            const sim::DoorStepResult r = z->doors.Step(sim, feet, &brokenDoors);
            for (const uint32_t key : r.lost) brokenDoors.insert(key);
            std::vector<uint32_t> ids;
            for (const auto& [key, e] : r.built) ids.push_back(sim::Replicate(sim, e, false));
            for (size_t i = 0; i < r.built.size(); ++i) EmitMechanismSpawn(ids[i], r.built[i].second);
            EmitMechanismChanges(r.moves);   // [tower-2d] the summit tower's sliding slabs, ahead of their start
            DrainDespawns();   // the doors taken away
            doorStats.built += r.built.size();
            doorStats.dropped += r.dropped;
            doorStats.lost += r.lost.size();
            doorStats.crumbled += r.crumbled;
            doorStats.maxLive = std::max(doorStats.maxLive, static_cast<uint32_t>(z->doors.Live()));
        }
        ++doorStats.steps;
        doorStats.maxStepMs = std::max(doorStats.maxStepMs, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }

    void Server::Impl::StepTraps() {
        if (!buildingDoors) return;
        const auto start = std::chrono::steady_clock::now();
        const uint32_t tick = Tick();
        Zone* event = EventZone();
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            if (z.get() == event) continue;
            if (z->traps.Blades() == 0) {
                if (!z->doors.Planned()) continue;   // StepDoors gives a zone its plan
                z->traps = sim::TrapSet(buildingDoors);
                if (z->traps.Blades() == 0) continue;
            }
            // The zone's players with a body (the dead and the unspawned are not struck), feet as this tick's step starts.
            std::vector<sim::TrapTarget> targets;
            for (const uint8_t s : peerTable.joinedSlots) {
                const Peer& p = *peerTable.slotPeer[s];
                if (!p.player || &ZoneOf(p) != z.get()) continue;
                const sim::FighterState& f = fight.fighters[p.slot];
                if (Lives() && (f.dead || !f.spawned)) continue;
                targets.push_back({static_cast<uint8_t>(p.slot + 1), p.player->state.position});
            }
            if (targets.empty() && z->traps.Pending() == 0) continue;
            ZoneScope scope(*this, *z);
            sim::Simulation& sim = *zone->simulation;
            const sim::TrapStepResult r = z->traps.Step(tick, targets, sim.World().VoxelSize(), [&](sim::Zone& zz) {
                zz.zoneId = sim::TakeFreeZoneId(zone->castContext, sim.Zones());
                if (zz.zoneId == 0 || !sim.Zones().Insert(zz)) return false;
                Emit(ZoneStartEvent{zz});
                ++stats.zonesEmitted;
                return true;
            });
            trapStats.issued += r.issued;
            trapStats.strikes += r.strikes;
            for (const sim::TrapHit& h : r.hits) {
                ++trapStats.hits;
                Log::Info("Trap: blade {} strikes slot {} for {} at tick {}", h.key - sim::kTrapKeyBase, h.player - 1, h.amount, tick);
                DealDamage({h.player, 0, h.amount, static_cast<uint8_t>(sim::DamageCause::Trap)});
            }
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        trapStats.maxStepMs = std::max(trapStats.maxStepMs, ms);
        trapStats.totalMs += ms;
        ++trapStats.steps;
    }

    std::string Server::Impl::TrapLine() const {
        if (!buildingDoors) return {};
        size_t blades = 0, crumbles = 0;
        for (const sim::BuildingDoor& d : *buildingDoors) {
            blades += d.trap == sim::TrapKind::Blade ? 1u : 0u;
            crumbles += d.trap == sim::TrapKind::Crumble ? 1u : 0u;
        }
        return std::format("Trap: {} blades and {} crumbling blocks planned, zones {}, strikes {}, hits {} (damage dealt {}), crumbled {}, step mean {:.4f} ms, "
                           "at most {:.4f} ms",
                           blades, crumbles, trapStats.issued, trapStats.strikes, trapStats.hits, stats.trapDamage, doorStats.crumbled,
                           trapStats.steps > 0 ? trapStats.totalMs / static_cast<double>(trapStats.steps) : 0.0, trapStats.maxStepMs);
    }

    void Server::Impl::RestoreDoors(const glm::ivec2& lo, const glm::ivec2& hi) {
        if (!buildingDoors || brokenDoors.empty()) return;
        const double chunkMetres = static_cast<double>(SpawnZone().simulation->World().VoxelSize()) * voxel::kChunkSize;
        std::erase_if(brokenDoors, [&](uint32_t key) {
            const auto it = buildingDoorIndex.find(key);
            if (it == buildingDoorIndex.end()) return true;
            const glm::dvec3& m = (*buildingDoors)[it->second].middle;
            const glm::ivec2 c(static_cast<int32_t>(std::floor(m.x / chunkMetres)), static_cast<int32_t>(std::floor(m.z / chunkMetres)));
            const bool in = c.x >= lo.x && c.x < hi.x && c.y >= lo.y && c.y < hi.y;
            if (in) ++doorStats.restored;
            return in;
        });
    }

    std::string Server::Impl::DoorLine() const {
        if (!buildingDoors) return {};
        size_t live = 0;
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) live += z->doors.Live();
        return std::format("Doors: {} planned, built {}, taken away {}, broken {} ({} restored), live {} in {} zones, at most {} in one zone, step at most {:.3f} ms",
                           buildingDoors->size(), doorStats.built, doorStats.dropped, doorStats.lost, doorStats.restored, live, zoneSet.zones.size(),
                           doorStats.maxLive, doorStats.maxStepMs);
    }

    void Server::SetBuildingDoors(std::vector<sim::BuildingDoor> doors) { m_Impl->SetBuildingDoors(std::move(doors)); }

    std::string Server::DoorLine() const { return m_Impl->DoorLine(); }

    std::string Server::TrapLine() const { return m_Impl->TrapLine(); }

    size_t Server::BuildingDoorsLive(uint8_t slot) const {
        const Impl& s = *m_Impl;
        for (const uint8_t sl : s.peerTable.joinedSlots)
            if (const Peer& p = *s.peerTable.slotPeer[sl]; p.slot == slot && p.player) return s.ZoneOf(p).doors.Live();
        return 0;
    }
}
