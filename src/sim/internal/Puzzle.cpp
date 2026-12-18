module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.scene;
import vortex.physics;

// Puzzles ([pz-1], [pz-2], [pz-4], engine/docs/design/puzzles.md).
namespace vortex::sim {

    namespace {
        constexpr uint8_t kBitHeat = 1, kBitCold = 2, kBitMetal = 4, kBitSolid = 8, kBitRimed = 16, kBitRimeable = 32;

        uint8_t BitOf(SensorKind kind) {
            switch (kind) {
                case SensorKind::Heat: return kBitHeat;
                case SensorKind::Cold: return kBitCold;
                case SensorKind::Metal: return kBitMetal;
                case SensorKind::Clear: return kBitSolid;
                case SensorKind::Shatter: return kBitRimed;
                case SensorKind::Wind:
                case SensorKind::Weight:
                case SensorKind::Presence: return 0;
            }
            return 0;
        }

        /// Tested when a chunk under the box changes (a Weight sensor: its conjured matter).
        bool IsVoxelSensor(SensorKind kind) { return BitOf(kind) != 0 || kind == SensorKind::Weight; }

        int FloorDiv(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

        /// A key of the revisions of every chunk the box touches (2 x 2 x 2 at most): it changes when one of them does.
        uint64_t RevisionKey(const voxel::World& world, const glm::ivec3& min, const glm::ivec3& max) {
            const int n = voxel::kChunkSize;
            const glm::ivec3 lo(FloorDiv(min.x, n), FloorDiv(min.y, n), FloorDiv(min.z, n));
            const glm::ivec3 hi(FloorDiv(max.x - 1, n), FloorDiv(max.y - 1, n), FloorDiv(max.z - 1, n));
            uint64_t key = 0x9E3779B97F4A7C15ull;
            for (int z = lo.z; z <= hi.z; ++z)
                for (int y = lo.y; y <= hi.y; ++y)
                    for (int x = lo.x; x <= hi.x; ++x) {
                        key ^= world.ChunkRevision({x, y, z}) + 0x9E3779B97F4A7C15ull + (key << 6) + (key >> 2);
                    }
            return key;
        }

        bool IsWind(ZoneKind kind) { return kind == ZoneKind::Impulse || kind == ZoneKind::Lift || kind == ZoneKind::Shove; }

        /// Calls `fn(id, n)` for the voxels of [min, max) that are no air, chunk by chunk: World::GetVoxel walks a Packed
        /// chunk's runs from the start for each voxel, which made a scan of 2304 voxels take up to 20 ms; a Packed chunk is
        /// decoded once here instead.
        template <class F>
        void ForEachId(const voxel::World& world, const glm::ivec3& min, const glm::ivec3& max, F&& fn) {
            if (glm::any(glm::greaterThanEqual(min, max))) return;
            static thread_local voxel::Chunk scratch;
            const glm::ivec3 c0 = voxel::VoxelToChunk(min), c1 = voxel::VoxelToChunk(max - 1);
            for (int cz = c0.z; cz <= c1.z; ++cz)
                for (int cy = c0.y; cy <= c1.y; ++cy)
                    for (int cx = c0.x; cx <= c1.x; ++cx) {
                        const glm::ivec3 chunk{cx, cy, cz};
                        const glm::ivec3 base = chunk * voxel::kChunkSize;
                        const glm::ivec3 lo = glm::max(min, base) - base, hi = glm::min(max, base + voxel::kChunkSize) - base;
                        uint8_t uniformId = 0;
                        const voxel::Chunk* data = world.GetChunk(chunk, &uniformId);
                        if (data == nullptr) {
                            if (uniformId != 0) {
                                fn(uniformId, static_cast<uint32_t>((hi.x - lo.x) * (hi.y - lo.y) * (hi.z - lo.z)));
                                continue;
                            }
                            if (world.StateOf(chunk) != voxel::CellState::Packed || !world.ReadChunk(chunk, scratch)) continue;
                            data = &scratch;
                        }
                        for (int z = lo.z; z < hi.z; ++z)
                            for (int y = lo.y; y < hi.y; ++y)
                                for (int x = lo.x; x < hi.x; ++x)
                                    if (const uint8_t id = data->Get(x, y, z); id != 0) fn(id, 1u);
                    }
        }

        /// Gives `entity` a segment from its position at `start` (a vane at the end of its turn goes on from 0) to `target`
        /// (nothing when it already goes there).
        bool Drive(Simulation& simulation, scene::Entity entity, int16_t target, uint32_t start, std::vector<MechanismChange>* changes) {
            scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(entity);
            if (!m || m->track.count == 0) return false;
            if (TargetAt(*m, start) == target && m->track.Newest().targetPos == target) return false;
            const uint32_t begin = std::max(start, m->track.Newest().startTick + 1);
            int16_t from = PositionAt(*m, begin);
            if (m->desc.kind == scene::MechanismKind::Vane && from == m->desc.maxPos) from = 0;
            PushSegment(m->track, {begin, from, target, SegmentDuration(from, target, m->desc), 0});
            m->lastDecisionTick = start;
            m->anyDecision = true;
            if (changes) changes->push_back({entity, m->track.Newest()});
            return true;
        }

        /// At rest at `tick`, with nothing given for later.
        bool AtRest(const scene::Mechanism& m, uint32_t tick) {
            return m.track.count != 0 && m.track.Newest().startTick <= tick && !IsMoving(m, tick);
        }

        /// A vane at `p` stands at its wanted quarter (4 and 0 are the same).
        bool AtWanted(const scene::Mechanism& m, int16_t p) { return p % 4096 == (m.desc.want * 1024) % 4096; }

        /// [phys-1] Both pans of a scale get one move: `side` 1 to their ends, -1 back, 0 a stop where they are at `start`.
        void DriveScale(Simulation& simulation, PuzzleDevice& a, PuzzleDevice& b, int side, uint32_t start, std::vector<MechanismChange>* changes) {
            scene::Mechanism* ma = simulation.Scene().TryGet<scene::Mechanism>(a.entity);
            scene::Mechanism* mb = simulation.Scene().TryGet<scene::Mechanism>(b.entity);
            if (!ma || !mb || ma->track.count == 0 || mb->track.count == 0) return;
            const uint32_t begin = std::max({start, ma->track.Newest().startTick + 1, mb->track.Newest().startTick + 1});
            const int16_t from = PositionAt(*ma, begin);
            const int16_t to = side > 0 ? ma->desc.maxPos : side < 0 ? int16_t{0} : from;
            if (to == ma->track.Newest().targetPos) return;
            // The second pan follows the first: rounded once, so both rest at the same part of their ways.
            const auto other = [&](int16_t p) { return static_cast<int16_t>(int32_t{p} * mb->desc.maxPos / ma->desc.maxPos); };
            // A stop takes a tick too: only a move that arrives pushes out who stands in the pan's way.
            const uint16_t ticks = std::max<uint16_t>(SegmentDuration(from, to, ma->desc), 1);
            PushSegment(ma->track, {begin, from, to, ticks, 0});
            PushSegment(mb->track, {begin, PositionAt(*mb, begin), other(to), ticks, 0});
            a.shown = to;
            b.shown = other(to);
            for (auto [m, d] : {std::pair{ma, &a}, std::pair{mb, &b}}) {
                m->lastDecisionTick = start;
                m->anyDecision = true;
                if (changes) changes->push_back({d->entity, m->track.Newest()});
            }
        }

        // ---- The templates ----------------------------------------------------------------------------------------

        std::shared_ptr<voxel::VoxelModel> MakeModel(const glm::ivec3& size, const char* name, auto solid) {
            voxel::VoxelVolume volume(size);
            for (int z = 0; z < size.z; ++z)
                for (int y = 0; y < size.y; ++y)
                    for (int x = 0; x < size.x; ++x)
                        if (const uint8_t id = solid(x, y, z); id != 0) volume.Set(x, y, z, id);
            return std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, name);
        }

        /// The glyph of a form on a face of 8 x 12 cells (x right, y up): Flow a basin, Plume a chimney, Pierce an eye,
        /// Burst a broad face (magic.md "Readability rules": the form is the shape).
        bool GlyphCell(Form form, int x, int y) {
            switch (form) {
                case Form::Flow:   // a basin: open at the top
                    return (y >= 3 && y <= 8 && (x == 1 || x == 6)) || (y == 3 && x >= 1 && x <= 6) || (y == 4 && x >= 2 && x <= 5);
                case Form::Plume:   // a chimney: a stack with a vent at the top
                    return (x >= 3 && x <= 4 && y >= 2 && y <= 8) || (y == 9 && (x == 2 || x == 5)) || (y == 10 && (x == 1 || x == 6));
                case Form::Pierce: {   // an eye: a ring with a dark centre
                    const int dx = 2 * x - 7, dy = 2 * y - 13;   // twice the offset from the middle (3.5, 6.5)
                    const int r2 = dx * dx + dy * dy;
                    return r2 >= 20 && r2 <= 44;
                }
                case Form::Burst:   // a broad face: a panel with a frame
                    return (y >= 3 && y <= 9 && x >= 1 && x <= 6) && (y == 3 || y == 9 || x == 1 || x == 6 || (y == 6 && x >= 3 && x <= 4));
            }
            return false;
        }

        /// The glyph voxels of a device's model of `size` voxels: the form's shape on a rune's +z face, a band round a
        /// brazier's bowl, a ring on a plate's top, the arm of a vane that points up at p = 0. None on a seal.
        bool IsGlyph(scene::MechanismKind kind, Form form, const glm::ivec3& size, int x, int y, int z) {
            switch (kind) {
                case scene::MechanismKind::Rune:
                    return z == size.z - 1 && GlyphCell(form, std::clamp((2 * x + 1) * 8 / (2 * size.x), 0, 7),
                                                        std::clamp((2 * y + 1) * 12 / (2 * size.y), 0, 11));
                case scene::MechanismKind::Brazier:
                    return (x == 0 || z == 0 || x == size.x - 1 || z == size.z - 1) && (y == size.y / 2 || y == size.y / 2 + 1);
                case scene::MechanismKind::Plate:
                    return y == size.y - 1 && std::min({x, z, size.x - 1 - x, size.z - 1 - z}) == 2;
                case scene::MechanismKind::Vane: return std::abs(2 * x + 1 - size.x) <= 2 && y >= size.y / 2 + 2;
                case scene::MechanismKind::Scale:
                    // A ring on a basket's floor; a band across a grid, which is thin.
                    if (size.z < 4) return y == size.y / 8 * 4;
                    return y == 1 && std::min({x, z, size.x - 1 - x, size.z - 1 - z}) == 2;
                default: return false;
            }
        }

        struct Builder {
            PuzzleTemplate& t;
            const voxel::WorldMaterials& m;
            float vs;
            glm::ivec3 o;
            int V(double metres) const { return static_cast<int>(std::lround(metres / static_cast<double>(vs))); }
            glm::ivec3 At(double x, double y, double z) const { return o + glm::ivec3(V(x), V(y), V(z)); }
            glm::dvec3 Metres(double x, double y, double z) const {
                return glm::dvec3(o) * static_cast<double>(vs) + glm::dvec3(x, y, z);
            }
            /// A box in metres from the origin, [lo, hi).
            void Box(double x0, double y0, double z0, double x1, double y1, double z1, uint8_t id) {
                const glm::ivec3 a = At(x0, y0, z0);
                const glm::ivec3 b = glm::max(At(x1, y1, z1), a + 1);
                t.region.ops.push_back(WorldOp::Box(a, b, id));
            }

            /// The level pad in metres: founded 4 m down, cleared 7 m up, an ashlar floor.
            void Pad(double x0, double z0, double x1, double z1) {
                Box(x0, -4.0, z0, x1, 0.0, z1, m.stone);
                Box(x0, 0.0, z0, x1, 7.0, z1, 0);
                Box(x0, -0.25, z0, x1, 0.0, z1, m.ashlar);
            }

            /// The north wall, `half` metres either side (granite over a bedrock core: puzzles.md "Rules every puzzle keeps"),
            /// its doorway and the seal's slot in the floor under it, and the vault behind it with a gold block as the reward.
            void GateWall(double half) {
                Box(-half, 0.0, -5.5, half, 4.0, -4.75, m.granite);
                Box(-half + 0.5, 0.0, -5.375, half - 0.5, 3.75, -4.875, m.bedrock);
                Box(-1.0, 0.0, -5.5, 1.0, 2.5, -4.75, 0);
                Box(-2.75, 0.0, -9.0, 2.75, 3.75, -5.5, m.granite);
                Box(-2.0, 0.0, -8.25, 2.0, 3.0, -5.5, 0);
                Box(-0.25, 0.0, -7.5, 0.25, 0.5, -7.0, m.gold);
                Box(-1.0, -2.75, -5.375, 1.0, 0.0, -4.875, 0);
                // Two torches by the doorway, so the glyphs read against the wall.
                t.region.lights.push_back({Metres(-1.75, 2.5, -4.5), glm::vec3(1.0f, 0.75f, 0.5f), 4.0f, 9.0f});
                t.region.lights.push_back({Metres(1.75, 2.5, -4.5), glm::vec3(1.0f, 0.75f, 0.5f), 4.0f, 9.0f});
            }

            /// A device with its mechanism: `tm` has its model, its place and its travel; the common fields are set here.
            uint32_t Device(TemplateMechanism tm, scene::MechanismKind kind, Element element, Form form, const Sensor& sensor, const glm::dvec3& middle) {
                const glm::ivec3 size = tm.model->Volume().Size();
                tm.desc.kind = kind;
                tm.desc.flags = scene::MechanismDesc_Warded;
                tm.desc.useBox = tm.desc.blockBox = tm.desc.hingeBox = {glm::ivec3(0), size};
                tm.desc.pushAxis = 4;
                tm.desc.element = static_cast<uint8_t>(element);
                tm.desc.form = static_cast<uint8_t>(form);
                PuzzleDeviceSpec d;
                d.kind = kind;
                d.element = element;
                d.form = form;
                d.mechanism = static_cast<uint32_t>(t.region.mechanisms.size());
                d.sensor = sensor;
                d.middle = middle;
                t.region.mechanisms.push_back(std::move(tm));
                t.devices.push_back(std::move(d));
                return static_cast<uint32_t>(t.devices.size() - 1);
            }

            /// The travel of a device whose p is a glow.
            static void Glow(scene::MechanismDesc& desc) {
                desc.axis = 2;
                desc.maxPos = kRuneLit;
                desc.openTicks = 24;
                desc.closeTicks = 60;
            }

