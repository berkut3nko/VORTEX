module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;
import :server_impl;

// Server::Impl: the village zone and its gate doors (the owner's hot fix of 2026-12-04). On a land world server with sim
// zones the spawn zone's window stays round the spawn (the village) and holds the doors of the village ring's gates; it is
// planned and left as [castle-8]'s event zone is (ServerZones.cpp), but it is always there.
namespace vortex::net {
    using namespace detail;

    double Server::Impl::VillageDistance(const glm::vec3& feet) const {
        if (!village) return 1.0e30;
        const glm::dvec2 d = glm::dvec2(feet.x, feet.z) - village->centre;
        return std::sqrt(d.x * d.x + d.y * d.y);
    }

    void Server::Impl::StartVillage() {
        if (!Zoned() || !region.land) return;
        Zone& spawn = SpawnZone();
        const voxel::LandStructures structures =
            voxel::PlanLandStructures(*region.land, sim::RegionLandSettings(region, *region.land, spawn.simulation->WorldMaterialIds()));
        VillageGates v;
        // The ring's middle: the middle of its arcs' box (the spawn, on the plaza, lies inside the ring).
        glm::dvec2 lo(1.0e30), hi(-1.0e30);
        for (const voxel::LandStructureSite& s : structures.sites)
            if (s.kind == voxel::LandStructureKind::VillageWall) {
                lo = glm::min(lo, glm::dvec2(s.at));
                hi = glm::max(hi, glm::dvec2(s.at));
            }
        if (lo.x > hi.x) return;
        v.centre = 0.5 * (lo + hi);
        const glm::dvec2 toSpawn = glm::dvec2(tmpl.spawn.x, tmpl.spawn.z) - v.centre;
        if (std::sqrt(toSpawn.x * toSpawn.x + toSpawn.y * toSpawn.y) > kVillagePlanOutMetres - 20.0) {
            Log::Warn("Village: the spawn lies too far from the ring's middle: no village zone");
            return;
        }
        std::vector<glm::dvec3> middles;
        sim::RegionTemplate all = sim::VillageGateTemplate(structures, spawn.simulation->World().VoxelSize(), spawn.simulation->WorldMaterialIds(), &middles);
        // Two doors a gate, in gate order: a gate too far from the spawn for the zone's band gets none.
        for (size_t g = 0; g < middles.size() && 2 * g + 1 < all.mechanisms.size(); ++g) {
            const glm::dvec2 d = glm::dvec2(middles[g].x, middles[g].z) - v.centre;
            const double r = std::sqrt(d.x * d.x + d.y * d.y);
            if (r > kVillageGateMetres) {
                Log::Warn("Village: the gate at ({:.1f}, {:.1f}) is {:.0f} m from the ring's middle: no doors", middles[g].x, middles[g].z, r);
                continue;
            }
            v.middles.push_back(middles[g]);
            v.tmpl.mechanisms.push_back(all.mechanisms[2 * g]);
            v.tmpl.mechanisms.push_back(all.mechanisms[2 * g + 1]);
        }
        if (v.tmpl.mechanisms.empty()) {
            Log::Info("Village: no ring gates: the spawn zone follows its players");
            return;
        }
        village = std::move(v);
        spawn.focus = sim::RegionWindowFocus(region);
        spawn.focus.x = village->centre.x;
        spawn.focus.z = village->centre.y;
        double far = 0.0;
        for (const glm::dvec3& m : village->middles) far = std::max(far, VillageDistance(glm::vec3(m)));
        Log::Info("Village: the spawn zone {} stays round ({:.1f}, {:.1f}): {} gates, {} doors, the farthest gate {:.0f} m out; in {:.0f} m, out {:.0f} m",
                  spawn.id, village->centre.x, village->centre.y, village->middles.size(), village->tmpl.mechanisms.size(), far, kVillageInMetres,
                  kVillageOutMetres);
    }

    void Server::Impl::StepVillage() {
        if (!village || village->built || Tick() % 10 != 0) return;
        Zone& spawn = SpawnZone();
        const voxel::World& w = spawn.simulation->World();
        // Every gate's chunk column must be loaded before its doors are made.
        for (const glm::dvec3& m : village->middles) {
            const glm::ivec3 c = voxel::VoxelToChunk(w.WorldToVoxel(m));
            for (int32_t y = w.WindowMinChunk().y; y < w.WindowMinChunk().y + w.WindowSize().y; ++y) {
                const voxel::CellState state = w.StateOf({c.x, y, c.z});
                if (state == voxel::CellState::Unloaded || state == voxel::CellState::Loading) return;
            }
        }
        ZoneScope scope(*this, spawn);
        sim::Simulation& sim = *zone->simulation;
        const std::vector<scene::Entity> made = sim::CreateTemplateMechanisms(sim, village->tmpl);
        std::vector<uint32_t> ids;
        uint32_t doors = 0;
        for (const scene::Entity e : made) {
            ids.push_back(e != scene::kNoEntity ? sim::Replicate(sim, e, false) : 0u);
            if (e != scene::kNoEntity) {
                zone->mechanisms.push_back(e);
                ++doors;
            }
        }
        for (size_t i = 0; i < made.size(); ++i)
            if (made[i] != scene::kNoEntity) EmitMechanismSpawn(ids[i], made[i]);
        stats.mechanisms += doors;
        village->built = true;
        Log::Info("Village: {} gate doors built in the spawn zone {} at tick {}", doors, spawn.id, Tick());
    }
}
