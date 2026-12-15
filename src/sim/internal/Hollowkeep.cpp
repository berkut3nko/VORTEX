module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <tuple>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.voxel;
import vortex.scene;

// Hollowkeep on the baked map (engine/docs/design/fortress.md): the land generator stamps the castle's voxels from
// `voxel::PlanFort`; this template adds what is not voxels: the portcullis and the guardroom's lever, the lights, the
// movable props, the spawn.

namespace vortex::sim {

    namespace {
        /// The voxels the land generator makes (the castle stamped in), chunk by chunk as they are asked for.
        class GeneratedVoxels {
        public:
            explicit GeneratedVoxels(std::shared_ptr<voxel::IWorldGenerator> generator) : m_Generator(std::move(generator)) {}

            uint8_t At(const glm::ivec3& v) {
                const glm::ivec3 c(FloorDiv(v.x), FloorDiv(v.y), FloorDiv(v.z));
                const auto key = std::make_tuple(c.x, c.y, c.z);
                auto it = m_Chunks.find(key);
                if (it == m_Chunks.end()) {
                    Entry e;
                    e.chunk = std::make_unique<voxel::Chunk>();
                    e.content = m_Generator->Generate(c, *e.chunk);
                    it = m_Chunks.emplace(key, std::move(e)).first;
                }
                const Entry& e = it->second;
                if (e.content.kind != voxel::ChunkKind::Dense) return e.content.uniformId;
                const glm::ivec3 l = v - c * voxel::kChunkSize;
                return e.chunk->ids[voxel::Chunk::VoxelIndex(l.x, l.y, l.z)];
            }

        private:
            static int FloorDiv(int a) { return a >= 0 ? a / voxel::kChunkSize : -((-a + voxel::kChunkSize - 1) / voxel::kChunkSize); }
            struct Entry {
                std::unique_ptr<voxel::Chunk> chunk;
                voxel::ChunkContent content;
            };
            std::shared_ptr<voxel::IWorldGenerator> m_Generator;
            std::map<std::tuple<int, int, int>, Entry> m_Chunks;
        };