            /// A rune: a still stone slab 1 m wide, 1.5 m tall, 0.25 m thick, its glyph on its +z face; `pips`: its place in
            /// an order, as gold blocks along its top.
            uint32_t Rune(Element element, Form form, double x, double z, const Sensor& sensor, int pips = 0) {
                return RuneAt(element, form, At(x - 0.5, 0.0, z), 0, Metres(x, 0.75, z), sensor, pips);
            }
            /// A rune in the niche of the wall at x = side * wall (side: 1 or -1), 0.5 m over the floor, its glyph towards the hall.
            uint32_t NicheRune(Element element, Form form, double side, double wall, double z, const Sensor& sensor, int pips) {
                constexpr double kDeep = 0.375, kLo = 0.5;
                return RuneAt(element, form, At(side * (wall + kDeep), kLo, side < 0.0 ? z + 0.5 : z - 0.5), side < 0.0 ? uint8_t{1} : uint8_t{3},
                              Metres(side * wall, kLo + 0.75, z), sensor, pips);
            }
            uint32_t RuneAt(Element element, Form form, const glm::ivec3& corner, uint8_t quarterTurns, const glm::dvec3& middle, const Sensor& sensor,
                            int pips) {
                const glm::ivec3 size(std::max(4, V(1.0)), std::max(6, V(1.5)), std::max(2, V(0.25)));
                TemplateMechanism tm;
                tm.model = MakeModel(size, "rune", [&](int xx, int y, int zz) {
                    if (IsGlyph(scene::MechanismKind::Rune, form, size, xx, y, zz)) return uint8_t{0};
                    if (y == size.y - 1 && zz == size.z - 1 && xx % 2 == 1 && xx / 2 < pips) return m.gold;
                    return m.stoneDark;
                });
                tm.spawnVoxel = corner;
                tm.quarterTurns = quarterTurns;
                Glow(tm.desc);
                return Device(std::move(tm), scene::MechanismKind::Rune, element, form, sensor, middle);
            }

            /// A Thermal basin: a pit 1 m square and 0.5 m deep in a border 1.5 m square, flush with the floor (a raised rim
            /// stopped the aim ray and the pitch's flow outside it); its rune stands north of it. Bedrock: a pit that blasts
            /// had deepened would hold the pitch under its sensor's box.
            uint32_t Basin(double x, double z, uint16_t holdTicks, int pips = 0) {
                return Rune(Element::Thermal, Form::Flow, x, z - 1.0, Pit(x, z, holdTicks), pips);
            }
            /// The basin's pit alone, and its sensor.
            Sensor Pit(double x, double z, uint16_t holdTicks) {
                Box(x - 0.75, -0.75, z - 0.75, x + 0.75, 0.0, z + 0.75, m.bedrock);
                Box(x - 0.5, -0.5, z - 0.5, x + 0.5, 0.0, z + 0.5, 0);
                Sensor heat;
                heat.kind = SensorKind::Heat;
                heat.min = At(x - 0.5, -0.5, z - 0.5);
                heat.max = At(x + 0.5, 0.75, z + 0.5);
                heat.threshold = 6;
                heat.holdTicks = holdTicks;
                return heat;
            }

            /// A broad face: a dais of dark stone 2 m square (rime takes on it) over bedrock, its rune north of it. Blasts
            /// carve the dais (rime does not take on bedrock): it comes back as a brazier's fuel does.
            uint32_t Face(SensorKind kind, Element element, double x, double z, uint16_t threshold, uint16_t holdTicks, int pips = 0) {
                const uint32_t i = Rune(element, Form::Burst, x, z - 1.25, Dais(kind, x, z, threshold, holdTicks), pips);
                DaisFuel(i, x, z);
                return i;
            }
            /// The face's dais alone, and its sensor.
            Sensor Dais(SensorKind kind, double x, double z, uint16_t threshold, uint16_t holdTicks) {
                Box(x - 1.0, -0.75, z - 1.0, x + 1.0, 0.0, z + 1.0, m.bedrock);
                Box(x - 1.0, 0.0, z - 1.0, x + 1.0, 0.125, z + 1.0, m.stoneDark);
                Sensor s;
                s.kind = kind;
                s.min = At(x - 1.0, -0.125, z - 1.0);
                s.max = At(x + 1.0, 1.0, z + 1.0);
                s.threshold = threshold;
                s.holdTicks = holdTicks;
                return s;
            }
            void DaisFuel(uint32_t device, double x, double z) { Fuel(device, At(x - 1.0, 0.0, z - 1.0), At(x + 1.0, 0.125, z + 1.0), m.stoneDark); }

            /// A brazier: an iron bowl 1.25 m square and 0.875 m high round 0.5 m of timber on a bedrock foot (a Fireball
            /// carves the timber it lights: the foot stays, the fuel comes back).
            uint32_t Brazier(double x, double z) {
                Box(x - 0.5, 0.0, z - 0.5, x + 0.5, 0.375, z + 0.5, m.bedrock);
                Box(x - 0.5, 0.375, z - 0.5, x + 0.5, 0.875, z + 0.5, m.planks);
                const glm::ivec3 size(V(1.25), V(0.875), V(1.25));
                TemplateMechanism tm;
                tm.model = MakeModel(size, "brazier", [&](int xx, int y, int zz) {
                    const bool shell = xx == 0 || zz == 0 || xx == size.x - 1 || zz == size.z - 1;
                    return !shell || IsGlyph(scene::MechanismKind::Brazier, Form::Flow, size, xx, y, zz) ? uint8_t{0} : m.iron;
                });
                tm.spawnVoxel = At(x - 0.625, 0.0, z - 0.625);
                Glow(tm.desc);
                Sensor heat;
                heat.kind = SensorKind::Heat;
                heat.min = At(x - 0.5, 0.375, z - 0.5);
                heat.max = At(x + 0.5, 1.375, z + 0.5);
                heat.threshold = 6;
                const uint32_t i = Device(std::move(tm), scene::MechanismKind::Brazier, Element::Thermal, Form::Flow, heat, Metres(x, 0.5, z));
                t.devices[i].fuelMin = heat.min;
                t.devices[i].fuelMax = At(x + 0.5, 0.875, z + 0.5);
                t.devices[i].fuel = m.planks;
                return i;
            }

            /// A plate: a slab `side` metres square and 0.25 m thick on the floor; it sinks by half its thickness.
            uint32_t Plate(Element element, double x, double z, double side, uint16_t kilograms, Form form = Form::Burst) {
                const glm::ivec3 size(V(side), std::max(2, V(0.25)), V(side));
                // It sinks into the floor itself: a recess under it would turn a spell aimed at the plate onto its edge.
                Box(x - side / 2.0, -0.75, z - side / 2.0, x + side / 2.0, 0.0, z + side / 2.0, m.bedrock);
                TemplateMechanism tm;
                tm.model = MakeModel(size, "plate", [&](int xx, int y, int zz) {
                    return IsGlyph(scene::MechanismKind::Plate, Form::Burst, size, xx, y, zz) ? uint8_t{0} : m.stoneDark;
                });
                tm.spawnVoxel = At(x - side / 2.0, 0.0, z - side / 2.0);
                tm.desc.axis = 3;
                tm.desc.maxPos = static_cast<int16_t>(size.y * 8);
                tm.desc.openTicks = 15;
                tm.desc.closeTicks = 30;
                Sensor w;
                w.kind = SensorKind::Weight;
                w.min = At(x - side / 2.0, 0.0, z - side / 2.0);
                w.max = At(x + side / 2.0, 1.5, z + side / 2.0);
                w.threshold = kilograms;
                w.holdTicks = 0;
                return Device(std::move(tm), scene::MechanismKind::Plate, element, form, w, Metres(x, 0.125, z));
            }

            /// A plate that feels feet, not weight: lit while somebody stands on it and `holdTicks` after.
            uint32_t StepPlate(Element element, Form form, double x, double z, uint16_t holdTicks) {
                const uint32_t i = Plate(element, x, z, 1.5, 1, form);
                t.devices[i].sensor.kind = SensorKind::Presence;
                t.devices[i].sensor.holdTicks = holdTicks;
                return i;
            }

            /// The floor under a thicket. The load check rates a cell by its weakest material, so a stone floor that shares a
            /// cell with straw would break off under its own weight: bedrock anchors the cell.
            void Sill(double x0, double x1, double z0, double z1) { Box(x0, -0.25, z0, x1, 0.0, z1, m.bedrock); }

            /// The box of a device's matter that wears and comes back.
            void Fuel(uint32_t device, const glm::ivec3& min, const glm::ivec3& max, uint8_t id) {
                t.devices[device].fuelMin = min;
                t.devices[device].fuelMax = max;
                t.devices[device].fuel = id;
            }

            /// A vane: a wheel of four arms 1.5 m across facing +z, its middle `y` metres up, lit while its glyph arm (up at
            /// p = 0) stands `want` quarters on (counter-clockwise for a viewer south of it).
            uint32_t Vane(double x, double y, double z, uint8_t want) {
                const glm::ivec3 size(V(1.5), V(1.5), std::max(2, V(0.25)));
                TemplateMechanism tm;
                tm.model = MakeModel(size, "vane", [&](int xx, int yy, int zz) {
                    if (IsGlyph(scene::MechanismKind::Vane, Form::Plume, size, xx, yy, zz)) return uint8_t{0};
                    const int dx = std::abs(2 * xx + 1 - size.x), dy = std::abs(2 * yy + 1 - size.y);
                    return dx <= 2 || dy <= 2 || dx * dx + dy * dy <= 30 ? m.planks : uint8_t{0};
                });
                tm.spawnVoxel = At(x - 0.75, y - 0.75, z);
                tm.desc.axis = 4;
                tm.desc.pivotQ = size * 8;
                tm.desc.maxPos = 4096;
                tm.desc.openTicks = tm.desc.closeTicks = 120;
                tm.desc.want = want;
                Sensor wind;
                wind.kind = SensorKind::Wind;
                wind.min = At(x - 0.75, y - 0.75, z);
                wind.max = At(x + 0.75, y + 0.75, z + 1.0);
                wind.holdTicks = 0;
                return Device(std::move(tm), scene::MechanismKind::Vane, Element::Pressure, Form::Plume, wind, Metres(x, y, z));
            }

            /// [phys-1] A pulley: a basket `side` metres square that hangs low over the floor and sinks onto it, and a grid of iron bars that it
            /// raises by its own height in the same time (a block and tackle). `gateKg`: what the grid pulls with. No pit lies
            /// under the basket: a conjured wall would not run down into one.
            uint32_t PulleyGate(double x, double z, double side, double gateX, double gateZ, double gateWidth, double gateHeight, uint16_t gateKg) {
                constexpr double kHang = 0.25, kSink = 0.25, kChain = 5.125, kYoke = 2.5;
                const double half = side / 2.0;
                Box(x - half, -0.75, z - half, x + half, 0.0, z + half, m.bedrock);
                const auto ticks = static_cast<uint16_t>(std::lround(gateHeight * 60.0));   // the grid: 1 m/s
                const glm::ivec3 size(V(side), V(kChain), V(side));
                TemplateMechanism basket;
                basket.model = MakeModel(size, "basket", [&](int xx, int y, int zz) {
                    if (IsGlyph(scene::MechanismKind::Scale, Form::Burst, size, xx, y, zz)) return uint8_t{0};
                    if (y < 2) return m.planks;
                    // Four rods to a yoke, and one chain from its middle up into the beam.
                    const bool corner = (xx == 0 || xx == size.x - 1) && (zz == 0 || zz == size.z - 1);
                    const bool yoke = xx == zz || xx == size.x - 1 - zz, chain = std::abs(2 * xx + 1 - size.x) <= 1 && std::abs(2 * zz + 1 - size.z) <= 1;
                    return (y < V(kYoke) && corner) || (y == V(kYoke) && yoke) || (y > V(kYoke) && chain) ? m.iron : uint8_t{0};
                });
                basket.spawnVoxel = At(x - half, kHang, z - half);
                basket.desc.axis = 3;
                basket.desc.maxPos = static_cast<int16_t>(V(kSink) * 16);
                basket.desc.openTicks = basket.desc.closeTicks = ticks;
                Sensor load;
                load.kind = SensorKind::Weight;
                // Not the floor's own layer: a film of ice under the basket is no load. Feet on the sunk basket are above it.
                load.min = At(x - half, 0.125, z - half);
                load.max = At(x + half, 2.0, z + half);
                const uint32_t a = Device(std::move(basket), scene::MechanismKind::Scale, Element::Metal, Form::Burst, load, Metres(x, kHang + 0.25, z));
                TemplateMechanism& pan = t.region.mechanisms.back();
                pan.desc.blockBox = pan.desc.useBox = pan.desc.hingeBox = {glm::ivec3(0), glm::ivec3(size.x, 2, size.z)};
                pan.desc.flags |= scene::MechanismDesc_Rideable;

                const glm::ivec3 grid(V(gateWidth), V(gateHeight), std::max(1, V(0.25)));
                TemplateMechanism gate;
                gate.model = MakeModel(grid, "pulley grid", [&](int xx, int y, int zz) {
                    if (IsGlyph(scene::MechanismKind::Scale, Form::Burst, grid, xx, y, zz)) return uint8_t{0};
                    return xx % 3 == 0 || y % 4 == 0 ? m.iron : uint8_t{0};
                });
                gate.spawnVoxel = At(gateX - gateWidth / 2.0, 0.0, gateZ);
                gate.desc.axis = 2;
                gate.desc.maxPos = static_cast<int16_t>(grid.y * 16);
                gate.desc.openTicks = gate.desc.closeTicks = ticks;
                Sensor none;
                none.kind = SensorKind::Weight;
                const uint32_t b = Device(std::move(gate), scene::MechanismKind::Scale, Element::Metal, Form::Burst, none, Metres(gateX, gateHeight / 2.0, gateZ));
                t.devices[a].pan = static_cast<int32_t>(b);
                t.devices[b].pan = static_cast<int32_t>(a);
                t.devices[b].ownKg = gateKg;
                return a;
            }

            /// The seal: a granite slab filling the doorway of GateWall, 0.5 m thick; it sinks 2.5 m into its slot in 1.5 s.
            void Seal(std::vector<uint8_t> inputs, bool inOrder = false, double z = -5.375, double x = 0.0) {
                const glm::ivec3 size(std::max(4, V(2.0)), std::max(4, V(2.5)), std::max(2, V(0.5)));
                TemplateMechanism tm;
                tm.model = MakeModel(size, "seal", [&](int x, int y, int) {
                    const bool band = y == size.y / 2 || x == 0 || x == size.x - 1 || y == size.y - 1;
                    return band ? m.graniteQuoin : m.granite;
                });
                tm.spawnVoxel = At(x - 1.0, 0.0, z);
                tm.desc.axis = 3;   // -y: into the floor
                tm.desc.maxPos = static_cast<int16_t>(size.y * 16);
                tm.desc.openTicks = 90;
                tm.desc.closeTicks = 90;
                tm.desc.inOrder = inOrder;
                const uint32_t i = Device(std::move(tm), scene::MechanismKind::Seal, Element::Metal, Form::Burst, Sensor{}, Metres(x, 1.25, z + 0.375));
                t.devices[i].inputs = std::move(inputs);
            }
            /// A seal in a door of the land's: its slot in the floor is lined with bedrock, so nobody digs past it.
            void SealInDoor(std::vector<uint8_t> inputs, bool inOrder, double z, double x = 0.0) {
                Box(x - 1.25, -3.0, z - 0.25, x + 1.25, -0.25, z + 0.75, m.bedrock);
                Box(x - 1.0, -2.75, z, x + 1.0, 0.0, z + 0.5, 0);
                Seal(std::move(inputs), inOrder, z, x);
            }

