module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.core;
import vortex.voxel;
import vortex.scene;
import vortex.physics;

// Puzzles ([pz-1], engine/docs/design/puzzles.md).
namespace vortex::sim {

    namespace {
        constexpr uint8_t kBitHeat = 1, kBitCold = 2, kBitMetal = 4, kBitSolid = 8;

        uint8_t BitOf(SensorKind kind) {
            switch (kind) {
                case SensorKind::Heat: return kBitHeat;
                case SensorKind::Cold: return kBitCold;
                case SensorKind::Metal: return kBitMetal;
                case SensorKind::Clear: return kBitSolid;
                case SensorKind::Wind:
                case SensorKind::Presence: return 0;
            }
            return 0;
        }

        bool IsVoxelSensor(SensorKind kind) { return BitOf(kind) != 0; }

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

        int16_t ShownTarget(const scene::Mechanism& m, uint32_t tick) { return TargetAt(m, tick); }

        /// Gives `entity` a segment from its position at `start` to `target` (nothing when it already goes there).
        bool Drive(Simulation& simulation, scene::Entity entity, int16_t target, uint32_t start, std::vector<MechanismChange>* changes) {
            scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(entity);
            if (!m || m->track.count == 0) return false;
            if (ShownTarget(*m, start) == target && m->track.Newest().targetPos == target) return false;
            const uint32_t begin = std::max(start, m->track.Newest().startTick + 1);
            const int16_t from = PositionAt(*m, begin);
            PushSegment(m->track, {begin, from, target, SegmentDuration(from, target, m->desc), 0});
            m->lastDecisionTick = start;
            m->anyDecision = true;
            if (changes) changes->push_back({entity, m->track.Newest()});
            return true;
        }

        // ---- The rune-pair template ------------------------------------------------------------------------------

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

            /// A rune: a still stone slab 1 m wide, 1.5 m tall, 0.25 m thick, its glyph on its +z face; the sensor box in
            /// world voxels. Returns the device index.
            uint32_t Rune(Element element, Form form, double x, double z, const Sensor& sensor) {
                const glm::ivec3 size(std::max(4, V(1.0)), std::max(6, V(1.5)), std::max(2, V(0.25)));
                const size_t e = static_cast<size_t>(element);
                const auto glyph = [&](int x, int y, int zz) {
                    if (zz != size.z - 1) return false;
                    const int gx = std::clamp((2 * x + 1) * 8 / (2 * size.x), 0, 7);
                    const int gy = std::clamp((2 * y + 1) * 12 / (2 * size.y), 0, 11);
                    return GlyphCell(form, gx, gy);
                };
                TemplateMechanism tm;
                tm.model = MakeModel(size, "rune", [&](int x, int y, int zz) { return glyph(x, y, zz) ? uint8_t{0} : m.stoneDark; });
                tm.spawnVoxel = At(x - 0.5, 0.0, z);
                tm.desc.kind = scene::MechanismKind::Rune;
                tm.desc.flags = scene::MechanismDesc_Warded;
                tm.desc.axis = 2;
                tm.desc.minPos = 0;
                tm.desc.maxPos = kRuneLit;
                tm.desc.openTicks = 24;
                tm.desc.closeTicks = 60;
                tm.desc.useBox = tm.desc.blockBox = tm.desc.hingeBox = {glm::ivec3(0), size};
                tm.desc.pushAxis = 4;
                PuzzleDeviceSpec d;
                d.kind = scene::MechanismKind::Rune;
                d.element = element;
                d.form = form;
                d.mechanism = static_cast<uint32_t>(t.region.mechanisms.size());
                d.sensor = sensor;
                d.glyphDark = MakeModel(size, "glyph", [&](int x, int y, int zz) { return glyph(x, y, zz) ? m.glyphDark[e] : uint8_t{0}; });
                d.glyphLit = MakeModel(size, "glyph lit", [&](int x, int y, int zz) { return glyph(x, y, zz) ? m.glyphLit[e] : uint8_t{0}; });
                d.middle = Metres(x, 0.75, z);
                t.region.mechanisms.push_back(std::move(tm));
                t.devices.push_back(std::move(d));
                return static_cast<uint32_t>(t.devices.size() - 1);
            }
        };