        /// A prop's model along x (fortress.md "Movable props"), at the land's voxel size.
        voxel::VoxelVolume PropVolume(voxel::FortProp kind, const voxel::WorldMaterials& m, float vs) {
            const auto V = [vs](float metres) { return std::max(1, int(std::lround(metres / vs))); };
            switch (kind) {
            case voxel::FortProp::Plank: {
                voxel::VoxelVolume v(glm::ivec3(V(2.0f), 1, V(0.25f)));
                v.FillBox(glm::ivec3(0), v.Size(), m.planks);
                return v;
            }
            case voxel::FortProp::Beam: {
                voxel::VoxelVolume v(glm::ivec3(V(2.5f), V(0.25f), V(0.25f)));
                v.FillBox(glm::ivec3(0), v.Size(), m.wood);
                return v;
            }
            case voxel::FortProp::Ladder: {
                // 2 rails and a rung every 0.375 m, lying flat.
                const glm::ivec3 size(V(3.0f), 1, V(0.5f));
                voxel::VoxelVolume v(size);
                for (int x = 0; x < size.x; ++x)
                    for (int z = 0; z < size.z; ++z)
                        if (z == 0 || z == size.z - 1 || x % V(0.375f) == 0) v.Set(x, 0, z, m.wood);
                return v;
            }
            case voxel::FortProp::Crate: {
                const glm::ivec3 size(V(0.75f));
                voxel::VoxelVolume v(size);
                for (int z = 0; z < size.z; ++z)
                    for (int y = 0; y < size.y; ++y)
                        for (int x = 0; x < size.x; ++x) {
                            const int edges = int(x == 0 || x == size.x - 1) + int(y == 0 || y == size.y - 1) + int(z == 0 || z == size.z - 1);
                            v.Set(x, y, z, edges >= 2 ? m.wood : m.planks);
                        }
                return v;
            }
            case voxel::FortProp::Barrel: {
                const glm::ivec3 size(V(0.625f), V(0.875f), V(0.625f));
                voxel::VoxelVolume v(size);
                const float r = 0.5f * float(size.x);
                for (int z = 0; z < size.z; ++z)
                    for (int y = 0; y < size.y; ++y)
                        for (int x = 0; x < size.x; ++x) {
                            const float dx = float(x) + 0.5f - r, dz = float(z) + 0.5f - r;
                            if (dx * dx + dz * dz > r * r) continue;
                            v.Set(x, y, z, y == 1 || y == size.y - 2 ? m.iron : m.wood);   // 2 iron hoops
                        }
                return v;
            }
            case voxel::FortProp::Table: {
                // A plank top 0.8 m up on 4 legs.
                const glm::ivec3 size(V(2.5f), V(0.8f), V(0.875f));
                voxel::VoxelVolume v(size);
                v.FillBox(glm::ivec3(0, size.y - 1, 0), size, m.planks);
                for (const int x : {1, size.x - 2})
                    for (const int z : {1, size.z - 2}) v.FillBox(glm::ivec3(x, 0, z), glm::ivec3(x + 1, size.y - 1, z + 1), m.wood);
                return v;
            }
            case voxel::FortProp::Cart:
            case voxel::FortProp::HayWagon: {
                // A plank bed with low sides on 2 wheels; the hay wagon carries a load of hay.
                const bool hay = kind == voxel::FortProp::HayWagon;
                const glm::ivec3 size(V(2.0f), V(hay ? 1.75f : 0.875f), V(1.25f));
                voxel::VoxelVolume v(size);
                const int bed = V(0.375f), rim = V(0.75f), wheelR = V(0.375f), hub = size.x / 2;
                for (int z = 1; z < size.z - 1; ++z)
                    for (int x = 0; x < size.x; ++x) {
                        v.Set(x, bed, z, m.planks);
                        const bool side = x == 0 || x == size.x - 1 || z == 1 || z == size.z - 2;
                        for (int y = bed + 1; y <= rim && y < size.y; ++y)
                            if (side) v.Set(x, y, z, m.planks);
                            else if (hay) v.Set(x, y, z, m.thatch);
                        if (hay)
                            for (int y = rim + 1; y < size.y; ++y)
                                if (x > 0 && x < size.x - 1) v.Set(x, y, z, m.thatch);
                    }
                // A leg under the front end: parked on it and the wheels, it cannot tip onto its bed.
                for (int z = size.z / 2 - 1; z <= size.z / 2; ++z)
                    for (int y = 0; y < bed; ++y) v.Set(1, y, z, m.wood);
                for (const int z : {0, size.z - 1})
                    for (int y = 0; y <= 2 * wheelR && y < size.y; ++y)
                        for (int x = hub - wheelR; x <= hub + wheelR; ++x) {
                            const int dx = x - hub, dy = y - wheelR;
                            if (x >= 0 && x < size.x && dx * dx + dy * dy <= wheelR * wheelR) v.Set(x, y, z, m.wood);
                        }
                return v;
            }
            }
            return voxel::VoxelVolume(glm::ivec3(1));
        }

        /// The same model turned a quarter about +y (its x along z).
        voxel::VoxelVolume AlongZ(const voxel::VoxelVolume& a) {
            const glm::ivec3 s = a.Size();
            voxel::VoxelVolume b(glm::ivec3(s.z, s.y, s.x));
            for (int z = 0; z < s.z; ++z)
                for (int y = 0; y < s.y; ++y)
                    for (int x = 0; x < s.x; ++x) b.Set(z, y, x, a.Get(x, y, z));
            return b;
        }
    }