            void Cast(const glm::dvec3& stand, SpellId spell, const glm::dvec3& aim, uint32_t waitTicks, int32_t device = -1) {
                PuzzleStep step;
                step.stand = stand;
                step.spell = spell;
                step.aim = aim;
                step.waitTicks = waitTicks;
                step.device = device;
                t.solution.push_back(step);
            }
            void Walk(const glm::dvec3& to, uint32_t waitTicks, int32_t device = -1, bool run = false) {
                PuzzleStep step;
                step.run = run;
                step.stand = step.aim = to;
                step.walk = true;
                step.cast = false;
                step.waitTicks = waitTicks;
                step.device = device;
                t.solution.push_back(step);
            }
            void Views(const glm::dvec3& spawn, const glm::dvec3& view, const glm::dvec3& at) {
                t.region.spawn = spawn;
                t.view = view;   // inside the cleared pad: outside it a hillside may stand
                t.viewAt = at;
            }
        };

        /// rune-pair: two runes of two elements open a seal.
        void RunePair(Builder& b) {
            b.Pad(-7.0, -9.0, 7.0, 7.0);
            b.GateWall(6.0);
            const auto basin = static_cast<uint8_t>(b.Basin(-3.5, -1.5, 1200));
            const auto face = static_cast<uint8_t>(b.Face(SensorKind::Cold, Element::Frost, 3.5, -1.5, 12, 1200));
            b.Seal({basin, face});
            b.Cast(b.Metres(-3.5, 0.0, 3.0), kPitchfall, b.Metres(-3.5, -0.5, -1.5), 90, basin);
            b.Cast(b.Metres(3.5, 0.0, 3.0), kFlashFreeze, b.Metres(3.5, 0.125, -1.5), 180, face);
            b.Views(b.Metres(0.0, 0.0, 5.0), b.Metres(0.0, 4.0, 6.5), b.Metres(0.0, 1.0, -4.0));
        }

        /// brazier-ring: four braziers round the middle, all burning at once.
        void BrazierRing(Builder& b) {
            b.Pad(-7.0, -9.0, 7.0, 7.0);
            b.GateWall(6.0);
            std::vector<uint8_t> ring;
            const std::array<glm::dvec2, 4> at = {glm::dvec2(-4.5, -2.5), glm::dvec2(4.5, -2.5), glm::dvec2(4.5, 4.0), glm::dvec2(-4.5, 4.0)};
            for (const glm::dvec2& p : at) ring.push_back(static_cast<uint8_t>(b.Brazier(p.x, p.y)));
            b.Seal(ring);
            for (size_t i = 0; i < at.size(); ++i)
                b.Cast(b.Metres(0.0, 0.0, 0.75), kFireball, b.Metres(at[i].x, 0.875, at[i].y), 60, ring[i]);
            b.Views(b.Metres(0.0, 0.0, 5.5), b.Metres(0.0, 5.0, 6.5), b.Metres(0.0, 0.5, -3.0));
        }

        /// frozen-channel: 8.5 m of water between two walls, too wide to jump; a plate on the far bank wants feet on it.
        void FrozenChannel(Builder& b) {
            const voxel::WorldMaterials& m = b.m;
            b.Pad(-7.0, -9.0, 7.0, 11.0);
            b.GateWall(7.0);
            // Side walls from the gate's wall past the channel's near edge.
            for (const double x : {-7.0, 6.25}) {
                b.Box(x, -3.0, -5.5, x + 0.75, 4.0, 6.75, m.granite);
                b.Box(x + 0.25, -3.0, -5.25, x + 0.5, 3.75, 6.5, m.bedrock);
            }
            b.Box(-6.25, -2.25, -2.5, 6.25, 0.0, 6.0, m.stoneDark);
            b.Box(-6.25, -2.0, -2.5, 6.25, 0.0, 6.0, 0);
            b.Box(-6.25, -2.0, -2.5, 6.25, -0.125, 6.0, m.water);
            // Steps out of the water, cut into the near bank.
            for (int k = 0; k < 8; ++k) {
                const double x = -6.25 + 0.5 * k;
                b.Box(x, -2.0 + 0.25 * k, 6.0, x + 0.5, 0.0, 7.0, 0);
            }
            const auto plate = static_cast<uint8_t>(b.Plate(Element::Frost, 0.0, -3.625, 1.5, 60));
            b.Seal({plate});
            // Two floes from the near bank, far enough apart that the second is aimed at open water (a Flash Freeze on a
            // floe makes no new one) and its film hardly covers the first: a film's edge is a step on slick ice.
            b.Cast(b.Metres(0.0, 0.0, 7.5), kFlashFreeze, b.Metres(0.0, -0.125, -1.75), 45);
            b.Cast(b.Metres(0.0, 0.0, 7.5), kFlashFreeze, b.Metres(0.0, -0.125, 5.5), 60);
            b.Walk(b.Metres(0.0, 0.0, -3.5), 60, plate);
            b.Views(b.Metres(0.0, 0.0, 9.5), b.Metres(0.0, 4.5, 10.5), b.Metres(0.0, 0.0, -2.0));
        }

        /// weight-plate: a plate that wants more than one player's weight.
        void WeightPlate(Builder& b) {
            b.Pad(-7.0, -9.0, 7.0, 7.0);
            b.GateWall(6.0);
            const auto plate = static_cast<uint8_t>(b.Plate(Element::Metal, 0.0, -1.0, 3.0, 120));
            b.Seal({plate});
            // The wall rises from the floor beside the plate (a ray that meets the plate itself finds no ground to rise
            // from) and runs sideways over it.
            b.Cast(b.Metres(2.0, 0.0, 4.0), kBarricadeWave, b.Metres(2.0, 0.0, -1.0), 240, plate);
            b.Views(b.Metres(0.0, 0.0, 5.0), b.Metres(0.0, 4.0, 6.5), b.Metres(0.0, 0.5, -3.0));
        }

        /// vane-shaft: a wheel 5.5 m up a chimney, out of reach of every push but one that rises.
        void VaneShaft(Builder& b) {
            const voxel::WorldMaterials& m = b.m;
            b.Pad(-7.0, -9.0, 7.0, 7.0);
            b.GateWall(6.0);
            // A chimney 2 m square inside, open to the south and at the top.
            b.Box(-5.25, 0.0, -3.5, -2.25, 6.75, -0.5, m.granite);
            b.Box(-5.0, 0.0, -3.25, -2.5, 6.5, -0.5, m.bedrock);
            b.Box(-4.75, 0.0, -3.0, -2.75, 6.75, -0.5, 0);
            b.Box(-4.75, -0.75, -3.0, -2.75, 0.0, -0.5, m.bedrock);   // the foot the gust rises from
            // The mark the glyph arm must point at: half a turn, under the wheel.
            b.Box(-3.875, 4.375, -3.0, -3.625, 4.625, -2.875, m.gold);
            const auto vane = static_cast<uint8_t>(b.Vane(-3.75, 5.5, -3.0, 2));
            b.Seal({vane});
            b.Cast(b.Metres(-3.75, 0.0, 2.5), kUpdraft, b.Metres(-3.75, 0.0, -1.75), 120);
            b.Cast(b.Metres(-3.75, 0.0, 2.5), kUpdraft, b.Metres(-3.75, 0.0, -1.75), 180, vane);
            b.Views(b.Metres(0.0, 0.0, 5.0), b.Metres(0.5, 3.5, 6.5), b.Metres(-2.0, 2.5, -4.0));
        }

        /// vault-of-three: three runes of three elements, lit in the order of their gold pips.
        void VaultOfThree(Builder& b) {
            constexpr uint16_t kHold = 2700;
            b.Pad(-9.0, -9.0, 9.0, 11.0);
            b.GateWall(8.0);
            const auto metal = static_cast<uint8_t>(b.Face(SensorKind::Metal, Element::Metal, -6.0, -1.5, 40, kHold, 1));
            const auto basin = static_cast<uint8_t>(b.Basin(0.0, 3.5, kHold, 2));
            const auto frost = static_cast<uint8_t>(b.Face(SensorKind::Cold, Element::Frost, 6.0, -1.5, 12, kHold, 3));
            b.Seal({metal, basin, frost}, true);
            b.Cast(b.Metres(-6.0, 0.0, 3.0), kBarricadeWave, b.Metres(-6.0, 0.125, -1.5), 90, metal);
            b.Cast(b.Metres(0.0, 0.0, 8.0), kPitchfall, b.Metres(0.0, -0.5, 3.5), 90, basin);
            b.Cast(b.Metres(6.0, 0.0, 3.0), kFlashFreeze, b.Metres(6.0, 0.125, -1.5), 180, frost);
            b.Views(b.Metres(0.0, 0.0, 9.5), b.Metres(0.0, 5.0, 10.5), b.Metres(0.0, 0.5, -3.0));
        }

        /// timed-run: two plates 16.5 m apart that must be down at once. The first one stays down for 2.1 s: a run takes 2.4 s,
        /// a run with one Dash 1.6 s.
        void TimedRun(Builder& b) {
            constexpr double kEnd = 9.0, kZ = 1.0;
            b.Pad(-10.5, -9.0, 10.5, 7.0);
            b.GateWall(6.0);
            // Gold arrows in the floor, from the first plate to the second.
            for (int k = 0; k < 7; ++k)
                for (int i = 0; i < 4; ++i) {
                    const double x = -6.5 + 2.0 * k - 0.125 * i;
                    b.Box(x, -0.125, kZ + 0.125 * i, x + 0.25, 0.0, kZ + 0.125 * (i + 1), b.m.gold);
                    b.Box(x, -0.125, kZ - 0.125 * (i + 1), x + 0.25, 0.0, kZ - 0.125 * i, b.m.gold);
                }
            const auto start = static_cast<uint8_t>(b.StepPlate(Element::Pressure, Form::Pierce, -kEnd, kZ, 126));
            const auto goal = static_cast<uint8_t>(b.StepPlate(Element::Pressure, Form::Pierce, kEnd, kZ, 30));
            b.t.region.lights.push_back({b.Metres(-kEnd, 2.5, kZ - 1.0), glm::vec3(0.8f, 0.9f, 1.0f), 3.0f, 8.0f});
            b.t.region.lights.push_back({b.Metres(kEnd, 2.5, kZ - 1.0), glm::vec3(0.8f, 0.9f, 1.0f), 3.0f, 8.0f});
            b.Seal({start, goal});
            b.Cast(b.Metres(-kEnd, 0.0, kZ), kDash, b.Metres(kEnd, 0.0, kZ), 20, start);
            b.Walk(b.Metres(kEnd, 0.0, kZ), 60, goal, true);
            b.Views(b.Metres(-7.0, 0.0, 4.0), b.Metres(-10.0, 4.5, 6.75), b.Metres(-1.0, 0.0, -3.0));
        }

        /// mould: two empty moulds that want metal, one in the floor and one over the head: the second is filled by a lob over
        /// its rim.
        void Mould(Builder& b) {
            const voxel::WorldMaterials& m = b.m;
            b.Pad(-7.0, -9.0, 7.0, 7.0);
            b.GateWall(6.0);
            const auto metal = [](const glm::ivec3& min, const glm::ivec3& max, uint16_t threshold) {
                Sensor s;
                s.kind = SensorKind::Metal;
                s.min = min;
                s.max = max;
                s.threshold = threshold;
                return s;
            };
            // The pit: 1.5 m square and 0.5 m deep, 576 voxels.
            b.Box(-4.5, -0.75, -2.5, -2.5, 0.0, -0.5, m.bedrock);
            b.Box(-4.25, -0.5, -2.25, -2.75, 0.0, -0.75, 0);
            const auto pit = static_cast<uint8_t>(
                b.Rune(Element::Metal, Form::Flow, -3.5, -2.75, metal(b.At(-4.25, -0.5, -2.25), b.At(-2.75, 0.0, -0.75), 450)));
            // The vat: the same mouth 2.5 m up, and 1 m deep: a pour over a rim gives about 600 voxels, and a shallow vat
            // spills a part of them. Its back wall stands over the rim and stops a lob.
            b.Box(2.5, 0.0, -3.0, 4.5, 2.5, -1.0, m.granite);
            b.Box(2.5, 2.5, -3.25, 4.5, 4.0, -2.75, m.granite);
            b.Box(2.625, 0.0, -2.875, 4.375, 2.375, -1.125, m.bedrock);
            b.Box(2.625, 2.375, -3.125, 4.375, 3.875, -2.75, m.bedrock);
            b.Box(2.75, 1.5, -2.75, 4.25, 2.5, -1.25, 0);
            const auto vat = static_cast<uint8_t>(
                b.Rune(Element::Metal, Form::Flow, 3.5, -1.0, metal(b.At(2.75, 1.5, -2.75), b.At(4.25, 2.5, -1.25), 450)));
            b.Seal({pit, vat});
            b.Cast(b.Metres(-3.5, 0.0, 3.0), kMoltenPour, b.Metres(-3.5, -0.5, -1.5), 120, pit);
            b.Cast(b.Metres(3.5, 0.0, 3.25), kMoltenPour, b.Metres(3.5, 3.5, -2.75), 180, vat);
            b.Views(b.Metres(0.0, 0.0, 5.0), b.Metres(0.0, 4.5, 6.5), b.Metres(0.0, 1.0, -3.5));
        }

        /// shatter-seal: a brick panel in a frame: freeze it, then break it while it is frozen.
        void ShatterSeal(Builder& b) {
            const voxel::WorldMaterials& m = b.m;
            b.Pad(-7.0, -9.0, 7.0, 7.0);
            b.GateWall(6.0);
            const glm::ivec3 min = b.At(-4.75, 0.5, -2.25), max = b.At(-3.25, 2.0, -2.0);
            b.Box(-5.0, 0.0, -3.0, -3.0, 2.5, -2.0, m.granite);
            b.Box(-4.875, 0.0, -2.875, -3.125, 2.375, -2.125, m.bedrock);
            b.t.region.ops.push_back(WorldOp::Box(min, max, m.brick));
            Sensor cold;
            cold.kind = SensorKind::Cold;
            cold.min = min;
            cold.max = max;
            cold.threshold = 100;
            cold.holdTicks = 600;
            const auto frost = static_cast<uint8_t>(b.Rune(Element::Frost, Form::Pierce, -5.625, -2.25, cold, 1));
            b.Fuel(frost, min, max, m.brick);
            Sensor broken = cold;
            broken.kind = SensorKind::Shatter;
            broken.armTicks = 0;
            const auto fist = static_cast<uint8_t>(b.Rune(Element::Pressure, Form::Burst, -2.375, -2.25, broken, 2));
            b.Seal({frost, fist}, true);
            b.Cast(b.Metres(-4.0, 0.0, 1.0), kShatterSpike, b.Metres(-4.0, 1.25, -2.0), 60, frost);
            b.Cast(b.Metres(-4.0, 0.0, 1.0), kPunch, b.Metres(-4.0, 1.25, -2.0), 120, fist);
            b.Views(b.Metres(0.0, 0.0, 5.0), b.Metres(-0.5, 3.25, 6.0), b.Metres(-2.0, 1.0, -3.0));
        }