        /// rune-pair (puzzles.md "[pz-1] as built"): two runes of two elements open a seal.
        void RunePair(Builder& b) {
            PuzzleTemplate& t = b.t;
            const voxel::WorldMaterials& m = b.m;
            // The pad: founded 4 m down, cleared 7 m up, an ashlar floor.
            b.Box(-7.0, -4.0, -9.0, 7.0, 0.0, 7.0, m.stone);
            b.Box(-7.0, 0.0, -9.0, 7.0, 7.0, 7.0, 0);
            b.Box(-7.0, -0.25, -9.0, 7.0, 0.0, 7.0, m.ashlar);
            // The north wall (granite over a bedrock core: puzzles.md "Rules every puzzle keeps") and its doorway.
            b.Box(-6.0, 0.0, -5.5, 6.0, 4.0, -4.75, m.granite);
            b.Box(-5.5, 0.0, -5.375, 5.5, 3.75, -4.875, m.bedrock);
            b.Box(-1.0, 0.0, -5.5, 1.0, 2.5, -4.75, 0);
            // The vault behind it: granite walls, a roof, a gold block as the reward.
            b.Box(-2.75, 0.0, -9.0, 2.75, 3.75, -5.5, m.granite);
            b.Box(-2.0, 0.0, -8.25, 2.0, 3.0, -5.5, 0);
            b.Box(-0.25, 0.0, -7.5, 0.25, 0.5, -7.0, m.gold);
            // The seal's slot in the floor under the doorway: the seal sinks into it.
            b.Box(-1.0, -2.75, -5.375, 1.0, 0.0, -4.875, 0);

            // The Thermal basin in the west: a pit 1 m square and 0.5 m deep in a border of dark stone 1.5 m square,
            // flush with the floor (a raised rim stopped the aim ray and the pitch's flow outside it); the rune behind it.
            b.Box(-4.25, -0.75, -2.25, -2.75, 0.0, -0.75, m.stoneDark);
            b.Box(-4.0, -0.5, -2.0, -3.0, 0.0, -1.0, 0);
            Sensor heat;
            heat.kind = SensorKind::Heat;
            heat.min = b.At(-4.0, -0.5, -2.0);
            heat.max = b.At(-3.0, 0.75, -1.0);
            heat.threshold = 6;
            const uint32_t basin = b.Rune(Element::Thermal, Form::Flow, -3.5, -2.5, heat);

            // The Frost face in the east: a dais of dark stone 2 m square (rime takes on it); the rune behind it.
            b.Box(2.5, 0.0, -2.5, 4.5, 0.125, -0.5, m.stoneDark);
            Sensor cold;
            cold.kind = SensorKind::Cold;
            cold.min = b.At(2.5, -0.125, -2.5);
            cold.max = b.At(4.5, 1.0, -0.5);
            cold.threshold = 12;
            const uint32_t face = b.Rune(Element::Frost, Form::Burst, 3.5, -2.75, cold);

            // The seal: a granite slab filling the doorway, 0.5 m thick; it sinks 2.5 m into its slot in 1.5 s.
            const glm::ivec3 size(std::max(4, b.V(2.0)), std::max(4, b.V(2.5)), std::max(2, b.V(0.5)));
            TemplateMechanism seal;
            seal.model = MakeModel(size, "seal", [&](int x, int y, int) {
                const bool band = y == size.y / 2 || x == 0 || x == size.x - 1 || y == size.y - 1;
                return band ? m.graniteQuoin : m.granite;
            });
            seal.spawnVoxel = b.At(-1.0, 0.0, -5.375);
            seal.desc.kind = scene::MechanismKind::Seal;
            seal.desc.flags = scene::MechanismDesc_Warded;
            seal.desc.axis = 3;   // -y: into the floor
            seal.desc.minPos = 0;
            seal.desc.maxPos = static_cast<int16_t>(size.y * 16);
            seal.desc.openTicks = 90;
            seal.desc.closeTicks = 90;
            seal.desc.useBox = seal.desc.blockBox = seal.desc.hingeBox = {glm::ivec3(0), size};
            seal.desc.pushAxis = 4;
            PuzzleDeviceSpec s;
            s.kind = scene::MechanismKind::Seal;
            s.element = Element::Metal;
            s.form = Form::Burst;
            s.mechanism = static_cast<uint32_t>(t.region.mechanisms.size());
            s.inputs = {static_cast<uint8_t>(basin), static_cast<uint8_t>(face)};
            s.middle = b.Metres(0.0, 1.25, -5.0);
            t.region.mechanisms.push_back(std::move(seal));
            t.devices.push_back(std::move(s));

            // Light: two torches by the doorway so the glyphs read against the wall.
            t.region.lights.push_back({b.Metres(-1.75, 2.5, -4.5), glm::vec3(1.0f, 0.75f, 0.5f), 4.0f, 9.0f});
            t.region.lights.push_back({b.Metres(1.75, 2.5, -4.5), glm::vec3(1.0f, 0.75f, 0.5f), 4.0f, 9.0f});

            // The solution: Pitchfall into the basin, then Flash Freeze on the face (each from 4.5 m south of it).
            t.solution.push_back({b.Metres(-3.5, 0.0, 3.0), kPitchfall, b.Metres(-3.5, -0.5, -1.5), 90});
            t.solution.push_back({b.Metres(3.5, 0.0, 3.0), kFlashFreeze, b.Metres(3.5, 0.125, -1.5), 180});
            t.solveTicks = 0;
            for (const PuzzleStep& step : t.solution) t.solveTicks += step.waitTicks;
            t.region.spawn = b.Metres(0.0, 0.0, 5.0);
            t.view = b.Metres(0.0, 4.0, 6.5);   // inside the cleared pad: outside it a hillside may stand
            t.viewAt = b.Metres(0.0, 1.0, -4.0);
        }

