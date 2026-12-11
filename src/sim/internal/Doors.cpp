module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <span>
#include <set>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.core;
import vortex.voxel;
import vortex.scene;

// The open world's building doors (engine/docs/design/mechanisms.md "Building doors").
namespace vortex::sim {

    namespace {
        /// The plan's voxel edge of a metre value (FortEdgeOf: the record's [min, max) bounds use it).
        int EdgeOf(float metres, float vs) { return static_cast<int>(std::ceil(metres / vs - 0.5f)); }

        uint32_t Mix(uint32_t h) {
            h ^= h >> 16;
            h *= 0x7feb352dU;
            h ^= h >> 15;
            h *= 0x846ca68bU;
            h ^= h >> 16;
            return h;
        }

        bool IsRuin(voxel::LandStructureKind kind) {
            using K = voxel::LandStructureKind;
            return kind == K::Farmstead || kind == K::BurnedRow || kind == K::TowerStump || kind == K::RuinedHall;
        }

        double Flat(const glm::dvec3& a, const glm::dvec3& b) {
            const double dx = a.x - b.x, dz = a.z - b.z;
            return std::sqrt(dx * dx + dz * dz);
        }
    }

    std::vector<BuildingDoor> PlanBuildingDoors(const voxel::LandStructures& structures, float voxelSize, const voxel::WorldMaterials& m) {
        std::vector<BuildingDoor> out;
        const float vs = voxelSize;
        for (size_t si = 0; si < structures.sites.size(); ++si) {
            const voxel::LandStructureSite& site = structures.sites[si];
            // A puzzle site's doorways stay open (structures.md "The types": the front shows the puzzle, the vault door is the
            // Seal's place).
            if (site.group == voxel::LandStructureGroup::Dungeon || site.group == voxel::LandStructureGroup::Puzzle ||
                site.kind == voxel::LandStructureKind::VillageWall)
                continue;
            for (size_t oi = 0; oi < site.plan.openings.size() && oi < 8; ++oi) {
                const voxel::FortOpening& o = site.plan.openings[oi];
                // The land structures' walls run along x or z (quarter turns): the leaf runs along the larger component.
                const bool alongX = std::abs(o.across.x) >= std::abs(o.across.y);
                const float a0 = alongX ? o.at.x - std::abs(o.across.x) * o.half : o.at.y - std::abs(o.across.y) * o.half;
                const float a1 = alongX ? o.at.x + std::abs(o.across.x) * o.half : o.at.y + std::abs(o.across.y) * o.half;
                const int lo = EdgeOf(a0, vs), hi = EdgeOf(a1, vs);
                const int width = hi - lo;
                const int y0 = EdgeOf(o.sill, vs), height = EdgeOf(o.head, vs) - y0;
                if (width < 2 || height < 2 || width > 255 || height > 255) continue;
                // The leaf stands in the middle of the wall (the voxel row that holds it).
                const int through = static_cast<int>(std::floor((alongX ? o.at.y : o.at.x) / vs));
                const uint32_t h = Mix(static_cast<uint32_t>(lo) * 73856093U ^ static_cast<uint32_t>(through) * 19349663U ^ static_cast<uint32_t>(y0) * 83492791U ^
                                       static_cast<uint32_t>(si) * 2654435761U);
                if (IsRuin(site.kind) && (h >> 8) % 4 == 0) continue;   // a ruin lost the door of one doorway in 4
                const bool hingeHigh = (h & 1U) != 0;                     // the hinge jamb: the low or the high end
                const glm::ivec3 size = alongX ? glm::ivec3(width, height, 1) : glm::ivec3(1, height, width);
                const int hingeIndex = hingeHigh ? width - 1 : 0;
                voxel::VoxelVolume volume(size);
                for (int a = 0; a < width; ++a)
                    for (int y = 0; y < height; ++y) {
                        const bool stile = a == hingeIndex || a == width - 1 - hingeIndex;
                        const bool rail = y == 1 || y == height - 2 || y == height / 2;
                        const uint8_t id = stile || rail ? m.wood : m.planks;
                        if (alongX) volume.Set(a, y, 0, id);
                        else volume.Set(0, y, a, id);
                    }
                BuildingDoor door;
                door.key = static_cast<uint32_t>(si) * 8U + static_cast<uint32_t>(oi);
                door.kind = site.kind;
                door.middle = glm::dvec3(o.at.x, o.sill, o.at.y);
                door.keepClear = std::max(kDoorKeepClearMin, 0.5 * width * static_cast<double>(vs) + kDoorKeepClearMargin);
                TemplateMechanism& t = door.leaf;
                t.model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "building door");
                t.spawnVoxel = alongX ? glm::ivec3(lo, y0, through) : glm::ivec3(through, y0, lo);
                t.desc.kind = scene::MechanismKind::Door;
                t.desc.flags = scene::MechanismDesc_Usable;
                const glm::ivec3 hinge = alongX ? glm::ivec3(hingeIndex, 0, 0) : glm::ivec3(0, 0, hingeIndex);
                t.desc.pivotQ = {hinge.x * 16 + 8, 0, hinge.z * 16 + 8};
                t.desc.axis = 2;
                t.desc.minPos = -1024;
                t.desc.maxPos = 1024;
                t.desc.openTicks = t.desc.closeTicks = 36;   // 0.6 s per quarter turn (the Door kind's speed)
                t.desc.useBox = t.desc.blockBox = {glm::ivec3(0), size};
                t.desc.hingeBox = {hinge, hinge + glm::ivec3(1, size.y, 1)};
                t.desc.pushAxis = alongX ? 4 : 0;   // the leaf's normal
                // The hinge rests in the jamb beside it, near the sill and near the head: when fire or a blast leaves both
                // voxels air, the door is freed (sim::StepMechanisms, anchors) and the set forgets it, never left in the air.
                const int jamb = hingeHigh ? hi : lo - 1;
                const auto jambVoxel = [&](int y) { return alongX ? glm::ivec3(jamb, y, through) : glm::ivec3(through, y, jamb); };
                t.desc.anchorCount = 2;
                t.desc.anchors = {jambVoxel(y0 + 1), jambVoxel(y0 + height - 2)};
                out.push_back(std::move(door));
            }
        }
        return out;
    }

    DoorSet::DoorSet(std::shared_ptr<const std::vector<BuildingDoor>> plan, DoorBudget budget) : m_Plan(std::move(plan)), m_Budget(budget) {
        if (m_Plan)
            for (size_t i = 0; i < m_Plan->size(); ++i) m_Index[(*m_Plan)[i].key] = i;
    }

    const BuildingDoor* DoorSet::Find(uint32_t key) const {
        const auto it = m_Index.find(key);
        return it == m_Index.end() ? nullptr : &(*m_Plan)[it->second];
    }

    DoorStepResult DoorSet::Step(Simulation& simulation, std::span<const glm::dvec3> players, const std::set<uint32_t>* brokenKeys) {
        DoorStepResult result;
        if (!Planned()) return result;
        const std::set<uint32_t>& broken = brokenKeys ? *brokenKeys : m_Broken;
        scene::Scene& scene = simulation.Scene();
        const voxel::World& world = simulation.World();
        const uint32_t tick = simulation.Tick();
        const auto nearest = [&players](const glm::dvec3& p) {
            double best = 1.0e30;
            for (const glm::dvec3& f : players) best = std::min(best, Flat(p, f));
            return best;
        };
        // Every chunk of a leaf's box (the closed leaf and its swing, within one voxel of a quarter turn's reach).
        const auto loaded = [&world](const TemplateMechanism& t) {
            const glm::ivec3 size = t.model->Size();
            const int reach = std::max(size.x, size.z);
            const glm::ivec3 lo = voxel::VoxelToChunk(t.spawnVoxel - glm::ivec3(reach, 0, reach));
            const glm::ivec3 hi = voxel::VoxelToChunk(t.spawnVoxel + glm::ivec3(reach, size.y, reach));
            for (int x = lo.x; x <= hi.x; ++x)
                for (int y = lo.y; y <= hi.y; ++y)
                    for (int z = lo.z; z <= hi.z; ++z) {
                        const voxel::CellState state = world.StateOf({x, y, z});
                        if (state == voxel::CellState::Unloaded || state == voxel::CellState::Loading) return false;
                    }
            return true;
        };
        const auto atRest = [&scene, tick](scene::Entity e) {
            const scene::Mechanism* mech = scene.TryGet<scene::Mechanism>(e);
            return mech && !IsMoving(*mech, tick);
        };

        // 1 and 2: the lost doors, then the far ones.
        std::vector<std::pair<double, uint32_t>> live;   // distance, key
        for (auto it = m_Live.begin(); it != m_Live.end();) {
            const scene::Mechanism* mech = scene.IsValid(it->second) ? scene.TryGet<scene::Mechanism>(it->second) : nullptr;
            const bool lost = !mech || mech->track.count == 0 ||
                              (mech->track.Newest().flags & (scene::MechanismFlag_Freed | scene::MechanismFlag_Broken)) != 0;
            if (lost) {
                result.lost.push_back(it->first);
                if (!brokenKeys) m_Broken.insert(it->first);
                it = m_Live.erase(it);
                continue;
            }
            const BuildingDoor* door = Find(it->first);
            const double d = door ? nearest(door->middle) : 1.0e30;
            if (!door || d > m_Budget.dropMetres || !loaded(door->leaf)) {
                Despawn(simulation, it->second, scene::DespawnReason::Destroyed);
                ++result.dropped;
                it = m_Live.erase(it);
                continue;
            }
            live.emplace_back(d, it->first);
            ++it;
        }

        // 3. The candidates, nearest first.
        if (players.empty()) return result;
        std::vector<std::pair<double, uint32_t>> wanted;
        for (const BuildingDoor& door : *m_Plan) {
            if (m_Live.contains(door.key) || broken.contains(door.key)) continue;
            if (std::ranges::find(result.lost, door.key) != result.lost.end()) continue;   // lost in this step: the caller marks it broken after
            const double d = nearest(door.middle);
            if (d <= m_Budget.buildMetres) wanted.emplace_back(d, door.key);
        }
        std::sort(wanted.begin(), wanted.end());
        std::sort(live.begin(), live.end());
        uint32_t made = 0;
        for (const auto& [d, key] : wanted) {
            if (made >= m_Budget.buildsPerStep) break;
            const BuildingDoor& door = *Find(key);
            // A player in the doorway (within the door's keepClear of its middle) would stand inside the new leaf: it waits.
            if (d < door.keepClear || !loaded(door.leaf)) continue;
            if (m_Live.size() >= m_Budget.maxLive) {
                // The budget is full: the farthest live door gives way if it is past the build distance, at rest and
                // farther than this one.
                if (live.empty()) break;
                const auto [farD, farKey] = live.back();
                const scene::Entity farEntity = m_Live.at(farKey);
                if (farD <= m_Budget.buildMetres || farD <= d || !atRest(farEntity)) break;
                Despawn(simulation, farEntity, scene::DespawnReason::Destroyed);
                m_Live.erase(farKey);
                live.pop_back();
                ++result.dropped;
            }
            // A model of its own: a model bakes into one simulation's chunk store, and the plan is shared by every
            // simulation (every sim zone) and by every build of the door.
            RegionTemplate one;
            one.mechanisms.push_back(door.leaf);
            const voxel::VoxelModel& shared = *door.leaf.model;
            one.mechanisms.back().model = std::make_shared<voxel::VoxelModel>(shared.Volume(), shared.Palette(), shared.Name());
            // A doorway with no solid jamb (a ruin's gap, a test field) gives the hinge nothing to rest in: no anchors, or
            // the door would be freed at once.
            scene::MechanismDesc& desc = one.mechanisms.back().desc;
            if (desc.anchorCount == 2 && world.GetVoxel(desc.anchors[0]) == 0 && world.GetVoxel(desc.anchors[1]) == 0) desc.anchorCount = 0;
            const std::vector<scene::Entity> e = CreateTemplateMechanisms(simulation, one);
            if (e.empty() || e.front() == scene::kNoEntity) continue;
            m_Live[key] = e.front();
            result.built.emplace_back(key, e.front());
            ++made;
        }
        return result;
    }
}