        /// burn-way: a tunnel stuffed with dry thatch is the way to a plate in front of the seal; the whole thicket must burn.
        void BurnWay(Builder& b) {
            const voxel::WorldMaterials& m = b.m;
            b.Pad(-7.0, -9.0, 7.0, 7.0);
            b.GateWall(6.0);
            // A court in front of the seal, 5 m wide, its south wall 1.75 m thick with the tunnel through it.
            for (const double x : {-3.25, 2.5}) {
                b.Box(x, 0.0, -4.75, x + 0.75, 4.0, 0.5, m.granite);
                b.Box(x + 0.25, 0.0, -4.75, x + 0.5, 3.75, 0.25, m.bedrock);
            }
            b.Box(-2.5, 0.0, -1.25, 2.5, 4.0, 0.5, m.granite);
            b.Box(-2.5, 0.0, -1.0, 2.5, 3.75, 0.25, m.bedrock);
            b.Box(-1.0, 0.0, -1.25, 1.0, 2.25, 0.5, 0);
            b.Sill(-1.0, 1.0, -1.25, 0.5);
            const glm::ivec3 min = b.At(-1.0, 0.0, -1.0), max = b.At(1.0, 2.25, 0.25);
            b.t.region.ops.push_back(WorldOp::Box(min, max, m.thatch));
            Sensor heat;
            heat.kind = SensorKind::Heat;
            heat.min = min;
            heat.max = max;
            heat.threshold = 100;
            const auto fire = static_cast<uint8_t>(b.Rune(Element::Thermal, Form::Pierce, 1.875, 0.5, heat));
            b.Fuel(fire, min, max, m.thatch);
            const auto plate = static_cast<uint8_t>(b.StepPlate(Element::Thermal, Form::Pierce, 0.0, -3.0, 0));
            b.Seal({fire, plate});
            b.Cast(b.Metres(0.0, 0.0, 3.5), kFireball, b.Metres(0.0, 1.0, 0.25), 300, fire);
            b.Walk(b.Metres(0.0, 0.0, -3.0), 60, plate);
            b.Views(b.Metres(0.0, 0.0, 5.0), b.Metres(2.5, 4.0, 6.5), b.Metres(0.0, 1.0, -0.5));
        }

        /// The key of old-ice-key: an iron-cornered oak crate of 371 kg, small enough to carry.
        std::shared_ptr<voxel::VoxelModel> KeyCrate(const voxel::WorldMaterials& m, float voxelSize) {
            const auto V = [voxelSize](double metres) { return std::max(2, static_cast<int>(std::lround(metres / static_cast<double>(voxelSize)))); };
            const glm::ivec3 size(V(0.75), V(0.625), V(0.625));
            return MakeModel(size, "key crate", [&](int x, int y, int z) {
                const bool corner = (x == 0 || x == size.x - 1) && (y == 0 || y == size.y - 1) && (z == 0 || z == size.z - 1);
                return corner ? m.iron : m.oakIron;
            });
        }

        /// old-ice-key: a heavy crate on a shelf of old ice over the plate it belongs on.
        void OldIceKey(Builder& b) {
            const voxel::WorldMaterials& m = b.m;
            constexpr double kX = -3.5, kZ = -2.5;   // the cage's south-west-east middle: its shelf runs from kZ to kZ + 1
            b.Pad(-7.0, -9.0, 7.0, 7.0);
            b.GateWall(6.0);
            const auto plate = static_cast<uint8_t>(b.Plate(Element::Thermal, kX, kZ + 0.625, 1.25, 250, Form::Pierce));
            // Four legs, the shelf's frame, and a cage round the crate, open to the south over a lip.
            for (const double x : {-1.0, 0.75})
                for (const double z : {-1.0, 0.75}) b.Box(kX + x, 0.0, kZ + z, kX + x + 0.25, 2.0, kZ + z + 0.25, m.granite);
            b.Box(kX - 1.0, 2.0, kZ - 1.0, kX + 1.0, 3.5, kZ + 1.0, m.granite);
            b.Box(kX - 0.5, 2.0, kZ, kX + 0.5, 3.25, kZ + 0.875, 0);
            b.Box(kX - 0.5, 2.5, kZ + 0.875, kX + 0.5, 3.25, kZ + 1.0, 0);
            const glm::ivec3 min = b.At(kX - 0.5, 2.0, kZ), max = b.At(kX + 0.5, 2.25, kZ + 1.0);
            b.t.region.ops.push_back(WorldOp::Box(min, max, m.iceOld));
            Sensor clear;
            clear.kind = SensorKind::Clear;
            clear.min = min;
            clear.max = max;
            clear.threshold = 48;   // a tapped Fireball leaves the corners: the crate falls between them
            const auto ice = static_cast<uint8_t>(b.Rune(Element::Thermal, Form::Pierce, kX + 2.0, kZ + 0.5, clear));
            PuzzleHatchSpec hatch;
            hatch.model = KeyCrate(m, b.vs);
            hatch.perch = b.At(kX - 0.375, 2.25, kZ + 0.125);
            hatch.device = ice;
            b.t.hatches.push_back(std::move(hatch));
            b.t.region.lights.push_back({b.Metres(kX, 1.5, kZ + 1.75), glm::vec3(0.7f, 0.85f, 1.0f), 3.0f, 6.0f});
            b.Seal({ice, plate});
            b.Cast(b.Metres(kX, 0.0, kZ + 2.25), kFireball, b.Metres(kX, 2.0, kZ + 0.5), 180, ice);
            b.Views(b.Metres(0.0, 0.0, 5.0), b.Metres(-0.5, 3.0, 5.0), b.Metres(-2.0, 1.5, -3.0));
        }

        /// pulley-gate: a basket on a chain raises the grid of a cell; the plate in the cell opens the seal. Conjured metal in
        /// the basket is a weight that expires: go through in time.
        void PulleyGateCourt(Builder& b) {
            const voxel::WorldMaterials& m = b.m;
            constexpr double kX = 4.25;   // the cell's middle
            b.Pad(-7.0, -9.0, 7.0, 7.0);
            b.GateWall(6.0);
            // The cell against the north wall: stone over bedrock, 2 m wide inside, with its roof.
            b.Box(kX - 1.75, 0.0, -4.75, kX + 1.75, 3.5, -1.75, m.granite);
            b.Box(kX - 1.5, 0.0, -4.75, kX + 1.5, 3.25, -1.75, m.bedrock);
            // Its front, high enough for the raised grid: bedrock round the slot, stone before it.
            b.Box(kX - 1.75, 0.0, -2.25, kX + 1.75, 5.0, -1.25, m.granite);
            b.Box(kX - 1.5, 0.0, -2.25, kX + 1.5, 4.75, -1.5, m.bedrock);
            b.Box(kX - 1.0, 0.0, -4.75, kX + 1.0, 2.75, -2.25, 0);
            b.Box(kX - 0.75, 0.0, -2.25, kX + 0.75, 2.25, -1.25, 0);
            b.Box(kX - 0.75, 2.25, -1.75, kX + 0.75, 4.5, -1.5, 0);
            // The beam the chain runs over, from the basket to the cell's front.
            b.Box(-5.5, 0.0, -1.75, -5.25, 5.0, -1.25, m.oakIron);
            b.Box(-5.5, 5.0, -1.75, kX + 0.5, 5.5, -1.25, m.oakIron);
            const auto basket = b.PulleyGate(-3.5, -1.5, 3.0, kX, -1.75, 1.5, 2.25, 80);
            const auto plate = static_cast<uint8_t>(b.StepPlate(Element::Metal, Form::Burst, kX, -3.5, 0));
            b.t.region.lights.push_back({b.Metres(kX, 2.25, -4.25), glm::vec3(1.0f, 0.75f, 0.5f), 3.0f, 5.0f});
            b.Seal({plate});
            b.Cast(b.Metres(-1.5, 0.0, 3.5), kBarricadeWave, b.Metres(-1.75, 0.0, -1.5), 240, static_cast<int32_t>(basket));
            b.Walk(b.Metres(kX, 0.0, 1.0), 10);
            b.Walk(b.Metres(kX, 0.0, -3.5), 60, plate);
            b.Views(b.Metres(0.0, 0.0, 5.0), b.Metres(0.0, 4.0, 6.5), b.Metres(0.0, 1.5, -2.5));
        }

        // ---- The puzzles of the land's structures: the matter of their devices alone, the hall is the land's -----------

        constexpr uint16_t kOrderHold = 2700, kScreenHold = 3600;

        /// One device of a shrine: its rune in the niche at (side, z) of the walls at +-wall, its target on the floor 1.25 m in
        /// front of the niche, and the step that lights it from `back` metres off the wall.
        uint8_t NicheDevice(Builder& b, Element element, double side, double wall, double z, uint16_t hold, int pips, double back = 5.5) {
            const double x = side * (wall - 1.25), from = side * (wall - back);
            uint32_t i = 0;
            switch (element) {
                case Element::Thermal:
                    i = b.NicheRune(element, Form::Flow, side, wall, z, b.Pit(x, z, hold), pips);
                    b.Cast(b.Metres(from, 0.0, z), kPitchfall, b.Metres(x, -0.5, z), 120, static_cast<int32_t>(i));
                    break;
                case Element::Metal:
                    i = b.NicheRune(element, Form::Burst, side, wall, z, b.Dais(SensorKind::Metal, x, z, 40, hold), pips);
                    b.DaisFuel(i, x, z);
                    b.Cast(b.Metres(from, 0.0, z), kBarricadeWave, b.Metres(x, 0.125, z), 120, static_cast<int32_t>(i));
                    break;
                case Element::Frost:
                    i = b.NicheRune(element, Form::Burst, side, wall, z, b.Dais(SensorKind::Cold, x, z, 12, hold), pips);
                    b.DaisFuel(i, x, z);
                    b.Cast(b.Metres(from, 0.0, z), kFlashFreeze, b.Metres(x, 0.125, z), 180, static_cast<int32_t>(i));
                    break;
                case Element::Pressure: {
                    // A push at the slab itself: the air of the niche and 1 m before it.
                    Sensor wind;
                    wind.kind = SensorKind::Wind;
                    const glm::ivec3 p = b.At(side * (wall + 0.125), 0.5, z - 0.75), q = b.At(side * (wall - 1.0), 2.5, z + 0.75);
                    wind.min = glm::min(p, q);
                    wind.max = glm::max(p, q);
                    wind.holdTicks = hold;
                    wind.armTicks = 0;
                    i = b.NicheRune(element, Form::Burst, side, wall, z, wind, pips);
                    b.Cast(b.Metres(side * (wall - 3.0), 0.0, z), kPunch, b.Metres(side * (wall + 0.125), 1.25, z), 60, static_cast<int32_t>(i));
                    break;
                }
            }
            return static_cast<uint8_t>(i);
        }

        /// The shrine in its own frame: +z to the door, the hall's middle on its floor at the origin (structures.md "The tally shrine").
        void ShrinePuzzle(Builder& b, voxel::ShrineLayout layout, Element first, Element second) {
            const double wall = layout == voxel::ShrineLayout::Pair ? 4.0 : 5.0;
            std::vector<uint8_t> inputs;
            switch (layout) {
                case voxel::ShrineLayout::Pair:
                    inputs.push_back(NicheDevice(b, first, -1.0, wall, 0.0, 1200, 0));
                    inputs.push_back(NicheDevice(b, second, 1.0, wall, 0.0, 1200, 0));
                    break;
                case voxel::ShrineLayout::Cross:
                    inputs.push_back(NicheDevice(b, first, -1.0, wall, 2.25, kOrderHold, 1));
                    inputs.push_back(NicheDevice(b, second, -1.0, wall, -2.25, kOrderHold, 2));
                    inputs.push_back(NicheDevice(b, first, 1.0, wall, 2.25, kOrderHold, 3));
                    inputs.push_back(NicheDevice(b, second, 1.0, wall, -2.25, kOrderHold, 4));
                    break;
                case voxel::ShrineLayout::Screen: {
                    inputs.push_back(NicheDevice(b, first, -1.0, wall, 2.0, kScreenHold, 0));
                    inputs.push_back(NicheDevice(b, second, 1.0, wall, 2.0, kScreenHold, 0));
                    // The thicket in the arch of the stone screen: the way to the third niche and to the seal.
                    const glm::ivec3 min = b.At(-1.0, 0.0, -1.75), max = b.At(1.0, 2.25, -0.75);
                    b.Sill(-1.0, 1.0, -1.75, -0.75);
                    b.t.region.ops.push_back(WorldOp::Box(min, max, b.m.thatch));
                    Sensor heat;
                    heat.kind = SensorKind::Heat;
                    heat.min = min;
                    heat.max = max;
                    heat.threshold = 100;
                    heat.holdTicks = kScreenHold;
                    const uint32_t fire = b.Rune(Element::Thermal, Form::Pierce, 1.75, -1.0, heat);
                    b.Fuel(fire, min, max, b.m.thatch);
                    inputs.push_back(static_cast<uint8_t>(fire));
                    b.Cast(b.Metres(0.0, 0.0, 3.25), kFireball, b.Metres(0.0, 1.0, -0.75), 420, static_cast<int32_t>(fire));
                    b.Walk(b.Metres(0.0, 0.0, -3.0), 30);
                    inputs.push_back(NicheDevice(b, first, -1.0, wall, -3.0, kScreenHold, 0));
                    break;
                }
            }
            b.SealInDoor(std::move(inputs), layout == voxel::ShrineLayout::Cross, -wall - 1.25);
            b.Views(b.Metres(0.0, 0.0, wall - 0.75), b.Metres(0.0, 3.0, wall - 0.5), b.Metres(0.0, 1.0, -wall));
            b.t.approach = b.Metres(0.0, 0.0, wall + 9.0);
        }

        /// The cellar in its own frame: +z to the stair, the runes of vault-of-three closer together.
        void CellarPuzzle(Builder& b) {
            const auto metal = static_cast<uint8_t>(b.Face(SensorKind::Metal, Element::Metal, -3.25, -1.5, 40, kOrderHold, 1));
            const auto basin = static_cast<uint8_t>(b.Basin(0.0, 0.25, kOrderHold, 2));
            const auto frost = static_cast<uint8_t>(b.Face(SensorKind::Cold, Element::Frost, 3.25, -1.5, 12, kOrderHold, 3));
            b.Cast(b.Metres(-3.25, 0.0, 3.0), kBarricadeWave, b.Metres(-3.25, 0.125, -1.5), 120, metal);
            b.Cast(b.Metres(0.0, 0.0, 4.25), kPitchfall, b.Metres(0.0, -0.5, 0.25), 120, basin);
            b.Cast(b.Metres(3.25, 0.0, 3.0), kFlashFreeze, b.Metres(3.25, 0.125, -1.5), 180, frost);
            b.SealInDoor({metal, basin, frost}, true, -4.75);
            b.Views(b.Metres(0.0, 0.0, 4.25), b.Metres(0.0, 3.0, 4.5), b.Metres(0.0, 0.75, -3.0));
            b.t.approach = b.Metres(0.0, 0.0, 19.0);
        }