        constexpr std::array<std::string_view, 1> kTemplateNames = {"rune-pair"};
    }

    const char* ToString(SensorKind kind) {
        switch (kind) {
            case SensorKind::Heat: return "heat";
            case SensorKind::Cold: return "cold";
            case SensorKind::Metal: return "metal";
            case SensorKind::Wind: return "wind";
            case SensorKind::Presence: return "presence";
            case SensorKind::Clear: return "clear";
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
        ids.bits[0] = 0;
        return ids;
    }

    uint32_t CountSensorVoxels(const voxel::World& world, const SensorIds& ids, SensorKind kind, const glm::ivec3& min, const glm::ivec3& max) {
        const uint8_t bit = BitOf(kind);
        if (bit == 0) return 0;
        // Chunk by chunk: World::GetVoxel walks a Packed chunk's runs from the start for each voxel, which made a
        // scan of 2304 voxels take up to 20 ms; a Packed chunk is decoded once here instead.
        static thread_local voxel::Chunk scratch;
        uint32_t count = 0;
        const glm::ivec3 c0 = voxel::VoxelToChunk(min), c1 = voxel::VoxelToChunk(max - 1);
        for (int cz = c0.z; cz <= c1.z; ++cz)
            for (int cy = c0.y; cy <= c1.y; ++cy)
                for (int cx = c0.x; cx <= c1.x; ++cx) {
                    const glm::ivec3 chunk{cx, cy, cz};
                    const glm::ivec3 base = chunk * voxel::kChunkSize;
                    const glm::ivec3 lo = glm::max(min, base) - base, hi = glm::min(max, base + voxel::kChunkSize) - base;
                    const int volume = (hi.x - lo.x) * (hi.y - lo.y) * (hi.z - lo.z);
                    uint8_t uniformId = 0;
                    const voxel::Chunk* data = world.GetChunk(chunk, &uniformId);
                    if (data == nullptr) {
                        if (uniformId != 0) {
                            if ((ids.bits[uniformId] & bit) != 0) count += static_cast<uint32_t>(volume);
                            continue;
                        }
                        if (world.StateOf(chunk) != voxel::CellState::Packed || !world.ReadChunk(chunk, scratch)) continue;
                        data = &scratch;
                    }
                    for (int z = lo.z; z < hi.z; ++z)
                        for (int y = lo.y; y < hi.y; ++y)
                            for (int x = lo.x; x < hi.x; ++x)
                                if ((ids.bits[data->Get(x, y, z)] & bit) != 0) ++count;
                }
        return count;
    }

    bool WindMeets(const ZoneSet& zones, uint32_t tick, const glm::ivec3& min, const glm::ivec3& max) {
        bool met = false;
        zones.ForEachLive(tick, min * 16, max * 16 - 1, [&met](const Zone& z) {
            if (z.kind == ZoneKind::Impulse || z.kind == ZoneKind::Lift || z.kind == ZoneKind::Shove) met = true;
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

    bool SensorHolds(const Sensor& sensor, uint32_t count) {
        if (sensor.kind == SensorKind::Clear) return count == 0;
        if (sensor.kind == SensorKind::Wind) return count != 0;
        return count >= std::max<uint32_t>(sensor.threshold, 1);
    }

    std::span<const std::string_view> PuzzleTemplateNames() { return kTemplateNames; }

    bool BuildPuzzleTemplate(std::string_view name, const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin,
                             PuzzleTemplate& out) {
        out = PuzzleTemplate{};
        out.name = std::string(name);
        out.origin = origin;
        Builder b{out, m, voxelSize, origin};
        if (name == "rune-pair") {
            RunePair(b);
        } else {
            return false;
        }
        out.region.anchor = origin;
        return true;
    }

    std::string DeviceName(Element element, Form form) {
        static constexpr std::array<const char*, 4> kElement = {"METAL", "THERMAL", "PRESSURE", "FROST"};
        static constexpr std::array<const char*, 4> kForm = {"BASIN", "CHIMNEY", "EYE", "FACE"};
        return std::string(kElement[static_cast<size_t>(element) & 3]) + " " + kForm[static_cast<size_t>(form) & 3];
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

    bool StampPuzzle(Simulation& simulation, Puzzles& puzzles, const PuzzleTemplate& t, uint32_t key, bool applyOps, bool glyphs) {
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
            if (d.kind == scene::MechanismKind::Rune &&
                (glm::any(glm::lessThanEqual(extent, glm::ivec3(0))) || glm::any(glm::greaterThan(extent, glm::ivec3(kSensorMaxExtent))))) {
                Log::Error("Puzzle: {}: a sensor box of {} x {} x {} voxels (1..{} per axis)", t.name, extent.x, extent.y, extent.z, kSensorMaxExtent);
                return false;
            }
            if (d.mechanism >= t.region.mechanisms.size()) return false;
            for (const uint8_t input : d.inputs)
                if (input >= t.devices.size() || t.devices[input].kind != scene::MechanismKind::Rune) return false;
        }
        if (applyOps) ApplyTemplateOps(simulation, t.region);

        // The mechanisms start at the store's state: a solved site's seal open, its runes lit.
        RegionTemplate region = t.region;
        region.ops.clear();
        const PuzzleStore::Entry* any = nullptr;
        for (uint32_t i = 0; i < t.devices.size(); ++i)
            if (const PuzzleStore::Entry* e = puzzles.store.Find(key, i)) {
                region.mechanisms[t.devices[i].mechanism].initialPos = e->pos;
                any = e;
            }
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
        if (!t.region.lights.empty()) site.lights = CreateTemplateLights(simulation, t.region);
        site.key = key;
        site.name = t.name;
        site.stampedTick = simulation.Tick();
        const float vs = simulation.World().VoxelSize();
        bool allOpen = true, anySeal = false;
        for (uint32_t i = 0; i < t.devices.size(); ++i) {
            PuzzleDevice d;
            d.spec = t.devices[i];
            d.entity = made[d.spec.mechanism];
            const PuzzleStore::Entry* e = puzzles.store.Find(key, i);
            d.lit = e && (e->flags & (PuzzleEntry_Lit | PuzzleEntry_Open)) != 0;
            if (d.spec.kind == scene::MechanismKind::Seal) {
                anySeal = true;
                allOpen = allOpen && d.lit;
            }
            const scene::Mechanism* mech = simulation.Scene().TryGet<scene::Mechanism>(d.entity);
            d.shown = mech ? TargetAt(*mech, simulation.Tick()) : int16_t{0};
            if (glyphs && d.spec.glyphDark && d.spec.glyphLit && mech) {
                const MechanismPose pose = PoseAt(*mech, 0, vs);
                for (int lit = 0; lit < 2; ++lit) {
                    scene::VoxelObjectDesc desc;
                    desc.model = lit ? d.spec.glyphLit : d.spec.glyphDark;
                    desc.position = glm::vec3(pose.position);
                    desc.rotation = pose.rotation;
                    desc.motion = physics::MotionType::Static;
                    desc.withBody = false;
                    desc.visible = (lit != 0) == d.lit;
                    (lit ? d.glyphLit : d.glyphDark) = simulation.Scene().CreateVoxelObject(desc);
                }
            }
            site.devices.push_back(std::move(d));
        }
        site.solved = any != nullptr && anySeal && allOpen;
        puzzles.sites.push_back(std::move(site));
        return true;
    }

    void RemovePuzzle(Simulation& simulation, Puzzles& puzzles, uint32_t key) {
        scene::Scene& scene = simulation.Scene();
        for (auto it = puzzles.sites.begin(); it != puzzles.sites.end(); ++it) {
            if (it->key != key) continue;
            for (PuzzleDevice& d : it->devices)
                for (const scene::Entity e : {d.entity, d.glyphDark, d.glyphLit})
                    if (e != scene::kNoEntity && scene.IsValid(e)) scene.Destroy(e);
            for (const scene::Entity e : it->lights)
                if (e != scene::kNoEntity && scene.IsValid(e)) scene.Destroy(e);
            puzzles.sites.erase(it);
            return;
        }
    }

    std::vector<PuzzleEvent> StepPuzzles(Simulation& simulation, Puzzles& puzzles, uint32_t tick, std::span<const glm::vec3> feet,
                                         uint32_t leadTicks, std::vector<MechanismChange>* changes) {
        std::vector<PuzzleEvent> events;
        const voxel::World& world = simulation.World();
        const float vs = world.VoxelSize();
        const uint32_t start = tick + leadTicks;
        for (PuzzleSite& site : puzzles.sites) {
            // 1. Runes: test the sensors that are due, then drive each toward its glow.
            for (uint32_t i = 0; i < site.devices.size(); ++i) {
                PuzzleDevice& d = site.devices[i];
                if (d.spec.kind != scene::MechanismKind::Rune) continue;
                const Sensor& s = d.spec.sensor;
                bool test = false;
                uint32_t count = d.count;
                if (IsVoxelSensor(s.kind)) {
                    const uint64_t key = RevisionKey(world, s.min, s.max);
                    if (!d.tested || key != d.revisionKey) {
                        d.revisionKey = key;
                        const glm::ivec3 extent = s.max - s.min;
                        puzzles.stats.maxScanVoxels =
                            std::max(puzzles.stats.maxScanVoxels, static_cast<uint32_t>(extent.x * extent.y * extent.z));
                        count = CountSensorVoxels(world, puzzles.ids, s.kind, s.min, s.max);
                        ++puzzles.stats.voxelTests;
                        test = true;
                    } else {
                        ++puzzles.stats.skipped;
                    }
                } else if (s.kind == SensorKind::Wind) {
                    count = WindMeets(simulation.Zones(), tick, s.min, s.max) ? 1u : 0u;
                    test = true;
                } else if (s.kind == SensorKind::Presence && (!d.tested || tick >= d.lastPresence + kPresenceTestTicks)) {
                    d.lastPresence = tick;
                    count = CountFeet(feet, vs, s.min, s.max);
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

                // A solved site keeps its runes lit; otherwise lit after armTicks, dark holdTicks after the condition stopped.
                bool lit = d.lit;
                if (site.solved) {
                    lit = true;
                } else if (d.holds && tick >= d.holdSince + s.armTicks) {
                    lit = true;
                } else if (!d.holds && d.lit && tick >= d.lastHeld + s.holdTicks) {
                    lit = false;
                }
                int16_t target = 0;
                if (lit) {
                    target = kRuneLit;
                } else if (s.kind != SensorKind::Clear && s.kind != SensorKind::Wind) {
                    const uint32_t threshold = std::max<uint32_t>(s.threshold, 1);
                    target = static_cast<int16_t>(512u * std::min(d.count, threshold) / threshold);
                }
                if (lit != d.lit) events.push_back({lit ? PuzzleEvent::Kind::Lit : PuzzleEvent::Kind::Dark, site.key, i, tick});
                d.lit = lit;
                if (target != d.shown) {
                    Drive(simulation, d.entity, target, start, changes);
                    d.shown = target;
                }
            }

            // 2. Seals: every input lit opens it, for good (until its cell resets).
            bool allOpen = true, anySeal = false;
            for (uint32_t i = 0; i < site.devices.size(); ++i) {
                PuzzleDevice& d = site.devices[i];
                if (d.spec.kind != scene::MechanismKind::Seal) continue;
                anySeal = true;
                if (!d.lit) {
                    bool all = !d.spec.inputs.empty();
                    for (const uint8_t input : d.spec.inputs) all = all && site.devices[input].lit;
                    if (all) {
                        const scene::Mechanism* m = simulation.Scene().TryGet<scene::Mechanism>(d.entity);
                        const int16_t open = m ? m->desc.maxPos : int16_t{0};
                        Drive(simulation, d.entity, open, start, changes);
                        d.shown = open;
                        d.lit = true;
                        events.push_back({PuzzleEvent::Kind::Opened, site.key, i, tick});
                    }
                }
                allOpen = allOpen && d.lit;
            }
            if (anySeal && allOpen && !site.solved) {
                site.solved = true;
                site.solvedTick = tick;
                events.push_back({PuzzleEvent::Kind::Solved, site.key, 0, tick});
            }

            // 3. The store: what a re-built device starts with.
            for (uint32_t i = 0; i < site.devices.size(); ++i) {
                const PuzzleDevice& d = site.devices[i];
                PuzzleStore::Entry e;
                e.pos = d.shown < 0 ? int16_t{0} : d.shown;
                if (d.spec.kind == scene::MechanismKind::Seal && d.lit) e.flags = PuzzleEntry_Open;
                if (d.spec.kind == scene::MechanismKind::Rune && site.solved) e.flags = PuzzleEntry_Lit;
                if (e.flags == 0) e.pos = 0;   // only a solved state outlives the devices
                const PuzzleStore::Entry* old = puzzles.store.Find(site.key, i);
                if (e.flags != 0 && (!old || !(*old == e))) puzzles.store.Put(site.key, i, e);
            }
        }
        return events;
    }

    void ShowPuzzleGlyphs(Simulation& simulation, const Puzzles& puzzles, uint32_t tick) {
        scene::Scene& scene = simulation.Scene();
        for (const PuzzleSite& site : puzzles.sites)
            for (const PuzzleDevice& d : site.devices) {
                if (d.glyphDark == scene::kNoEntity || d.glyphLit == scene::kNoEntity) continue;
                const scene::Mechanism* m = scene.TryGet<scene::Mechanism>(d.entity);
                bool lit = m && m->track.count != 0 && PositionAt(*m, tick) >= kRuneLit;
                // The last seconds of a hold: the glyph pulses (half a second lit, a quarter dark).
                if (lit && !site.solved && !d.holds) {
                    const uint32_t end = d.lastHeld + d.spec.sensor.holdTicks;
                    if (tick + kRunePulseTicks >= end && (tick % 45) >= 30) lit = false;
                }
                if (scene::VoxelBody* v = scene.TryGet<scene::VoxelBody>(d.glyphLit)) v->visible = lit;
                if (scene::VoxelBody* v = scene.TryGet<scene::VoxelBody>(d.glyphDark)) v->visible = !lit;
            }
    }

    std::string PuzzleHintLine(const Puzzles& puzzles, const glm::vec3& feet, double radius) {
        const PuzzleDevice* best = nullptr;
        const PuzzleSite* bestSite = nullptr;
        double bestD2 = radius * radius;
        for (const PuzzleSite& site : puzzles.sites) {
            if (site.solved) continue;
            for (const PuzzleDevice& d : site.devices) {
                if (d.lit) continue;
                const glm::dvec3 delta = d.spec.middle - glm::dvec3(feet);
                const double d2 = delta.x * delta.x + delta.z * delta.z + 0.25 * delta.y * delta.y;
                if (d2 <= bestD2) {
                    bestD2 = d2;
                    best = &d;
                    bestSite = &site;
                }
            }
        }
        if (!best) return {};
        if (best->spec.kind == scene::MechanismKind::Seal) {
            uint32_t lit = 0;
            for (const uint8_t input : best->spec.inputs) lit += bestSite->devices[input].lit ? 1u : 0u;
            return "SEAL: " + std::to_string(lit) + " OF " + std::to_string(best->spec.inputs.size()) + " RUNES LIT";
        }
        return DeviceName(best->spec.element, best->spec.form);
    }
}