    RegionTemplate HollowkeepTemplate(const voxel::LandMap& map, const voxel::LandGeneratorSettings& land) {
        RegionTemplate t;
        const voxel::FortPlan plan = voxel::PlanFort(map, land);
        if (!plan.placed) {
            t.sited = false;
            return t;
        }
        const voxel::WorldMaterials& m = land.materials;
        const float vs = land.voxelSize;
        const auto V = [vs](float metres) { return int(std::floor(metres / vs)); };
        const bool alongX = std::abs(plan.east.x) > 0.5f;   // G2's passage runs along the frame's x

        // The portcullises ([mech-1]; castle-siege.md "Gates and doors"): G2's outer and inner, G3's before its turn. Each
        // is an iron lattice in its groove that rises into its slot, run by its own lever: G2's outer from the murder room,
        // G2's inner from the winch room (the Great Winch's place until [mech-3]), G3's from its murder room.
        for (const voxel::FortGate& g : plan.gates) {
            const int nW = std::max(1, int(std::lround(glm::length(g.b - g.a) / vs))), nH = std::max(1, int(std::lround(g.height / vs)));
            const glm::ivec3 size = alongX ? glm::ivec3(1, nH, nW) : glm::ivec3(nW, nH, 1);
            voxel::VoxelVolume lattice(size);
            for (int z = 0; z < size.z; ++z)
                for (int y = 0; y < size.y; ++y)
                    for (int x = 0; x < size.x; ++x) {
                        const int u = alongX ? z : x;
                        if (u % 3 == 0 || y % 4 == 0 || y == 0) lattice.Set(x, y, z, m.iron);
                    }
            TemplateMechanism gate;
            gate.model = std::make_shared<voxel::VoxelModel>(std::move(lattice), voxel::kWorldPalette, "hollowkeep portcullis");
            gate.spawnVoxel = glm::ivec3(V(std::min(g.a.x, g.b.x)), V(g.a.y), V(std::min(g.a.z, g.b.z)));
            gate.desc.kind = MechanismKind::Portcullis;
            gate.desc.axis = 2;
            gate.desc.minPos = 0;
            gate.desc.maxPos = static_cast<int16_t>(V(g.height - 0.5f) * 16);
            gate.desc.openTicks = 180;
            gate.desc.closeTicks = 45;
            gate.desc.useBox = gate.desc.blockBox = {glm::ivec3(0), size};
            gate.desc.hingeBox = {glm::ivec3(0, size.y - 1, 0), size};
            gate.desc.pushAxis = alongX ? 0 : 4;
            const int32_t gateIndex = int32_t(t.mechanisms.size());
            t.mechanisms.push_back(std::move(gate));

            const glm::ivec3 leverSize(2, 6, 2);
            voxel::VoxelVolume stick(leverSize);
            for (int z = 0; z < 2; ++z)
                for (int y = 0; y < 6; ++y)
                    for (int x = 0; x < 2; ++x) stick.Set(x, y, z, m.wood);
            TemplateMechanism lever;
            lever.model = std::make_shared<voxel::VoxelModel>(std::move(stick), voxel::kWorldPalette, "hollowkeep lever");
            lever.spawnVoxel = glm::ivec3(V(g.lever.x) - 1, V(g.lever.y), V(g.lever.z) - 1);
            lever.desc.kind = MechanismKind::Lever;
            lever.desc.flags = scene::MechanismDesc_Usable;
            lever.desc.pivotQ = {16, 0, 16};
            lever.desc.axis = 0;
            lever.desc.minPos = 0;
            lever.desc.maxPos = 512;
            lever.desc.openTicks = lever.desc.closeTicks = 12;
            lever.desc.useBox = lever.desc.blockBox = {glm::ivec3(0), leverSize};
            lever.desc.hingeBox = {glm::ivec3(0), glm::ivec3(leverSize.x, 1, leverSize.z)};
            lever.desc.pushAxis = 4;
            lever.link = gateIndex;
            t.mechanisms.push_back(std::move(lever));
        }

        // The doors (castle-siege.md "Gates and doors"): G1's and G2's double leaves and the postern, oak bound with iron on a
        // wooden hinge column, standing open inward as the castle stands open; each has a bar on its inner side
        // (sim::DoorBar: thrown, the door is Locked to the outer side). Plan points (x east, height, z south).
        // They hang in the rooms' frame: a shell without rooms has none.
        if (!plan.rooms.empty()) {
            const auto addDoor = [&](glm::vec3 hinge, glm::vec3 end, float height, glm::vec3 inside) {
                const glm::vec3 a = voxel::FortFramePoint(plan, hinge), b = voxel::FortFramePoint(plan, end);
                const glm::vec3 in = voxel::FortFramePoint(plan, inside);
                const bool alongX = std::abs(b.x - a.x) > std::abs(b.z - a.z);
                const int w = std::max(1, int(std::lround(glm::length(b - a) / vs))), h = std::max(1, int(std::lround(height / vs))), th = 3;
                const glm::ivec3 size = alongX ? glm::ivec3(w, h, th) : glm::ivec3(th, h, w);
                const bool hingeLow = alongX ? a.x < b.x : a.z < b.z;
                const int hingeAt = hingeLow ? 0 : w - 1;
                voxel::VoxelVolume leaf(size);
                for (int z = 0; z < size.z; ++z)
                    for (int y = 0; y < size.y; ++y)
                        for (int x = 0; x < size.x; ++x) leaf.Set(x, y, z, (alongX ? x : z) == hingeAt ? m.wood : m.oakIron);
                TemplateMechanism door;
                door.model = std::make_shared<voxel::VoxelModel>(std::move(leaf), voxel::kWorldPalette, "hollowkeep door");
                const glm::vec3 lo = glm::min(a, b);
                door.spawnVoxel = alongX ? glm::ivec3(V(lo.x), V(a.y), V(a.z) - 1) : glm::ivec3(V(a.x) - 1, V(a.y), V(lo.z));
                door.desc.kind = MechanismKind::Door;
                door.desc.flags = scene::MechanismDesc_Usable;
                const int hingeQ = hingeLow ? 0 : w * 16;
                door.desc.pivotQ = alongX ? glm::ivec3(hingeQ, 0, 24) : glm::ivec3(24, 0, hingeQ);
                door.desc.axis = 2;
                door.desc.minPos = -1024;
                door.desc.maxPos = 1024;
                door.desc.openTicks = door.desc.closeTicks = 72;
                door.desc.useBox = door.desc.blockBox = {glm::ivec3(0), size};
                door.desc.hingeBox = alongX ? scene::MechanismBox{glm::ivec3(hingeAt, 0, 0), glm::ivec3(hingeAt + 1, h, th)}
                                            : scene::MechanismBox{glm::ivec3(0, 0, hingeAt), glm::ivec3(th, h, hingeAt + 1)};
                door.desc.pushAxis = alongX ? 4 : 0;
                // Open inward: +1024 turns the leaf (hinge to free end, v) to (v.z, -v.x) about +y.
                const glm::vec2 v(b.x - a.x, b.z - a.z), inward(in.x - 0.5f * (a.x + b.x), in.z - 0.5f * (a.z + b.z));
                door.initialPos = glm::dot(glm::vec2(v.y, -v.x), inward) > 0.0f ? int16_t(1024) : int16_t(-1024);
                const int32_t index = int32_t(t.mechanisms.size());
                t.mechanisms.push_back(std::move(door));
                return index;
            };
            const auto addBar = [&](glm::vec3 at, int32_t door) {
                const glm::ivec3 barSize(2, 6, 2);
                voxel::VoxelVolume beam(barSize);
                for (int z = 0; z < 2; ++z)
                    for (int y = 0; y < 6; ++y)
                        for (int x = 0; x < 2; ++x) beam.Set(x, y, z, m.wood);
                const glm::vec3 w = voxel::FortFramePoint(plan, at);
                TemplateMechanism bar;
                bar.model = std::make_shared<voxel::VoxelModel>(std::move(beam), voxel::kWorldPalette, "hollowkeep bar");
                bar.spawnVoxel = glm::ivec3(V(w.x) - 1, V(w.y), V(w.z) - 1);
                bar.desc.kind = MechanismKind::Lever;
                bar.desc.flags = scene::MechanismDesc_Usable;
                bar.desc.pivotQ = {16, 0, 16};
                bar.desc.axis = 0;
                bar.desc.minPos = 0;
                bar.desc.maxPos = 512;
                bar.desc.openTicks = bar.desc.closeTicks = 12;
                bar.desc.useBox = bar.desc.blockBox = {glm::ivec3(0), barSize};
                bar.desc.hingeBox = {glm::ivec3(0), glm::ivec3(barSize.x, 1, barSize.z)};
                bar.desc.pushAxis = 4;
                bar.barFor = door;
                t.mechanisms.push_back(std::move(bar));
            };
            // G1: the passage through the barbican's west wall, 4 m wide (z 10-14) and 4 m high from the court's -1 m.
            const int32_t g1a = addDoor({0.0f, -1.0f, 10.0f}, {0.0f, -1.0f, 12.0f}, 4.0f, {2.0f, -1.0f, 12.0f});
            addDoor({0.0f, -1.0f, 14.0f}, {0.0f, -1.0f, 12.0f}, 4.0f, {2.0f, -1.0f, 12.0f});
            addBar({1.5f, -1.0f, 10.75f}, g1a);
            // G2: past its inner portcullis, z 3-7, 2.5 m under the vault's spring.
            const int32_t g2a = addDoor({22.0f, 0.0f, 3.0f}, {22.0f, 0.0f, 5.0f}, 2.5f, {24.0f, 0.0f, 5.0f});
            addDoor({22.0f, 0.0f, 7.0f}, {22.0f, 0.0f, 5.0f}, 2.5f, {24.0f, 0.0f, 5.0f});
            addBar({23.5f, 0.0f, 3.75f}, g2a);
            // The postern under T6, 1 x 2.25 m, barred from the outer ward.
            const int32_t postern = addDoor({111.0f, 0.0f, 23.5f}, {111.0f, 0.0f, 24.5f}, 2.25f, {109.0f, 0.0f, 24.0f});
            addBar({109.75f, 0.0f, 23.25f}, postern);
            // The kitchen's door at the service spiral's foot (castle-interiors.md "The kitchen"), 1 x 2 m, barred from the
            // spiral's side, so the hall can bar the kitchen.
            const int32_t kitchen = addDoor({61.875f, 0.5f, 41.25f}, {61.875f, 0.5f, 42.25f}, 2.0f, {61.0f, 0.5f, 41.75f});
            addBar({61.5f, 0.5f, 42.625f}, kitchen);
            // The mage tower's doors (castle-interiors.md "The mage tower"), 1 x 2.25 m, each leaf 0.25 m into its passage from
            // the shell's inner face: the ground door to the core, barred from inside, and the north door to the bridge at the walks' level.
            const int32_t tower = addDoor({41.5f, 4.0f, 40.5f}, {40.5f, 4.0f, 40.5f}, 2.25f, {41.0f, 4.0f, 39.5f});
            addBar({40.125f, 4.0f, 39.875f}, tower);
            addDoor({41.5f, 12.8f, 33.5f}, {40.5f, 12.8f, 33.5f}, 2.25f, {41.0f, 12.8f, 34.5f});
        }

        // The cauldrons (castle-siege.md "Other interactions"): an iron pot of 0.75 m on a wooden stand that tips over its
        // murder hole; the server pours the pitch (sim::CauldronPour).
        for (const voxel::FortCauldron& c : plan.cauldrons) {
            const glm::ivec3 potSize(6, 6, 6);
            voxel::VoxelVolume pot(potSize);
            for (int z = 0; z < 6; ++z)
                for (int y = 0; y < 6; ++y)
                    for (int x = 0; x < 6; ++x) {
                        const bool wall = x == 0 || x == 5 || z == 0 || z == 5 || y == 1;
                        if (y == 0) {
                            if ((x == 0 || x == 5) && (z == 0 || z == 5)) pot.Set(x, y, z, m.wood);
                        } else if (wall) {
                            pot.Set(x, y, z, m.iron);
                        } else if (y <= 4) {
                            pot.Set(x, y, z, m.stoneDark);   // the pitch, set dark (a film in a body would be no collider)
                        }
                    }
            TemplateMechanism cauldron;
            cauldron.model = std::make_shared<voxel::VoxelModel>(std::move(pot), voxel::kWorldPalette, "hollowkeep cauldron");
            cauldron.spawnVoxel = glm::ivec3(V(c.at.x) - 3, V(c.at.y), V(c.at.z) - 3);
            cauldron.desc.kind = MechanismKind::Lever;
            cauldron.desc.flags = scene::MechanismDesc_Usable;
            cauldron.desc.pivotQ = {48, 0, 48};
            cauldron.desc.axis = 0;
            cauldron.desc.minPos = 0;
            cauldron.desc.maxPos = 512;
            cauldron.desc.openTicks = cauldron.desc.closeTicks = 30;
            cauldron.desc.useBox = cauldron.desc.blockBox = {glm::ivec3(0), potSize};
            cauldron.desc.hingeBox = {glm::ivec3(0), glm::ivec3(potSize.x, 1, potSize.z)};
            cauldron.desc.pushAxis = 4;
            cauldron.cauldron = true;
            cauldron.pourFrom = c.hole;
            cauldron.pourTo = c.floor;
            t.mechanisms.push_back(std::move(cauldron));
        }

        // The bell's rope (castle-siege.md "Other interactions"): a lever-kind pull under the bell; the server rings it.
        if (plan.bellRope != glm::vec3(0.0f)) {
            const glm::ivec3 ropeSize(2, 6, 2);
            voxel::VoxelVolume rope(ropeSize);
            for (int z = 0; z < 2; ++z)
                for (int y = 0; y < 6; ++y)
                    for (int x = 0; x < 2; ++x) rope.Set(x, y, z, m.planks);
            TemplateMechanism pull;
            pull.model = std::make_shared<voxel::VoxelModel>(std::move(rope), voxel::kWorldPalette, "hollowkeep bell rope");
            pull.spawnVoxel = glm::ivec3(V(plan.bellRope.x) - 1, V(plan.bellRope.y) + 4, V(plan.bellRope.z) - 1);
            pull.desc.kind = MechanismKind::Lever;
            pull.desc.flags = scene::MechanismDesc_Usable;
            pull.desc.pivotQ = {16, 96, 16};
            pull.desc.axis = 0;
            pull.desc.minPos = 0;
            pull.desc.maxPos = 256;
            pull.desc.openTicks = pull.desc.closeTicks = 12;
            pull.desc.useBox = pull.desc.blockBox = {glm::ivec3(0), ropeSize};
            pull.desc.hingeBox = {glm::ivec3(0, ropeSize.y - 1, 0), ropeSize};
            pull.desc.pushAxis = 4;
            pull.bell = true;
            t.mechanisms.push_back(std::move(pull));
        }

        for (const voxel::FortLight& l : plan.lights)
            t.lights.push_back({.position = glm::dvec3(l.at), .color = l.color, .intensity = l.intensity, .radius = l.radius});
        t.fragileLights = plan.fragileLights;   // the tunnel's torches: one for one with plan.lights

        // The props: each dropped from 1.5 m over its spot onto the first solid voxels under its footprint, kept only when
        // its whole box is clear there, it lands within 1.5 m under the spot (not inside a wall, not down a hole) and it
        // stands level.
        {
            GeneratedVoxels voxels(voxel::CreateLandGenerator(std::make_shared<const voxel::LandMap>(map), land));
            std::map<std::pair<int, bool>, std::shared_ptr<voxel::VoxelModel>> models;
            std::vector<std::pair<glm::ivec3, glm::ivec3>> placed;   // the props made so far (voxel boxes): the next lands on them
            const auto solid = [&](const glm::ivec3& v) {
                for (const auto& [lo, hi] : placed)
                    if (glm::all(glm::greaterThanEqual(v, lo)) && glm::all(glm::lessThan(v, hi))) return true;
                const uint8_t id = voxels.At(v);
                return id != 0 && id != m.water;
            };
            for (const voxel::FortPropSpot& spot : plan.props) {
                std::shared_ptr<voxel::VoxelModel>& model = models[{int(spot.kind), spot.alongX}];
                if (!model) {
                    voxel::VoxelVolume v = PropVolume(spot.kind, m, vs);
                    model = std::make_shared<voxel::VoxelModel>(spot.alongX ? std::move(v) : AlongZ(v), voxel::kWorldPalette, "hollowkeep prop");
                }
                const glm::ivec3 s = model->Volume().Size();
                const glm::ivec3 o(V(spot.at.x) - s.x / 2, 0, V(spot.at.z) - s.z / 2);
                const auto layerClear = [&](int y) {
                    for (int z = 0; z < s.z; ++z)
                        for (int x = 0; x < s.x; ++x)
                            if (solid(glm::ivec3(o.x + x, y, o.z + z))) return false;
                    return true;
                };
                int y = V(spot.at.y + 1.5f);
                const int lowest = V(spot.at.y - 1.5f);
                bool clear = true;
                for (int k = 0; k < s.y && clear; ++k) clear = layerClear(y + k);
                if (!clear) continue;
                while (y > lowest && layerClear(y - 1)) --y;
                if (y <= lowest) continue;
                // Level support: every corner of the footprint stands on something within 2 voxels (not on a slope it would
                // slide down).
                bool level = true;
                for (const int cz : {std::min(1, s.z - 1), std::max(0, s.z - 2)})
                    for (const int cx : {std::min(1, s.x - 1), std::max(0, s.x - 2)}) {
                        const glm::ivec3 c(o.x + cx, y, o.z + cz);
                        level = level && (solid(c - glm::ivec3(0, 1, 0)) || solid(c - glm::ivec3(0, 2, 0)));
                    }
                if (!level) continue;
                placed.emplace_back(glm::ivec3(o.x, y, o.z), glm::ivec3(o.x, y, o.z) + s);
                t.objects.push_back({.model = model, .position = glm::dvec3(glm::vec3(float(o.x), float(y), float(o.z)) * vs)});
            }
        }

        // The player arrives at the road's end before the drawbridge.
        t.spawn = glm::dvec3(plan.arrive.x, plan.arrive.y + 0.1f, plan.arrive.z);
        t.anchor = glm::ivec3(V(plan.keep.x), V(plan.keepGround), V(plan.keep.y));
        // The sanctum: the keep's ground floor inside its 3 m shell (the keep is 16 m square, its first floor 5 m up),
        // 0.25 m in from the shell's inner faces; feet from half a metre under the floor to 4.5 m over it.
        constexpr float kSanctumHalf = 8.0f - 3.0f - 0.25f;
        t.hasSanctum = true;
        t.sanctumMin = glm::ivec3(V(plan.keep.x - kSanctumHalf), V(plan.keepGround - 0.5f), V(plan.keep.y - kSanctumHalf));
        t.sanctumMax = glm::ivec3(V(plan.keep.x + kSanctumHalf), V(plan.keepGround + 4.5f), V(plan.keep.y + kSanctumHalf));
        return t;
    }
}