        /// The maze's first lock: +z to the miners' drifts. Its ways in and out lie `doorX` either side of the middle.
        void MazePair(Builder& b, Element first, Element second, double doorX) {
            std::vector<uint8_t> inputs;
            inputs.push_back(NicheDevice(b, first, -1.0, 3.75, 0.0, 1200, 0, 4.5));
            inputs.push_back(NicheDevice(b, second, 1.0, 3.75, 0.0, 1200, 0, 4.5));
            b.SealInDoor(std::move(inputs), false, -4.75, doorX);
            b.Views(b.Metres(0.0, 0.0, 2.75), b.Metres(-doorX, 2.5, 3.5), b.Metres(0.5 * doorX, 0.75, -3.75));
        }

        /// The maze's second lock: a thicket in the arch of a stone screen, its plate behind it across from the seal.
        void MazeThicket(Builder& b, double doorX) {
            const glm::ivec3 min = b.At(-1.0, 0.0, -1.75), max = b.At(1.0, 2.25, -0.75);
            b.Sill(-1.0, 1.0, -1.75, -0.75);
            b.t.region.ops.push_back(WorldOp::Box(min, max, b.m.thatch));
            Sensor heat;
            heat.kind = SensorKind::Heat;
            heat.min = min;
            heat.max = max;
            heat.threshold = 100;
            heat.holdTicks = kScreenHold;
            const auto fire = static_cast<uint8_t>(b.Rune(Element::Thermal, Form::Pierce, 1.75, -1.0, heat));
            b.Fuel(fire, min, max, b.m.thatch);
            const auto plate = static_cast<uint8_t>(b.StepPlate(Element::Thermal, Form::Pierce, -doorX, -2.75, 0));
            b.Cast(b.Metres(0.0, 0.0, 2.75), kFireball, b.Metres(0.0, 1.0, -0.75), 420, fire);
            b.Walk(b.Metres(0.0, 0.0, -2.75), 30);
            b.Walk(b.Metres(-doorX, 0.0, -2.75), 60, plate);
            b.SealInDoor({fire, plate}, false, -4.75, doorX);
            b.Views(b.Metres(0.0, 0.0, 2.5), b.Metres(-2.75, 2.5, 3.5), b.Metres(0.5, 0.75, -1.0));
        }

        using BuildFn = void (*)(Builder&);
        constexpr std::array<std::pair<std::string_view, BuildFn>, 12> kTemplates = {{{"rune-pair", RunePair},
                                                                                    {"brazier-ring", BrazierRing},
                                                                                    {"frozen-channel", FrozenChannel},
                                                                                    {"weight-plate", WeightPlate},
                                                                                    {"vane-shaft", VaneShaft},
                                                                                    {"vault-of-three", VaultOfThree},
                                                                                     {"timed-run", TimedRun},
                                                                                     {"mould", Mould},
                                                                                     {"shatter-seal", ShatterSeal},
                                                                                     {"burn-way", BurnWay},
                                                                                     {"old-ice-key", OldIceKey},
                                                                                     {"pulley-gate", PulleyGateCourt}}};
    }

    const char* ToString(SensorKind kind) {
        switch (kind) {
            case SensorKind::Heat: return "heat";
            case SensorKind::Cold: return "cold";
            case SensorKind::Metal: return "metal";
            case SensorKind::Wind: return "wind";
            case SensorKind::Presence: return "presence";
            case SensorKind::Clear: return "clear";
            case SensorKind::Weight: return "weight";
            case SensorKind::Shatter: return "shatter";
        }
        return "?";
    }

    SensorIds MakeSensorIds(const voxel::MaterialLibrary& materials, const voxel::WorldMaterials& m) {
        SensorIds ids;
        for (int id = 1; id < 256; ++id) {
            const voxel::Material& mat = materials.Get(voxel::kWorldPalette, static_cast<uint8_t>(id));
            uint8_t& bits = ids.bits[static_cast<size_t>(id)];
            if ((mat.flags & (voxel::MaterialFlag_Burning | voxel::MaterialFlag_Hot)) != 0) bits |= kBitHeat;
            if ((mat.flags & (voxel::MaterialFlag_Liquid | voxel::MaterialFlag_Film | voxel::MaterialFlag_Foliage)) == 0) bits |= kBitSolid;
        }
        for (const uint8_t id : {m.ice, m.frostSpike, m.floe, m.knitIronRimed, m.stoneRimed, m.stoneDarkRimed, m.brickRimed, m.ironRimed})
            if (id != 0) ids.bits[id] |= kBitCold;
        for (const uint8_t id : {m.knitIron, m.knitIronHot, m.knitIronRimed, m.slag})
            if (id != 0) ids.bits[id] |= kBitMetal;
        for (const uint8_t id : {m.stoneRimed, m.stoneDarkRimed, m.brickRimed, m.ironRimed})
            if (id != 0) ids.bits[id] |= kBitRimed;
        for (const uint8_t id : {m.stone, m.stoneDark, m.brick, m.iron, m.ironHot})
            if (id != 0) ids.bits[id] |= kBitRimeable;
        for (int id = 1; id < 256; ++id) {
            const voxel::Material& mat = materials.Get(voxel::kWorldPalette, static_cast<uint8_t>(id));
            if ((mat.flags & voxel::MaterialFlag_Conjured) != 0 && (mat.flags & voxel::MaterialFlag_Film) == 0)
                ids.conjured[static_cast<size_t>(id)] = static_cast<uint16_t>(std::clamp<long>(std::lround(mat.density), 0, 65535));
        }
        ids.bits[0] = 0;
        return ids;
    }

    bool VoxelBoxLoaded(const voxel::World& world, const glm::ivec3& min, const glm::ivec3& max) {
        const glm::ivec3 first = voxel::VoxelToChunk(min), last = voxel::VoxelToChunk(max - 1);
        for (int z = first.z; z <= last.z; ++z)
            for (int y = first.y; y <= last.y; ++y)
                for (int x = first.x; x <= last.x; ++x)
                    if (!world.IsChunkLoaded({x, y, z})) return false;
        return true;
    }

    uint32_t CountSensorVoxels(const voxel::World& world, const SensorIds& ids, SensorKind kind, const glm::ivec3& min, const glm::ivec3& max) {
        const uint8_t bit = BitOf(kind);
        if (bit == 0) return 0;
        uint32_t count = 0;
        ForEachId(world, min, max, [&](uint8_t id, uint32_t n) { count += (ids.bits[id] & bit) != 0 ? n : 0u; });
        return count;
    }

