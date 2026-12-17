module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <optional>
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
        /// [tower-2d] A sliding slab's segments: j even slides it out at `phase + (j / 2) * period`, j odd back in `out` later.
        uint32_t SlabStart(const BuildingDoor& d, int64_t j) {
            return static_cast<uint32_t>(d.phaseTicks + (j / 2) * d.periodTicks + ((j & 1) != 0 ? d.outTicks : 0));
        }
        /// [trap-1] The pivot's axis index (MechanismDesc::axis) of a unit step along x or z.
        uint8_t AxisIndex(const glm::ivec3& a) { return static_cast<uint8_t>(a.x > 0 ? 0 : a.x < 0 ? 1 : a.z > 0 ? 4 : 5); }

        /// [trap-1] The traps of one site (voxel::LandTrapsOf) as mechanisms of the door set, keys kTrapKeyBase + si * 256 + k.
        void PlanTraps(std::vector<BuildingDoor>& out, const voxel::LandStructureSite& site, size_t si, float vs, const voxel::WorldMaterials& m) {
            const voxel::LandTraps traps = voxel::LandTrapsOf(site);
            uint32_t k = 0;
            const auto key = [&] { return kTrapKeyBase + static_cast<uint32_t>(si) * 256U + k++; };
            const uint8_t iron = m.iron != 0 ? m.iron : m.stone;
            const uint8_t wood = m.wood != 0 ? m.wood : m.planks;
            for (const voxel::LandTrapBlade& b : traps.blades) {
                const bool alongX = b.axis.x != 0;
                const int L = static_cast<int>(std::lround(b.head.x / vs)), T = static_cast<int>(std::lround(b.head.z / vs));
                const int headH = static_cast<int>(std::lround(b.head.y / vs)), H = static_cast<int>(std::lround((b.arm + b.head.y) / vs));
                if (L < 2 || T < 2 || headH < 1 || H <= headH || L > 254 || T > 254 || H > 255 || (L & 1) != 0 || (T & 1) != 0 || b.periodTicks < 8 ||
                    b.periodTicks % 4 != 0 || b.swing == 0 || b.swing >= 1024)
                    continue;
                const glm::ivec3 size = alongX ? glm::ivec3(L, H, T) : glm::ivec3(T, H, L);
                voxel::VoxelVolume volume(size);
                for (int a = 0; a < L; ++a)
                    for (int c = 0; c < T; ++c)
                        for (int y = 0; y < H; ++y) {
                            uint8_t id = 0;
                            if (y < headH) {
                                id = b.log ? wood : iron;
                            } else if (b.log) {
                                // A log hangs on two iron rods at its ends.
                                if ((a == 1 || a == L - 2) && (c == T / 2 - 1 || c == T / 2)) id = iron;
                            } else if ((a == L / 2 - 1 || a == L / 2) && (c == T / 2 - 1 || c == T / 2)) {
                                id = iron;   // the blade's arm
                            }
                            if (id == 0) continue;
                            if (alongX) volume.Set(a, y, c, id);
                            else volume.Set(c, y, a, id);
                        }
                const glm::ivec3 pivotVoxel(static_cast<int>(std::lround(b.pivot.x / vs)), static_cast<int>(std::lround(b.pivot.y / vs)),
                                            static_cast<int>(std::lround(b.pivot.z / vs)));
                const glm::ivec3 pivotInModel = alongX ? glm::ivec3(L / 2, H, T / 2) : glm::ivec3(T / 2, H, L / 2);
                BuildingDoor door;
                door.key = key();
                door.kind = site.kind;
                door.trap = TrapKind::Blade;
                door.middle = glm::dvec3(b.pivot);
                door.keepClear = 0.0;   // a ghost while it swings: never built into anyone
                door.periodTicks = b.periodTicks;
                door.phaseTicks = b.phaseTicks;
                door.outTicks = static_cast<uint16_t>(b.periodTicks / 2);
                // The hazard line under the bottom of the swing, along the way +p swings: the pivot's axis turned a quarter
                // about the down vector (axis x down: n x (0, -1, 0) = (n.z, 0, -n.x)).
                const glm::dvec3 toward(static_cast<double>(b.axis.z), 0.0, -static_cast<double>(b.axis.x));
                const glm::dvec3 under(b.pivot.x, b.floor, b.pivot.z);
                door.hazardA = voxel::MetresToQ(under - toward * static_cast<double>(b.spanHalf), vs);
                door.hazardB = voxel::MetresToQ(under + toward * static_cast<double>(b.spanHalf), vs);
                door.hazardRadiusQ = static_cast<uint16_t>(std::lround(b.radius * 16.0f / vs));
                TemplateMechanism& t = door.leaf;
                t.model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, b.log ? "swinging log" : "swinging blade");
                t.spawnVoxel = pivotVoxel - pivotInModel;
                t.desc.kind = scene::MechanismKind::Blade;
                t.desc.flags = 0;
                t.desc.pivotQ = pivotInModel * 16;
                t.desc.axis = AxisIndex(b.axis);
                t.desc.minPos = static_cast<int16_t>(-static_cast<int>(b.swing));
                t.desc.maxPos = static_cast<int16_t>(b.swing);
                t.desc.openTicks = t.desc.closeTicks = door.outTicks;
                t.desc.useBox = t.desc.blockBox = t.desc.hingeBox = {glm::ivec3(0), size};
                t.desc.pushAxis = 2;
                t.desc.anchorCount = 0;
                out.push_back(std::move(door));
            }
            for (const voxel::LandTrapCrumble& c : traps.crumbles) {
                const glm::ivec3 lo(EdgeOf(c.box.min.x, vs), EdgeOf(c.box.min.y, vs), EdgeOf(c.box.min.z, vs));
                const glm::ivec3 hi(EdgeOf(c.box.max.x, vs), EdgeOf(c.box.max.y, vs), EdgeOf(c.box.max.z, vs));
                const glm::ivec3 size = hi - lo;
                const int drop = static_cast<int>(std::lround(c.drop / vs));
                if (glm::any(glm::lessThan(size, glm::ivec3(1))) || glm::any(glm::greaterThan(size, glm::ivec3(255))) || drop < 2 || drop > 255) continue;
                voxel::VoxelVolume volume(size);
                const uint8_t stone = m.tuff != 0 ? m.tuff : m.stoneDark != 0 ? m.stoneDark : m.stone;
                const uint8_t crack = m.stoneDark != 0 ? m.stoneDark : stone;
                for (int z = 0; z < size.z; ++z)
                    for (int y = 0; y < size.y; ++y)
                        for (int x = 0; x < size.x; ++x) {
                            // Dark seams on the top every 4 voxels: the block reads as cracked stone.
                            const bool seam = y == size.y - 1 && ((x + z) % 4 == 0 || (x - z + 64) % 5 == 0);
                            volume.Set(x, y, z, seam ? crack : stone);
                        }
                BuildingDoor door;
                door.key = key();
                door.kind = site.kind;
                door.trap = TrapKind::Crumble;
                door.middle = glm::dvec3(0.5f * (c.box.min + c.box.max));
                door.middle.y = c.box.max.y;
                door.keepClear = kDoorKeepClearMin;
                door.topMin = c.box.min;
                door.topMax = c.box.max;
                TemplateMechanism& t = door.leaf;
                t.model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "crumbling block");
                t.spawnVoxel = lo;
                t.desc.kind = scene::MechanismKind::Drop;
                t.desc.flags = 0;
                t.desc.axis = 3;   // p grows down
                t.desc.minPos = 0;
                t.desc.maxPos = static_cast<int16_t>(drop * 16);
                t.desc.openTicks = kCrumbleFallTicks;
                t.desc.closeTicks = kCrumbleRiseTicks;
                t.desc.autoReturnTicks = kCrumbleDownTicks;
                t.desc.useBox = t.desc.blockBox = t.desc.hingeBox = {glm::ivec3(0), size};
                t.desc.pushAxis = 2;
                t.desc.anchorCount = 0;
                out.push_back(std::move(door));
            }
        }

        /// [phys-6] The lifts of one site, keys kLiftKeyBase + si * 8 + k.
        void PlanLifts(std::vector<BuildingDoor>& out, const voxel::LandStructureSite& site, size_t si, float vs, const voxel::WorldMaterials& m) {
            for (size_t k = 0; k < site.lifts.size() && k < 8; ++k) {
                const voxel::LandLift& lift = site.lifts[k];
                const glm::ivec3 lo(EdgeOf(lift.min.x, vs), EdgeOf(lift.min.y, vs), EdgeOf(lift.min.z, vs));
                const glm::ivec3 hi(EdgeOf(lift.max.x, vs), EdgeOf(lift.max.y, vs), EdgeOf(lift.max.z, vs));
                const glm::ivec3 size = hi - lo;
                const int travel = EdgeOf(lift.max.y + lift.travel, vs) - hi.y;
                if (glm::any(glm::lessThan(size, glm::ivec3(1))) || glm::any(glm::greaterThan(size, glm::ivec3(255))) || travel < 1 || travel > 255)
                    continue;
                voxel::VoxelVolume volume(size);
                for (int z = 0; z < size.z; ++z)
                    for (int y = 0; y < size.y; ++y)
                        for (int x = 0; x < size.x; ++x) {
                            const bool rim = x == 0 || z == 0 || x == size.x - 1 || z == size.z - 1;
                            volume.Set(x, y, z, rim && m.iron != 0 ? m.iron : y == size.y - 1 ? m.planks : m.wood);
                        }
                BuildingDoor door;
                door.key = kLiftKeyBase + static_cast<uint32_t>(si) * 8U + static_cast<uint32_t>(k);
                door.kind = site.kind;
                door.trap = TrapKind::Lift;
                door.middle = glm::dvec3(0.5f * (lift.min + lift.max));
                door.middle.y = lift.max.y;
                door.keepClear = std::max(kDoorKeepClearMin, 0.5 * std::max(size.x, size.z) * static_cast<double>(vs) + kDoorKeepClearMargin);
                TemplateMechanism& t = door.leaf;
                t.model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "lift");
                t.spawnVoxel = lo;
                t.desc.kind = scene::MechanismKind::Portcullis;
                t.desc.flags = scene::MechanismDesc_Warded | scene::MechanismDesc_Rideable;
                t.desc.axis = 2;
                t.desc.minPos = 0;
                t.desc.maxPos = static_cast<int16_t>(travel * 16);
                // kEaseSmooth peaks at 1.5 times the mean: 1.5 * range * 60 / ticks.
                t.desc.openTicks = t.desc.closeTicks = static_cast<uint16_t>((travel * 16 * 90 + kLiftSpeedQ - 1) / kLiftSpeedQ);
                t.desc.useBox = t.desc.blockBox = t.desc.hingeBox = {glm::ivec3(0), size};
                t.desc.pushAxis = AxisIndex(glm::ivec3(lift.out.x, 0, lift.out.y));
                t.desc.anchorCount = 0;
                door.outTicks = static_cast<uint16_t>(t.desc.openTicks + kLiftWaitTicks);
                door.periodTicks = static_cast<uint16_t>(2 * door.outTicks);
                out.push_back(std::move(door));
            }
        }

        /// The newest segment that starts at or before `tick`, -1 before the first.
        int64_t SlabSegmentAt(const BuildingDoor& d, int64_t tick) {
            if (d.periodTicks == 0 || tick < d.phaseTicks) return -1;
            const int64_t t = tick - d.phaseTicks, n = t / d.periodTicks;
            return 2 * n + (t - n * d.periodTicks >= d.outTicks ? 1 : 0);
        }
    }

    std::vector<BuildingDoor> PlanBuildingDoors(const voxel::LandStructures& structures, float voxelSize, const voxel::WorldMaterials& m) {
        std::vector<BuildingDoor> out;
        const float vs = voxelSize;
        for (size_t si = 0; si < structures.sites.size(); ++si) {
            const voxel::LandStructureSite& site = structures.sites[si];
            PlanTraps(out, site, si, vs, m);
            PlanLifts(out, site, si, vs, m);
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
            if (site.kind != voxel::LandStructureKind::SummitTower) continue;
            // [tower-2d] The summit tower's sliding slabs: granite slabs that slide out of the wall into the stair and back.
            const voxel::SummitTowerCourse course = voxel::SummitTowerCourseOf(site);
            for (size_t k = 0; k < course.slabs.size() && k < 8; ++k) {
                const voxel::SummitTowerSlab& slab = course.slabs[k];
                const glm::ivec3 lo(EdgeOf(slab.box.min.x, vs), EdgeOf(slab.box.min.y, vs), EdgeOf(slab.box.min.z, vs));
                const glm::ivec3 hi(EdgeOf(slab.box.max.x, vs), EdgeOf(slab.box.max.y, vs), EdgeOf(slab.box.max.z, vs));
                const glm::ivec3 size = hi - lo;
                const int travel = static_cast<int>(std::lround(slab.travel / vs));
                if (glm::any(glm::lessThan(size, glm::ivec3(1))) || glm::any(glm::greaterThan(size, glm::ivec3(255))) || travel < 1 || travel > 255)
                    continue;
                voxel::VoxelVolume volume(size);
                const uint8_t granite = m.granite != 0 ? m.granite : m.stone;
                for (int z = 0; z < size.z; ++z)
                    for (int y = 0; y < size.y; ++y)
                        for (int x = 0; x < size.x; ++x) volume.Set(x, y, z, granite);
                BuildingDoor door;
                door.key = static_cast<uint32_t>(si) * 8U + static_cast<uint32_t>(k);
                door.kind = site.kind;
                door.middle = glm::dvec3(0.5f * (slab.box.min + slab.box.max));
                door.middle.y = slab.box.max.y;
                door.keepClear = kDoorKeepClearMin;
                door.trap = TrapKind::Slab;
                door.periodTicks = voxel::kTowerSlabPeriod;
                door.phaseTicks = slab.phaseTicks;
                door.outTicks = slab.outTicks;
                TemplateMechanism& t = door.leaf;
                t.model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "tower slab");
                t.spawnVoxel = lo + slab.inward * travel;   // p = 0: in the wall's slot
                t.desc.kind = scene::MechanismKind::Portcullis;
                t.desc.flags = 0;
                const glm::ivec3 outward = -slab.inward;
                t.desc.axis = static_cast<uint8_t>(outward.x > 0 ? 0 : outward.x < 0 ? 1 : outward.z > 0 ? 4 : 5);
                t.desc.minPos = 0;
                t.desc.maxPos = static_cast<int16_t>(travel * 16);
                t.desc.openTicks = voxel::kTowerSlabSlideOut;
                t.desc.closeTicks = voxel::kTowerSlabSlideIn;
                t.desc.useBox = t.desc.blockBox = t.desc.hingeBox = {glm::ivec3(0), size};
                t.desc.pushAxis = 2;   // a player caught as it comes out goes up or down, never into the wall
                t.desc.anchorCount = 0;
                out.push_back(std::move(door));
            }
            // The roof seal: a slab of bedrock in the last stair's portal. Open, it lies in the stone under the portal, its top
            // a voxel under the floor: that stone stays, so there is no hole before the slab is built.
            const glm::vec3 a = glm::min(course.arena.portal.min, course.arena.portal.max), b = glm::max(course.arena.portal.min, course.arena.portal.max);
            const glm::ivec3 lo(EdgeOf(a.x, vs), EdgeOf(a.y, vs), EdgeOf(a.z, vs)), hi(EdgeOf(b.x, vs), EdgeOf(b.y, vs), EdgeOf(b.z, vs));
            const glm::ivec3 size = hi - lo;
            if (glm::any(glm::lessThan(size, glm::ivec3(2))) || glm::any(glm::greaterThan(size, glm::ivec3(127)))) continue;
            voxel::VoxelVolume volume(size);
            const uint8_t stone = m.bedrock != 0 ? m.bedrock : m.stone;
            for (int z = 0; z < size.z; ++z)
                for (int y = 0; y < size.y; ++y)
                    for (int x = 0; x < size.x; ++x) volume.Set(x, y, z, stone);
            BuildingDoor seal;
            seal.key = kTrapKeyBase + static_cast<uint32_t>(si) * 256U + kRoofSealTrap;
            seal.kind = site.kind;
            seal.trap = TrapKind::Seal;
            seal.middle = glm::dvec3(0.5f * (a.x + b.x), a.y, 0.5f * (a.z + b.z));
            seal.keepClear = 0.0;   // it is built open, under the floor
            TemplateMechanism& t = seal.leaf;
            t.model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "roof seal");
            t.spawnVoxel = lo;
            t.desc.kind = scene::MechanismKind::Seal;
            t.desc.flags = 0;
            t.desc.axis = 3;   // p grows down
            t.desc.minPos = 0;
            t.desc.maxPos = static_cast<int16_t>((size.y + 1) * 16);
            t.desc.openTicks = t.desc.closeTicks = kRoofSealTicks;
            t.desc.useBox = t.desc.blockBox = t.desc.hingeBox = {glm::ivec3(0), size};
            t.desc.pushAxis = size.x < size.z ? 0 : 4;   // out of the doorway
            t.desc.anchorCount = 0;
            t.initialPos = t.desc.maxPos;
            out.push_back(std::move(seal));
        }
        return out;
    }

    std::optional<MechanismChange> DoorSet::DriveSeal(Simulation& simulation, uint32_t key, bool shut, uint32_t start) {
        const auto it = m_Live.find(key);
        scene::Mechanism* m = it == m_Live.end() ? nullptr : simulation.Scene().TryGet<scene::Mechanism>(it->second);
        if (m == nullptr || m->track.count == 0) return std::nullopt;
        const int16_t target = shut ? m->desc.minPos : m->desc.maxPos;
        if (m->track.Newest().targetPos == target) return std::nullopt;
        MechanismSegment seg;
        seg.startTick = std::max(start, m->track.Newest().startTick + 1);
        seg.startPos = PositionAt(*m, seg.startTick);
        seg.targetPos = target;
        seg.durationTicks = SegmentDuration(seg.startPos, target, m->desc);
        PushSegment(m->track, seg);
        return MechanismChange{it->second, seg};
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
        // Every chunk of a leaf's box (the closed leaf and its swing, within one voxel of a quarter turn's reach; a lift's way).
        const auto loaded = [&world](const TemplateMechanism& t) {
            glm::ivec3 size = t.model->Size();
            const int reach = std::max(size.x, size.z);
            if ((t.desc.flags & scene::MechanismDesc_Rideable) != 0) size.y += t.desc.maxPos / 16;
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

        // [tower-2d] The live sliding slabs' next segment, kSlabLeadTicks ahead of its start (a server sends it).
        const auto drive = [&](scene::Entity e, const BuildingDoor& door, bool emit) {
            scene::Mechanism* mech = scene.TryGet<scene::Mechanism>(e);
            if (door.periodTicks == 0 || !mech || mech->track.count == 0) return;
            const int64_t j = SlabSegmentAt(door, static_cast<int64_t>(tick) + kSlabLeadTicks);
            if (j < 0) return;
            const uint32_t start = SlabStart(door, j);
            if (mech->track.Newest().startTick >= start) return;
            MechanismSegment seg;
            seg.startTick = start;
            seg.startPos = PositionAt(*mech, start);
            seg.targetPos = (j & 1) == 0 ? mech->desc.maxPos : mech->desc.minPos;
            seg.durationTicks = SegmentDuration(seg.startPos, seg.targetPos, mech->desc);
            seg.flags = 0;
            PushSegment(mech->track, seg);
            if (emit) result.moves.push_back({e, seg});
        };
        for (const auto& [key, e] : m_Live)
            if (const BuildingDoor* door = Find(key)) drive(e, *door, true);

        // [trap-1] A crumbling block at rest in its place with feet on its top sags (the tell), then falls; its
        // auto-return brings it back. The segments go kCrumbleLeadTicks ahead (a server sends them).
        for (const auto& [key, e] : m_Live) {
            const BuildingDoor* door = Find(key);
            scene::Mechanism* mech = door && door->trap == TrapKind::Crumble ? scene.TryGet<scene::Mechanism>(e) : nullptr;
            if (!mech || mech->track.count == 0 || mech->track.Newest().startTick > tick || IsMoving(*mech, tick) ||
                PositionAt(*mech, tick) != mech->desc.minPos)
                continue;
            bool stood = false;
            constexpr float kEdge = 0.2f;   // a capsule standing on the block's edge
            for (const glm::dvec3& f : players) {
                const glm::vec3 p(f);
                stood = stood || (p.x >= door->topMin.x - kEdge && p.x <= door->topMax.x + kEdge && p.z >= door->topMin.z - kEdge &&
                                  p.z <= door->topMax.z + kEdge && p.y >= door->topMax.y - 0.1f && p.y <= door->topMax.y + 0.35f);
            }
            if (!stood) continue;
            MechanismSegment sag;
            sag.startTick = tick + kCrumbleLeadTicks;
            sag.startPos = mech->desc.minPos;
            sag.targetPos = static_cast<int16_t>(mech->desc.minPos + kDropSagQ / 2);
            sag.durationTicks = kCrumbleSagTicks;
            MechanismSegment fall;
            fall.startTick = sag.startTick + sag.durationTicks;
            fall.startPos = sag.targetPos;
            fall.targetPos = mech->desc.maxPos;
            fall.durationTicks = kCrumbleFallTicks;
            PushSegment(mech->track, sag);
            PushSegment(mech->track, fall);
            result.moves.push_back({e, sag});
            result.moves.push_back({e, fall});
            ++result.crumbled;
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
            // A sliding slab starts where its cycle has it now (its segment under way at the build: its end).
            if (door.periodTicks > 0) {
                const int64_t j = SlabSegmentAt(door, static_cast<int64_t>(tick));
                one.mechanisms.back().initialPos = j >= 0 && (j & 1) == 0 ? desc.maxPos : desc.minPos;
            }
            if (desc.anchorCount == 2 && world.GetVoxel(desc.anchors[0]) == 0 && world.GetVoxel(desc.anchors[1]) == 0) desc.anchorCount = 0;
            const std::vector<scene::Entity> e = CreateTemplateMechanisms(simulation, one);
            if (e.empty() || e.front() == scene::kNoEntity) continue;
            m_Live[key] = e.front();
            result.built.emplace_back(key, e.front());
            drive(e.front(), door, false);   // its spawn carries the segment
            ++made;
        }
        return result;
    }
}