    uint32_t VoxelsPerCubicMetre(float voxelSize) {
        const double n = 1.0 / static_cast<double>(voxelSize);
        return std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(n * n * n)));
    }

    uint32_t BodyWeight(const voxel::MaterialLibrary& materials, const voxel::VoxelModel& model, float voxelSize) {
        std::array<uint32_t, 256> counts{};
        for (const uint8_t id : model.Volume().Data()) ++counts[id];
        uint64_t sum = 0;
        for (uint32_t id = 1; id < 256; ++id)
            if (counts[id] != 0)
                sum += uint64_t{counts[id]} * static_cast<uint32_t>(std::lround(materials.Get(model.Palette(), static_cast<uint8_t>(id)).density));
        return static_cast<uint32_t>(std::min<uint64_t>(sum / VoxelsPerCubicMetre(voxelSize), 0xFFFFFFu));
    }

    uint32_t ConjuredWeight(const voxel::World& world, const SensorIds& ids, const glm::ivec3& min, const glm::ivec3& max) {
        uint64_t sum = 0;
        ForEachId(world, min, max, [&](uint8_t id, uint32_t n) { sum += uint64_t{ids.conjured[id]} * n; });
        return static_cast<uint32_t>(sum / (8u * uint64_t{VoxelsPerCubicMetre(world.VoxelSize())}));
    }

    uint32_t BodiesWeight(const Simulation& simulation, const glm::ivec3& min, const glm::ivec3& max) {
        const scene::Scene& scene = simulation.Scene();
        const voxel::World& world = simulation.World();
        uint32_t sum = 0;
        for (const auto [entity, rigid, body] : scene.Registry().view<const scene::RigidBody, const scene::VoxelBody>().each()) {
            if (rigid.motion != physics::MotionType::Dynamic || !body.model || scene.TryGet<scene::Mechanism>(entity) || scene.TryGet<scene::Held>(entity))
                continue;
            const math::AABB bounds = simulation.Physics().GetBounds(rigid.body);
            if (bounds.IsEmpty()) continue;
            // The voxel of its middle: quantised before any compare.
            const glm::ivec3 v(glm::floor(bounds.Center() / world.VoxelSize()));
            if (glm::any(glm::lessThan(v, min)) || glm::any(glm::greaterThanEqual(v, max))) continue;
            sum += BodyWeight(*world.Materials(), *body.model, world.VoxelSize());
        }
        return sum;
    }

    uint32_t WindStarts(const ZoneSet& zones, uint32_t tick, const glm::ivec3& min, const glm::ivec3& max) {
        uint32_t n = 0;
        zones.ForEachLive(tick, min * 16, max * 16 - 1, [&](const Zone& z) { n += IsWind(z.kind) && z.startTick == tick ? 1u : 0u; });
        return n;
    }

    bool WindMeets(const ZoneSet& zones, uint32_t tick, const glm::ivec3& min, const glm::ivec3& max) {
        bool met = false;
        zones.ForEachLive(tick, min * 16, max * 16 - 1, [&met](const Zone& z) {
            met = met || IsWind(z.kind);
        });
        return met;
    }

    uint32_t CountFeet(std::span<const glm::vec3> feet, float voxelSize, const glm::ivec3& min, const glm::ivec3& max) {
        uint32_t count = 0;
        for (const glm::vec3& f : feet) {
            // The voxel the feet stand in (the feet are on its floor): quantised before any compare.
            const glm::ivec3 v(static_cast<int>(std::floor(f.x / voxelSize)), static_cast<int>(std::floor(f.y / voxelSize + 0.01f)),
                               static_cast<int>(std::floor(f.z / voxelSize)));
            if (v.x >= min.x && v.y >= min.y && v.z >= min.z && v.x < max.x && v.y < max.y && v.z < max.z) ++count;
        }
        return count;
    }

    int ScaleSide(uint32_t first, uint32_t second) {
        if (first > second + kScaleDeadband) return 1;
        return second > first + kScaleDeadband ? -1 : 0;
    }

    bool SensorHolds(const Sensor& sensor, uint32_t count) {
        if (sensor.kind == SensorKind::Clear) return count < std::max<uint32_t>(sensor.threshold, 1);
        if (sensor.kind == SensorKind::Wind) return count != 0;
        return count >= std::max<uint32_t>(sensor.threshold, 1);
    }

    namespace {
        /// What every builder leaves to do: the box of the matter and the solution's ticks.
        void FinishTemplate(PuzzleTemplate& t, const glm::ivec3& origin) {
            t.origin = origin;
            t.region.anchor = origin;
            t.min = t.max = origin;
            for (const WorldOp& op : t.region.ops) {
                t.min = glm::min(t.min, op.min);
                t.max = glm::max(t.max, op.max);
            }
            t.solveTicks = 0;
            for (const PuzzleStep& step : t.solution) t.solveTicks += step.waitTicks;
        }

        Element ElementOfNiche(voxel::ShrineElement e) {
            switch (e) {
                case voxel::ShrineElement::Metal: return Element::Metal;
                case voxel::ShrineElement::Thermal: return Element::Thermal;
                case voxel::ShrineElement::Pressure: return Element::Pressure;
                case voxel::ShrineElement::Frost: return Element::Frost;
            }
            return Element::Metal;
        }
    }

    bool TurnPuzzle(PuzzleTemplate& t, int steps, float voxelSize) {
        steps &= 3;
        if (!t.hatches.empty() || !t.region.ropes.empty() || !t.region.objects.empty()) return false;
        for (const WorldOp& op : t.region.ops)
            if (op.kind != WorldOpKind::FillBox) return false;
        const glm::dvec3 middle = glm::dvec3(t.origin) * static_cast<double>(voxelSize);
        for (int k = 0; k < steps; ++k) {
            // (x, z) -> (-z, x): a corner goes to a corner, so a box stays the same box of voxels.
            const auto corner = [&](const glm::ivec3& v) { return glm::ivec3(t.origin.x - (v.z - t.origin.z), v.y, t.origin.z + (v.x - t.origin.x)); };
            const auto box = [&](glm::ivec3& min, glm::ivec3& max) {
                const glm::ivec3 a = corner(min), b = corner(max);
                min = glm::min(a, b);
                max = glm::max(a, b);
            };
            const auto point = [&](glm::dvec3& p) { p = glm::dvec3(middle.x - (p.z - middle.z), p.y, middle.z + (p.x - middle.x)); };
            for (WorldOp& op : t.region.ops) box(op.min, op.max);
            for (TemplateLight& l : t.region.lights) point(l.position);
            for (TemplateMechanism& tm : t.region.mechanisms) {
                tm.spawnVoxel = corner(tm.spawnVoxel);
                tm.quarterTurns = static_cast<uint8_t>((tm.quarterTurns + 3) & 3);   // a turn about +y goes from +z to +x
            }
            for (PuzzleDeviceSpec& d : t.devices) {
                box(d.sensor.min, d.sensor.max);
                box(d.fuelMin, d.fuelMax);
                point(d.middle);
            }
            for (PuzzleStep& s : t.solution) {
                point(s.stand);
                point(s.aim);
            }
            for (glm::dvec3* p : {&t.region.spawn, &t.view, &t.viewAt, &t.approach}) point(*p);
        }
        FinishTemplate(t, t.origin);
        return true;
    }

    PuzzleTemplate BuildShrinePuzzle(voxel::ShrineLayout layout, const std::array<voxel::ShrineElement, 2>& elements, int turn,
                                     const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin) {
        PuzzleTemplate t;
        t.name = std::string("shrine-of-") + voxel::ShrineElementName(elements[0]) + "-and-" + voxel::ShrineElementName(elements[1]);
        Builder b{t, m, voxelSize, origin};
        ShrinePuzzle(b, layout, ElementOfNiche(elements[0]), ElementOfNiche(elements[1]));
        FinishTemplate(t, origin);
        TurnPuzzle(t, turn + 3, voxelSize);   // a site's turn 0 looks to +x, the template's frame to +z
        return t;
    }

    PuzzleTemplate BuildCellarPuzzle(int turn, const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin) {
        PuzzleTemplate t;
        t.name = "ruin-cellar";
        Builder b{t, m, voxelSize, origin};
        CellarPuzzle(b);
        FinishTemplate(t, origin);
        TurnPuzzle(t, turn + 3, voxelSize);
        return t;
    }

    PuzzleTemplate BuildMazePuzzle(const voxel::MineMaze& maze, int lock, const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin) {
        const voxel::MineMazeLock& l = maze.locks[static_cast<size_t>(lock)];
        PuzzleTemplate t;
        t.name = lock == 0 ? "maze-runes" : lock == 1 ? "maze-thicket" : "sealed-ledger";
        Builder b{t, m, voxelSize, origin};
        if (lock == 0) {
            MazePair(b, ElementOfNiche(maze.elements[0]), ElementOfNiche(maze.elements[1]), static_cast<double>(l.doorX));
        } else if (lock == 1) {
            MazeThicket(b, static_cast<double>(l.doorX));
        } else {
            CellarPuzzle(b);
            std::vector<uint8_t> inputs = t.devices.back().inputs;   // the cellar's seal is its last device
            b.SealInDoor(std::move(inputs), true, -8.75);
        }
        FinishTemplate(t, origin);
        TurnPuzzle(t, l.turn, voxelSize);
        return t;
    }

    std::vector<PuzzlePlacement> PlanLandPuzzles(const voxel::LandStructures& structures, const voxel::WorldMaterials& m, float voxelSize) {
        std::vector<PuzzlePlacement> out;
        uint32_t shrines = 0, cellars = 0;
        bool mazeTaken = false;   // a land has one mine
        // The structures' floors and middles lie on voxel planes: the nearest voxel corner is theirs.
        const auto voxelOf = [&](const glm::vec3& p) { return glm::ivec3(glm::floor(p / voxelSize + 0.5f)); };
        for (const voxel::LandStructureSite& site : structures.sites) {
            PuzzlePlacement p;
            const voxel::TallyShrine s = voxel::TallyShrineOf(site);
            const voxel::RuinCellar c = voxel::RuinCellarOf(site);
            if (const voxel::MineMaze maze = voxel::MineMazeOf(site); maze.placed && !mazeTaken) {
                mazeTaken = true;
                for (int lock = 0; lock < 3; ++lock) {
                    PuzzlePlacement q;
                    q.key = kMazePuzzleKey + static_cast<uint32_t>(lock);
                    q.t = BuildMazePuzzle(maze, lock, m, voxelSize, voxelOf(maze.locks[static_cast<size_t>(lock)].middle));
                    q.t.approach = glm::dvec3(maze.locks[static_cast<size_t>(lock)].approach);
                    q.tally = lock == 2;
                    out.push_back(std::move(q));
                }
                continue;
            }
            if ((s.placed && shrines == kPuzzleKeysOfAKind) || (c.placed && cellars == kPuzzleKeysOfAKind)) {
                Log::Warn("Puzzle: no key left for the {} at ({:.0f}, {:.0f}) m: it stands without its puzzle", s.placed ? "shrine" : "cellar", site.at.x, site.at.y);
                continue;
            }
            if (s.placed) {
                p.key = kShrinePuzzleKey + shrines++;
                p.t = BuildShrinePuzzle(s.layout, s.elements, site.turn, m, voxelSize, voxelOf({site.at.x, site.ground, site.at.y}));
                p.t.approach = glm::dvec3(s.door);
            } else if (c.placed) {
                p.key = kCellarPuzzleKey + cellars++;
                p.t = BuildCellarPuzzle(site.turn, m, voxelSize, voxelOf(c.middle));
                p.t.approach = glm::dvec3(c.door);
            } else {
                continue;
            }
            out.push_back(std::move(p));
        }
        return out;
    }

    bool NearPuzzleMatter(const PuzzleTemplate& t, const glm::dvec3& feet, float voxelSize) {
        const double vs = static_cast<double>(voxelSize);
        return std::any_of(t.region.ops.begin(), t.region.ops.end(), [&](const WorldOp& op) {
            return glm::all(glm::greaterThan(feet, glm::dvec3(op.min) * vs - 1.0)) && glm::all(glm::lessThan(feet, glm::dvec3(op.max) * vs + 1.0));
        });
    }

    std::span<const std::string_view> PuzzleTemplateNames() {
        static const std::array<std::string_view, kTemplates.size()> names = [] {
            std::array<std::string_view, kTemplates.size()> out;
            for (size_t i = 0; i < out.size(); ++i) out[i] = kTemplates[i].first;
            return out;
        }();
        return names;
    }

    bool BuildPuzzleTemplate(std::string_view name, const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin,
                             PuzzleTemplate& out) {
        out = PuzzleTemplate{};
        out.name = std::string(name);
        Builder b{out, m, voxelSize, origin};
        bool known = false;
        for (const auto& [n, build] : kTemplates)
            if (n == name) {
                build(b);
                known = true;
            }
        if (!known) return false;
        FinishTemplate(out, origin);
        out.approach = b.Metres(0.0, 0.0, 14.0);   // outside every pad, south of it
        return true;
    }

    uint64_t PuzzleTableHash() {
        static const uint64_t hash = [] {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials m = voxel::RegisterDefaultWorldMaterials(scratch);
            uint64_t h = voxel::HashMix64(0x50555a5aull, kQuestPlanRevision);   // "PUZZ"; the quests lead to the same sites
            const auto mix = [&h](int64_t v) { h = voxel::HashMix64(h, static_cast<uint64_t>(v)); };
            const auto mixV = [&mix](const glm::ivec3& v) {
                for (int a = 0; a < 3; ++a) mix(v[a]);
            };
            const auto mixM = [&mix](const glm::dvec3& v) {   // metres, to 1/1024
                for (int a = 0; a < 3; ++a) mix(std::llround(v[a] * 1024.0));
            };
            std::vector<PuzzleTemplate> all;
            for (const auto& [name, build] : kTemplates) {
                PuzzleTemplate t;
                if (BuildPuzzleTemplate(name, m, voxel::kDefaultVoxelSize, glm::ivec3(0), t)) all.push_back(std::move(t));
            }
            for (int layout = 0; layout < voxel::kShrineLayouts; ++layout)
                for (int a = 0; a < 4; ++a)
                    for (int b = a + 1; b < 4; ++b)
                        all.push_back(BuildShrinePuzzle(static_cast<voxel::ShrineLayout>(layout), {static_cast<voxel::ShrineElement>(a), static_cast<voxel::ShrineElement>(b)},
                                                        layout, m, voxel::kDefaultVoxelSize, glm::ivec3(0)));
            all.push_back(BuildCellarPuzzle(3, m, voxel::kDefaultVoxelSize, glm::ivec3(0)));
            for (int lock = 0; lock < 3; ++lock) {
                voxel::MineMaze maze;
                maze.elements = {voxel::ShrineElement::Metal, voxel::ShrineElement::Pressure};
                for (voxel::MineMazeLock& l : maze.locks) l.doorX = 2.25f;
                all.push_back(BuildMazePuzzle(maze, lock, m, voxel::kDefaultVoxelSize, glm::ivec3(0)));
            }
            for (const PuzzleTemplate& t : all) {
                for (const char c : t.name) mix(c);
                for (const WorldOp& op : t.region.ops) {
                    mixV(op.min);
                    mixV(op.max);
                    mix(op.id);
                }
                for (const TemplateMechanism& tm : t.region.mechanisms) {
                    const scene::MechanismDesc& d = tm.desc;
                    mixV(tm.spawnVoxel);
                    mixV(d.pivotQ);
                    mixV(tm.model->Volume().Size());
                    for (const int v : {int{static_cast<uint8_t>(d.kind)}, int{d.flags}, int{d.axis}, int{d.minPos}, int{d.maxPos}, int{d.openTicks},
                                        int{d.closeTicks}, int{d.element}, int{d.form}, int{d.inOrder}, int{d.want}, int{tm.quarterTurns}})
                        mix(v);
                    for (const uint8_t id : tm.model->Volume().Data()) mix(id);
                }
                for (const PuzzleDeviceSpec& d : t.devices) {
                    mix(d.mechanism);
                    mix(static_cast<int64_t>(d.sensor.kind));
                    mixV(d.sensor.min);
                    mixV(d.sensor.max);
                    for (const int v : {int{d.sensor.threshold}, int{d.sensor.holdTicks}, int{d.sensor.armTicks}, int{d.fuel}, int{d.pan}, int{d.ownKg}}) mix(v);
                    mixV(d.fuelMin);
                    mixV(d.fuelMax);
                    for (const uint8_t input : d.inputs) mix(input);
                    mix(-1);
                }
                for (const PuzzleHatchSpec& hatch : t.hatches) {
                    mixV(hatch.perch);
                    mix(hatch.device);
                    mixV(hatch.model->Volume().Size());
                    for (const uint8_t id : hatch.model->Volume().Data()) mix(id);
                }
                for (const PuzzleStep& s : t.solution) {
                    mixM(s.stand);
                    mixM(s.aim);
                    for (const int v : {int{s.walk}, int{s.run}, int{s.cast}, int{s.spell}, int{s.device}}) mix(v);
                    mix(s.waitTicks);
                }
            }
            return h;
        }();
        return hash;
    }

    std::string DeviceName(Element element, Form form, scene::MechanismKind kind) {
        static constexpr std::array<const char*, 4> kElement = {"METAL", "THERMAL", "PRESSURE", "FROST"};
        static constexpr std::array<const char*, 4> kForm = {"BASIN", "CHIMNEY", "EYE", "FACE"};
        const char* shape = kForm[static_cast<size_t>(form) & 3];
        switch (kind) {
            case scene::MechanismKind::Seal: return "SEAL";
            case scene::MechanismKind::Brazier: shape = "BRAZIER"; break;
            case scene::MechanismKind::Plate: shape = "PLATE"; break;
            case scene::MechanismKind::Vane: shape = "VANE"; break;
            case scene::MechanismKind::Scale: shape = "PULLEY"; break;
            default: break;
        }
        return std::string(kElement[static_cast<size_t>(element) & 3]) + " " + shape;
    }

    std::shared_ptr<voxel::VoxelModel> MakeDeviceGlyph(const scene::MechanismDesc& desc, const glm::ivec3& size, bool lit,
                                                       const voxel::WorldMaterials& m) {
        const size_t e = static_cast<size_t>(desc.element) & 3;
        const uint8_t id = lit ? m.glyphLit[e] : m.glyphDark[e];
        bool any = false;
        auto model = MakeModel(size, lit ? "glyph lit" : "glyph", [&](int x, int y, int z) {
            const bool in = IsGlyph(desc.kind, static_cast<Form>(desc.form & 3), size, x, y, z);
            any = any || in;
            return in ? id : uint8_t{0};
        });
        return any ? model : nullptr;
    }

    void PuzzleStore::Put(uint32_t site, uint32_t device, const Entry& entry) {
        m_Entries[(static_cast<uint64_t>(site) << 32) | device] = entry;
    }

    const PuzzleStore::Entry* PuzzleStore::Find(uint32_t site, uint32_t device) const {
        const auto it = m_Entries.find((static_cast<uint64_t>(site) << 32) | device);
        return it == m_Entries.end() ? nullptr : &it->second;
    }

    void PuzzleStore::ForgetSite(uint32_t site) {
        const uint64_t lo = static_cast<uint64_t>(site) << 32;
        m_Entries.erase(m_Entries.lower_bound(lo), m_Entries.lower_bound(lo + (uint64_t{1} << 32)));
    }

    bool StampPuzzle(Simulation& simulation, Puzzles& puzzles, const PuzzleTemplate& t, uint32_t key, bool applyOps) {
        for (const PuzzleSite& s : puzzles.sites)
            if (s.key == key) {
                Log::Warn("Puzzle: site {} is taken ({})", key, s.name);
                return false;
            }
        if (!puzzles.idsReady) {
            puzzles.ids = MakeSensorIds(simulation.Materials(), simulation.WorldMaterialIds());
            puzzles.idsReady = true;
        }
        for (const PuzzleDeviceSpec& d : t.devices) {
            const glm::ivec3 extent = d.sensor.max - d.sensor.min;
            if (d.kind == scene::MechanismKind::Scale) {
                // A pair: each names the other, and an empty box feels nothing.
                const auto pair = static_cast<size_t>(d.pan);
                if (d.pan < 0 || pair >= t.devices.size() || t.devices[pair].kind != d.kind || &t.devices[pair] == &d ||
                    t.devices[pair].pan != static_cast<int32_t>(&d - t.devices.data()) || d.sensor.kind != SensorKind::Weight) {
                    Log::Error("Puzzle: {}: a scale without its other pan", t.name);
                    return false;
                }
            }
            const bool feels = d.kind != scene::MechanismKind::Seal && !(d.kind == scene::MechanismKind::Scale && extent == glm::ivec3(0));
            if (feels &&
                (glm::any(glm::lessThanEqual(extent, glm::ivec3(0))) || glm::any(glm::greaterThan(extent, glm::ivec3(kSensorMaxExtent))))) {
                Log::Error("Puzzle: {}: a sensor box of {} x {} x {} voxels (1..{} per axis)", t.name, extent.x, extent.y, extent.z, kSensorMaxExtent);
                return false;
            }
            if (d.mechanism >= t.region.mechanisms.size() || d.inputs.size() > scene::kMaxSealInputs) return false;
            for (const uint8_t input : d.inputs)
                if (input >= t.devices.size() || t.devices[input].kind == scene::MechanismKind::Seal) return false;
        }
        if (applyOps) ApplyTemplateOps(simulation, t.region);

        for (const PuzzleHatchSpec& h : t.hatches)
            if (!h.model || h.device >= t.devices.size() || t.devices[h.device].sensor.kind != SensorKind::Clear) return false;

        // The mechanisms start at the store's state. A model is baked into one simulation's chunk store: each stamp makes
        // its own.
        const PuzzleStore& store = puzzles.Store();
        RegionTemplate region = t.region;
        region.ops.clear();
        for (TemplateMechanism& tm : region.mechanisms)
            tm.model = std::make_shared<voxel::VoxelModel>(tm.model->Volume(), tm.model->Palette(), tm.model->Name());
        for (uint32_t i = 0; i < t.devices.size(); ++i)
            if (const PuzzleStore::Entry* e = store.Find(key, i)) region.mechanisms[t.devices[i].mechanism].initialPos = e->pos;
        const std::vector<scene::Entity> made = CreateTemplateMechanisms(simulation, region);
        bool ok = made.size() == region.mechanisms.size();
        for (const scene::Entity e : made) ok = ok && e != scene::kNoEntity;
        if (!ok) {
            for (const scene::Entity e : made)
                if (e != scene::kNoEntity) simulation.Scene().Destroy(e);
            Log::Error("Puzzle: {}: its devices could not be made", t.name);
            return false;
        }

        PuzzleSite site;
        if (applyOps && !t.region.lights.empty()) site.lights = CreateTemplateLights(simulation, t.region);
        site.key = key;
        site.name = t.name;
        site.stampedTick = simulation.Tick();
        bool allOpen = true, anySeal = false;
        for (uint32_t i = 0; i < t.devices.size(); ++i) {
            PuzzleDevice d;
            d.spec = t.devices[i];
            d.entity = made[d.spec.mechanism];
            d.changed = simulation.Tick();
            d.shown = 0;
            if (const PuzzleStore::Entry* e = store.Find(key, i)) {
                d.lit = (e->flags & (PuzzleEntry_Lit | PuzzleEntry_Open)) != 0;
                d.spent = (e->flags & PuzzleEntry_Spent) != 0;
                d.lastHeld = e->lastHeld;
                d.shown = e->pos;
            }
            if (d.spec.kind == scene::MechanismKind::Seal) {
                anySeal = true;
                allOpen = allOpen && d.lit;
                if (scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(d.entity))
                    for (const uint8_t input : d.spec.inputs) m->inputs[m->inputCount++] = made[t.devices[input].mechanism];
            }
            site.devices.push_back(std::move(d));
        }
        site.solved = anySeal && allOpen;
        for (const PuzzleHatchSpec& h : t.hatches) site.hatches.push_back({h, scene::kNoEntity, simulation.Tick(), 0, 0});
        puzzles.sites.push_back(std::move(site));
        return true;
    }

    namespace {
        PuzzleStore::Entry EntryOf(const PuzzleDevice& d) {
            PuzzleStore::Entry e;
            e.pos = std::max<int16_t>(d.shown, 0);
            if (d.lit) e.flags = d.spec.kind == scene::MechanismKind::Seal ? PuzzleEntry_Open : PuzzleEntry_Lit;
            if (d.spent) e.flags |= PuzzleEntry_Spent;
            e.lastHeld = d.lastHeld;
            return e;
        }

        void SaveSite(PuzzleStore& store, const PuzzleSite& site) {
            for (uint32_t i = 0; i < site.devices.size(); ++i) {
                const PuzzleStore::Entry e = EntryOf(site.devices[i]);
                if (e.flags != 0 || e.pos != 0 || store.Find(site.key, i)) store.Put(site.key, i, e);
            }
        }

        /// Tests the sensor of `d` when it is due and keeps its condition (holds, holdSince, lastHeld, count).
        void TestDevice(const Simulation& simulation, Puzzles& puzzles, PuzzleDevice& d, uint32_t tick, std::span<const glm::vec3> feet) {
            const voxel::World& world = simulation.World();
            const Sensor& s = d.spec.sensor;
            bool test = false;
            uint32_t count = d.count;
            if (IsVoxelSensor(s.kind)) {
                // A chunk that is not loaded reads as air: no matter there is no proof that it is gone.
                if ((s.kind == SensorKind::Clear || s.kind == SensorKind::Shatter) && !VoxelBoxLoaded(world, s.min, s.max)) return;
                const uint64_t key = RevisionKey(world, s.min, s.max);
                // What broke is seen by one test only: the next one counts again.
                if (!d.tested || key != d.revisionKey || (s.kind == SensorKind::Shatter && d.count != 0)) {
                    d.revisionKey = key;
                    d.changed = tick;
                    d.fuelDue = true;
                    const glm::ivec3 extent = s.max - s.min;
                    puzzles.stats.maxScanVoxels = std::max(puzzles.stats.maxScanVoxels, static_cast<uint32_t>(extent.x * extent.y * extent.z));
                    ++puzzles.stats.voxelTests;
                    if (s.kind == SensorKind::Shatter) {
                        uint32_t rimed = 0, matter = 0;
                        ForEachId(world, s.min, s.max, [&](uint8_t id, uint32_t n) {
                            const uint8_t bits = puzzles.ids.bits[id];
                            rimed += (bits & kBitRimed) != 0 ? n : 0u;
                            matter += (bits & (kBitRimed | kBitRimeable)) != 0 ? n : 0u;
                        });
                        // Rime that thaws leaves its matter, and matter that breaks without rime leaves no rime behind.
                        count = d.tested ? std::min(d.rimed - std::min(d.rimed, rimed), d.matter - std::min(d.matter, matter)) : 0u;
                        d.rimed = rimed;
                        d.matter = matter;
                        test = true;
                    } else if (s.kind == SensorKind::Weight) {
                        d.conjured = ConjuredWeight(world, puzzles.ids, s.min, s.max);
                    } else {
                        count = CountSensorVoxels(world, puzzles.ids, s.kind, s.min, s.max);
                        // The douse: cold in the bowl puts a brazier out at once and keeps it out.
                        if (d.spec.kind == scene::MechanismKind::Brazier &&
                            CountSensorVoxels(world, puzzles.ids, SensorKind::Cold, s.min, s.max) >= kDouseVoxels) {
                            count = 0;
                            d.lit = false;
                        }
                        test = true;
                    }
                } else {
                    ++puzzles.stats.skipped;
                }
            } else if (s.kind == SensorKind::Wind) {
                count = WindMeets(simulation.Zones(), tick, s.min, s.max) ? 1u : 0u;
                test = true;
            }
            if ((s.kind == SensorKind::Presence || s.kind == SensorKind::Weight) && (!d.tested || tick >= d.lastPresence + kPresenceTestTicks)) {
                d.lastPresence = tick;
                count = CountFeet(feet, world.VoxelSize(), s.min, s.max);
                if (s.kind == SensorKind::Weight) count = count * kPlayerWeight + d.conjured + BodiesWeight(simulation, s.min, s.max);
                test = true;
            }
            if (test) {
                ++puzzles.stats.tests;
                const bool holds = SensorHolds(s, count);
                if (holds && (!d.holds || !d.tested)) d.holdSince = tick;
                d.holds = holds;
                d.count = count;
                d.tested = true;
            }
            if (d.holds) d.lastHeld = tick;
            else d.spent = false;
        }

        /// A dark device whose condition does not hold gets its worn matter back (a brazier its timber, a face its dais),
        /// once its chunks rested for kRefuelTicks and nobody stands in it.
        void Refuel(Simulation& simulation, const PuzzleSite& site, PuzzleDevice& d, uint32_t tick, std::span<const glm::vec3> feet,
                    std::vector<WorldOp>* ops) {
            if (d.spec.fuel == 0 || !d.fuelDue || d.lit || d.holds || tick < d.changed + kRefuelTicks) return;
            const voxel::World& world = simulation.World();
            // Nor beside it: a player's capsule reaches 0.3 m past the voxel of its feet.
            const glm::ivec3 beside(static_cast<int>(std::ceil(0.3f / world.VoxelSize())), 0, static_cast<int>(std::ceil(0.3f / world.VoxelSize())));
            if (CountFeet(feet, world.VoxelSize(), d.spec.fuelMin - beside, d.spec.fuelMax + beside) != 0) return;
            const glm::ivec3 extent = d.spec.fuelMax - d.spec.fuelMin;
            if (!VoxelBoxLoaded(world, d.spec.fuelMin, d.spec.fuelMax)) return;
            uint32_t full = 0;
            ForEachId(world, d.spec.fuelMin, d.spec.fuelMax, [&](uint8_t id, uint32_t n) { full += id == d.spec.fuel ? n : 0u; });
            if (full == static_cast<uint32_t>(extent.x * extent.y * extent.z)) {
                d.fuelDue = false;
                return;
            }
            d.changed = tick;   // an operation the server refuses is tried again after the same rest
            const WorldOp op = WorldOp::Box(d.spec.fuelMin, d.spec.fuelMax, d.spec.fuel);
            Log::Info("Puzzle: {} (site {}): device {} has its matter back at tick {}", site.name, site.key, &d - site.devices.data(), tick);
            if (ops) ops->push_back(op);
            else ApplyOp(simulation.World(), op);
        }

        void DestroyEntity(Simulation& simulation, scene::Entity e) {
            scene::Scene& scene = simulation.Scene();
            if (e == scene::kNoEntity || !scene.IsValid(e)) return;
            if (scene.TryGet<scene::NetId>(e)) Despawn(simulation, e, scene::DespawnReason::Destroyed);
            else scene.Destroy(e);
        }

        /// One crate for each hatch of an unsolved site: made when there is none, and again when the old one broke, lies too
        /// far away, or fell off a carrier that is still whole.
        void StepHatch(Simulation& simulation, Puzzles& puzzles, const PuzzleSite& site, PuzzleHatch& h, uint32_t tick) {
            if (tick < h.nextTry) return;
            h.nextTry = tick + kPresenceTestTicks;
            scene::Scene& scene = simulation.Scene();
            const double vs = static_cast<double>(simulation.World().VoxelSize());
            const glm::ivec3 size = h.spec.model->Volume().Size();
            if (h.crate != scene::kNoEntity && scene.IsValid(h.crate)) {
                const scene::RigidBody* rigid = scene.TryGet<scene::RigidBody>(h.crate);
                const scene::VoxelBody* body = scene.TryGet<scene::VoxelBody>(h.crate);
                // By weight: a crate that lost its iron may be too light for its plate with most of its voxels left.
                const voxel::MaterialLibrary& materials = simulation.Materials();
                // A blow gives the body a new model: an unchanged one is not weighed again.
                if (body && body->model && body->model != h.weighed) {
                    h.weighed = body->model;
                    h.whole = BodyWeight(materials, *body->model, simulation.World().VoxelSize()) * 4 >=
                              BodyWeight(materials, *h.spec.model, simulation.World().VoxelSize()) * 3;
                }
                if (rigid && body && body->model && h.whole) {
                    const glm::dvec3 off = glm::dvec3(simulation.Physics().GetBounds(rigid->body).Center()) -
                                           (glm::dvec3(h.spec.perch) + 0.5 * glm::dvec3(size)) * vs;
                    const double metres = glm::length(off);
                    const bool held = scene.TryGet<scene::Held>(h.crate) != nullptr;
                    if (held || metres < 0.5) h.onPerch = tick;
                    const uint32_t wait = site.devices[h.spec.device].holds ? kHatchIdleTicks : kHatchReturnTicks;
                    if (held || (metres <= kHatchLeashMetres && tick < h.onPerch + wait)) return;
                }
                DestroyEntity(simulation, h.crate);
            }
            h.crate = scene::kNoEntity;
            h.weighed.reset();
            h.nextTry = tick + kHatchRetryTicks;
            if (!VoxelBoxLoaded(simulation.World(), h.spec.perch - 1, h.spec.perch + size + 1)) return;
            // Conjured matter in the cage would throw the crate out.
            uint32_t filled = 0;
            ForEachId(simulation.World(), h.spec.perch, h.spec.perch + size, [&](uint8_t id, uint32_t n) { filled += (puzzles.ids.bits[id] & 8) != 0 ? n : 0u; });
            if (filled != 0) return;
            if (simulation.Config().replication.enabled && TakePieceSlot(simulation) != PieceSlot::Replicate) return;
            scene::VoxelObjectDesc desc;
            // A model is baked into one simulation's chunk store: each crate has its own.
            desc.model = std::make_shared<voxel::VoxelModel>(h.spec.model->Volume(), h.spec.model->Palette(), h.spec.model->Name());
            desc.position = glm::vec3(glm::dvec3(h.spec.perch) * vs);
            h.crate = scene.CreateVoxelObject(desc);
            if (h.crate == scene::kNoEntity) return;
            if (simulation.Config().replication.enabled) Replicate(simulation, h.crate, true);
            h.onPerch = tick;
            h.nextTry = tick + kPresenceTestTicks;
            ++h.made;
            puzzles.crates.push_back(h.crate);
            Log::Info("Puzzle: {} (site {}): crate {} on its perch at tick {}", site.name, site.key, h.made, tick);
        }
    }

    void SavePuzzles(Puzzles& puzzles) {
        for (const PuzzleSite& site : puzzles.sites) SaveSite(puzzles.Store(), site);
    }

    void RemovePuzzle(Simulation& simulation, Puzzles& puzzles, uint32_t key) {
        scene::Scene& scene = simulation.Scene();
        for (auto it = puzzles.sites.begin(); it != puzzles.sites.end(); ++it) {
            if (it->key != key) continue;
            SaveSite(puzzles.Store(), *it);
            const auto destroy = [&simulation](scene::Entity e) { DestroyEntity(simulation, e); };
            for (const PuzzleDevice& d : it->devices) {
                if (d.entity != scene::kNoEntity && scene.IsValid(d.entity))
                    if (const PuzzleGlyphs* g = scene.TryGet<PuzzleGlyphs>(d.entity)) {
                        const PuzzleGlyphs glyphs = *g;
                        destroy(glyphs.dark);
                        destroy(glyphs.lit);
                    }
                destroy(d.entity);
            }
            for (const PuzzleHatch& h : it->hatches) destroy(h.crate);
            for (const scene::Entity e : it->lights) destroy(e);
            puzzles.sites.erase(it);
            return;
        }
    }

    std::vector<PuzzleEvent> StepPuzzles(Simulation& simulation, Puzzles& puzzles, uint32_t tick, std::span<const glm::vec3> feet,
                                         uint32_t leadTicks, std::vector<MechanismChange>* changes, std::vector<WorldOp>* ops) {
        std::vector<PuzzleEvent> events;
        puzzles.crates.clear();
        const uint32_t start = tick + leadTicks;
        for (PuzzleSite& site : puzzles.sites) {
            std::vector<uint8_t> was(site.devices.size());
            for (size_t i = 0; i < site.devices.size(); ++i) was[i] = site.devices[i].lit ? 1 : 0;

            // 1. The sensors that are due, and what each device wants: lit after armTicks of its condition, dark holdTicks
            //    after it stops. A solved site keeps its devices lit.
            for (PuzzleDevice& d : site.devices) {
                if (d.spec.kind == scene::MechanismKind::Seal) continue;
                const Sensor& s = d.spec.sensor;
                if (d.spec.kind == scene::MechanismKind::Vane) {
                    // A wind that starts while the wheel stands turns it by a quarter; a solved site's stays.
                    const scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(d.entity);
                    if (!m || m->track.count == 0) continue;
                    ++puzzles.stats.tests;
                    const bool rest = AtRest(*m, tick);
                    d.lit = site.solved || (rest && AtWanted(*m, d.shown));
                    if (!site.solved && rest && WindStarts(simulation.Zones(), tick, s.min, s.max) != 0) {
                        d.shown = static_cast<int16_t>(d.shown % 4096 + 1024);
                        ++d.count;
                        d.lit = false;
                        Drive(simulation, d.entity, d.shown, start, changes);
                    }
                    continue;
                }
                if (d.spec.kind == scene::MechanismKind::Scale) {
                    if (d.spec.sensor.max != d.spec.sensor.min) TestDevice(simulation, puzzles, d, tick, feet);
                    continue;
                }
                TestDevice(simulation, puzzles, d, tick, feet);
                if (site.solved) d.lit = true;
                else if (d.holds && !d.spent && tick >= d.holdSince + s.armTicks) d.lit = true;
                else if (!d.holds && d.lit && tick >= d.lastHeld + s.holdTicks) d.lit = false;
                Refuel(simulation, site, d, tick, feet, ops);
            }

            // [phys-1] The scales, once their loads are tested: the first pan of each pair decides for both. A solved site's
            // stay at their ends.
            for (uint32_t i = 0; i < site.devices.size(); ++i) {
                PuzzleDevice& a = site.devices[i];
                if (a.spec.kind != scene::MechanismKind::Scale || a.spec.pan < static_cast<int32_t>(i)) continue;
                PuzzleDevice& b = site.devices[static_cast<size_t>(a.spec.pan)];
                if (site.solved || std::max(a.lastPresence, b.lastPresence) == tick)
                    DriveScale(simulation, a, b, site.solved ? 1 : ScaleSide(a.count + a.spec.ownKg, b.count + b.spec.ownKg), start, changes);
                const scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(a.entity);
                a.lit = b.lit = m && a.shown == m->desc.maxPos;
            }

            // 2. Seals: a wrong order puts every input of an ordered one out; every input lit opens it, for good (until its
            //    cell resets).
            bool allOpen = true, anySeal = false;
            for (uint32_t i = 0; i < site.devices.size(); ++i) {
                PuzzleDevice& seal = site.devices[i];
                if (seal.spec.kind != scene::MechanismKind::Seal) continue;
                anySeal = true;
                const scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(seal.entity);
                if (!seal.lit && m && m->desc.inOrder) {
                    bool before = true, wrong = false;
                    for (const uint8_t input : seal.spec.inputs) {
                        const PuzzleDevice& d = site.devices[input];
                        wrong = wrong || (d.lit && was[input] == 0 && !before);
                        before = before && d.lit;
                    }
                    if (wrong) {
                        for (const uint8_t input : seal.spec.inputs) {
                            PuzzleDevice& d = site.devices[input];
                            d.lit = false;
                            d.spent = d.holds;
                        }
                        events.push_back({PuzzleEvent::Kind::Reset, site.key, i, tick});
                    }
                }
                if (!seal.lit) {
                    bool all = !seal.spec.inputs.empty();
                    for (const uint8_t input : seal.spec.inputs) all = all && site.devices[input].lit;
                    if (all) {
                        seal.shown = m ? m->desc.maxPos : int16_t{0};
                        Drive(simulation, seal.entity, seal.shown, start, changes);
                        seal.lit = true;
                        events.push_back({PuzzleEvent::Kind::Opened, site.key, i, tick});
                    }
                }
                allOpen = allOpen && seal.lit;
            }

            // 3. The devices go to their ends: lit at maxPos (a little under it in the last seconds of a hold), dark at 0 or,
            //    while a count grows, part of the way to the half.
            for (uint32_t i = 0; i < site.devices.size(); ++i) {
                PuzzleDevice& d = site.devices[i];
                if (d.spec.kind == scene::MechanismKind::Seal) continue;
                if (d.lit != (was[i] != 0)) events.push_back({d.lit ? PuzzleEvent::Kind::Lit : PuzzleEvent::Kind::Dark, site.key, i, tick});
                if (d.spec.kind == scene::MechanismKind::Vane || d.spec.kind == scene::MechanismKind::Scale) continue;
                const scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(d.entity);
                if (!m) continue;
                const Sensor& s = d.spec.sensor;
                int16_t target = 0;
                if (d.lit) {
                    const bool ending = !site.solved && !d.holds && s.holdTicks != 0 && tick + kRunePulseTicks >= d.lastHeld + s.holdTicks;
                    target = ending ? ShownLitFrom(m->desc.maxPos) : m->desc.maxPos;
                } else if (!d.spent && s.kind != SensorKind::Clear && s.kind != SensorKind::Wind) {
                    const uint32_t threshold = std::max<uint32_t>(s.threshold, 1);
                    target = static_cast<int16_t>(static_cast<uint32_t>(m->desc.maxPos / 2) * std::min(d.count, threshold) / threshold);
                }
                if (target != d.shown) {
                    Drive(simulation, d.entity, target, start, changes);
                    d.shown = target;
                }
            }
            if (anySeal && allOpen && !site.solved) {
                site.solved = true;
                site.solvedTick = tick;
                events.push_back({PuzzleEvent::Kind::Solved, site.key, 0, tick});
            }

            if (!site.solved)
                for (PuzzleHatch& h : site.hatches) StepHatch(simulation, puzzles, site, h, tick);

            // 4. The store: what a re-built device starts with. (The last tick a condition held goes in with each change and
            //    when the site is taken away.)
            for (uint32_t i = 0; i < site.devices.size(); ++i) {
                const PuzzleStore::Entry e = EntryOf(site.devices[i]);
                const PuzzleStore::Entry* old = puzzles.Store().Find(site.key, i);
                if (old ? e.pos != old->pos || e.flags != old->flags : e.flags != 0 || e.pos != 0) puzzles.Store().Put(site.key, i, e);
            }
        }
        return events;
    }

    // ---- A server's sites near its players --------------------------------------------------------------------------

    namespace {
        double NearestPlayer(const PuzzlePlacement& p, std::span<const glm::dvec3> players, float voxelSize) {
            const glm::dvec3 at = glm::dvec3(p.t.origin) * static_cast<double>(voxelSize);
            double best = 1.0e30;
            for (const glm::dvec3& f : players) best = std::min(best, std::hypot(f.x - at.x, f.z - at.z));
            return best;
        }
    }

    bool DeviceSet::Holds(uint32_t key) const {
        for (const PuzzleSite& s : puzzles.sites)
            if (s.key == key) return true;
        return false;
    }

    size_t DeviceSet::Live() const {
        size_t n = 0;
        for (const PuzzleSite& s : puzzles.sites) n += s.devices.size();
        return n;
    }

    DeviceStepResult DeviceSet::Remove(Simulation& simulation, std::span<const PuzzlePlacement> plan, std::span<const glm::dvec3> players,
                                       const std::function<bool(uint32_t)>& claimed, const DeviceBudget& budget) {
        DeviceStepResult out;
        for (const PuzzleSite& s : puzzles.sites) {
            const auto p = std::find_if(plan.begin(), plan.end(), [&](const PuzzlePlacement& q) { return q.key == s.key; });
            if (p == plan.end() || !p->matter || (claimed && claimed(s.key)) || NearestPlayer(*p, players, simulation.World().VoxelSize()) > budget.dropMetres)
                out.removed.push_back(s.key);
        }
        for (const uint32_t key : out.removed) RemovePuzzle(simulation, puzzles, key);
        return out;
    }

    DeviceStepResult DeviceSet::Build(Simulation& simulation, std::span<const PuzzlePlacement> plan, std::span<const glm::dvec3> players,
                                      const std::function<bool(uint32_t)>& taken, const std::function<bool(const PuzzlePlacement&)>& lay,
                                      const DeviceBudget& budget) {
        DeviceStepResult out;
        if (players.empty()) return out;
        std::vector<std::pair<double, const PuzzlePlacement*>> near;
        for (const PuzzlePlacement& p : plan) {
            const double d = NearestPlayer(p, players, simulation.World().VoxelSize());
            if (d > budget.buildMetres || Holds(p.key) || (taken && taken(p.key)) || Live() + p.t.devices.size() > budget.maxLive) continue;
            bool loaded = true;
            const glm::ivec3 lo = voxel::VoxelToChunk(p.t.min), hi = voxel::VoxelToChunk(p.t.max - 1);
            for (int z = lo.z; z <= hi.z && loaded; ++z)
                for (int y = lo.y; y <= hi.y && loaded; ++y)
                    for (int x = lo.x; x <= hi.x && loaded; ++x) loaded = simulation.World().IsChunkLoaded({x, y, z});
            if (loaded) near.emplace_back(d, &p);
        }
        std::stable_sort(near.begin(), near.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        // The nearest one that can be built: a site whose matter must wait does not hold up the others.
        for (const auto& [d, p] : near) {
            if (!p->matter && !(lay && lay(*p))) continue;
            if (StampPuzzle(simulation, puzzles, p->t, p->key, false)) out.built.push_back(p->key);
            break;
        }
        return out;
    }

    // ---- Presentation -----------------------------------------------------------------------------------------------

    bool DeviceShownLit(const scene::Mechanism& m, uint32_t tick) {
        if (m.track.count == 0) return false;
        if (m.desc.kind == scene::MechanismKind::Vane) return AtRest(m, tick) && AtWanted(m, PositionAt(m, tick));
        return PositionAt(m, tick) >= ShownLitFrom(m.desc.maxPos);
    }

    namespace {
        bool HasGlyph(scene::MechanismKind kind) {
            return scene::IsPuzzleKind(kind) && kind != scene::MechanismKind::Seal;
        }

        /// The middle of a device at rest, world metres.
        glm::dvec3 DeviceMiddle(const scene::Mechanism& m, float voxelSize) {
            const MechanismPose pose = PoseAt(m, 0, voxelSize);
            return pose.position + glm::dvec3(pose.rotation * (glm::vec3(m.desc.blockBox.min + m.desc.blockBox.max) * 0.5f * voxelSize));
        }
    }

    void ShowPuzzleGlyphs(Simulation& simulation, uint32_t tick) {
        scene::Scene& scene = simulation.Scene();
        entt::registry& registry = scene.Registry();
        // Glyphs whose device is gone, and devices without glyphs: collected first, the registry changes below.
        std::vector<scene::Entity> orphans, bare;
        for (const auto [entity, g] : registry.view<const GlyphOf>().each())
            if (!scene.IsValid(g.device) || !scene.TryGet<PuzzleGlyphs>(g.device)) orphans.push_back(entity);
        for (const auto [entity, m] : registry.view<const scene::Mechanism>().each())
            if (HasGlyph(m.desc.kind) && m.track.count != 0 && !registry.all_of<PuzzleGlyphs>(entity)) bare.push_back(entity);
        for (const scene::Entity e : orphans) scene.Destroy(e);
        for (const scene::Entity e : bare) {
            const scene::VoxelBody* body = scene.TryGet<scene::VoxelBody>(e);
            if (!body || !body->model) continue;
            const glm::ivec3 size = body->model->Volume().Size();
            const scene::MechanismDesc desc = scene.TryGet<scene::Mechanism>(e)->desc;
            PuzzleGlyphs glyphs;
            for (int lit = 0; lit < 2; ++lit) {
                scene::VoxelObjectDesc o;
                o.model = MakeDeviceGlyph(desc, size, lit != 0, simulation.WorldMaterialIds());
                if (!o.model) continue;
                o.motion = physics::MotionType::Static;
                o.withBody = false;
                o.visible = false;
                const scene::Entity glyph = scene.CreateVoxelObject(o);
                if (glyph == scene::kNoEntity) continue;
                registry.emplace<GlyphOf>(glyph, GlyphOf{e});
                (lit ? glyphs.lit : glyphs.dark) = glyph;
            }
            registry.emplace<PuzzleGlyphs>(e, glyphs);   // also when one could not be made: it is not tried every tick
        }
        const float vs = simulation.World().VoxelSize();
        for (const auto [entity, m, glyphs] : registry.view<const scene::Mechanism, const PuzzleGlyphs>().each()) {
            if (m.track.count == 0) continue;
            bool lit = DeviceShownLit(m, tick);
            // A device that runs out: its glyph pulses (half a second lit, a quarter dark).
            if (lit && m.desc.kind != scene::MechanismKind::Vane && m.track.Newest().targetPos < m.desc.maxPos && tick % 45 >= 30) lit = false;
            // The picture of a tick goes from its pose to the next one's, as the mechanism's body does.
            const MechanismPose a = PoseAt(m, PositionAt(m, tick), vs), b = PoseAt(m, PositionAt(m, tick + 1), vs);
            for (const scene::Entity g : {glyphs.dark, glyphs.lit}) {
                if (g == scene::kNoEntity || !scene.IsValid(g)) continue;
                scene.SetTransform(g, glm::vec3(a.position), a.rotation, true);
                scene.SetTransform(g, glm::vec3(b.position), b.rotation, false);
                if (scene::VoxelBody* v = scene.TryGet<scene::VoxelBody>(g)) v->visible = (g == glyphs.lit) == lit;
            }
        }
    }

    std::string PuzzleHintLine(const Simulation& simulation, const glm::vec3& feet, uint32_t tick, double radius) {
        const scene::Scene& scene = simulation.Scene();
        const float vs = simulation.World().VoxelSize();
        const scene::Mechanism* best = nullptr;
        double bestD2 = radius * radius;
        for (const auto [entity, m] : scene.Registry().view<const scene::Mechanism>().each()) {
            const bool seal = m.desc.kind == scene::MechanismKind::Seal;
            if ((!seal && !HasGlyph(m.desc.kind)) || m.track.count == 0) continue;
            if (seal ? m.track.Newest().targetPos == m.desc.maxPos : DeviceShownLit(m, tick)) continue;
            const glm::dvec3 delta = DeviceMiddle(m, vs) - glm::dvec3(feet);
            const double d2 = delta.x * delta.x + delta.z * delta.z + 0.25 * delta.y * delta.y;
            if (d2 > bestD2) continue;
            if (best && d2 == bestD2) {   // a tie goes by place, never by the registry's order
                const glm::ivec3 p = m.spawnVoxel, q = best->spawnVoxel;
                if (p.x != q.x ? p.x > q.x : p.y != q.y ? p.y > q.y : p.z >= q.z) continue;
            }
            bestD2 = d2;
            best = &m;
        }
        if (!best) return {};
        const scene::MechanismDesc& d = best->desc;
        if (d.kind != scene::MechanismKind::Seal) return DeviceName(static_cast<Element>(d.element & 3), static_cast<Form>(d.form & 3), d.kind);
        uint32_t lit = 0;
        for (uint8_t i = 0; i < best->inputCount; ++i) {
            const scene::Entity input = best->inputs[i];
            const scene::Mechanism* m = input != scene::kNoEntity && scene.IsValid(input) ? scene.TryGet<scene::Mechanism>(input) : nullptr;
            lit += m && DeviceShownLit(*m, tick) ? 1u : 0u;
        }
        return "SEAL: " + std::to_string(lit) + " OF " + std::to_string(best->inputCount) + " LIT" + (d.inOrder ? ", IN ORDER" : "");
    }

    bool SpellFizzles(const Simulation& simulation, SpellId spell, const glm::dvec3& hit, uint32_t tick) {
        const float vs = simulation.World().VoxelSize();
        const Element element = ElementOf(spell);
        bool near = false;
        for (const auto [entity, m] : simulation.Scene().Registry().view<const scene::Mechanism>().each()) {
            if (!HasGlyph(m.desc.kind) || m.track.count == 0) continue;
            const glm::dvec3 d = DeviceMiddle(m, vs) - hit;
            if (glm::dot(d, d) > kFizzleMetres * kFizzleMetres) continue;
            const auto wants = static_cast<Element>(m.desc.element & 3);
            const bool answers = wants == element || (wants == Element::Thermal && spell == kMoltenPour) ||
                                 (m.desc.kind == scene::MechanismKind::Vane && spell == kRisingSpire);
            if (answers) return false;
            near = near || !DeviceShownLit(m, tick);
        }
        return near;
    }
}
