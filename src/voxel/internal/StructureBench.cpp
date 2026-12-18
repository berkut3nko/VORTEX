module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortplanner;

// The structure bench (engine/docs/design/land.md "Structure bench"). The field is made the way the land generator
// makes it: the generator's ground and cover with no plants, then StampFort for each record in plan order, on the same
// ground heights the generator passes (Bench.FieldEqualsTheLandGenerator).

namespace vortex::voxel {

    namespace {
        constexpr float kEps = 1.0e-3f;
        constexpr int kCells = 96;                // the synthetic map: 96 x 96 cells of 4 m
        constexpr float kMapMetres = 384.0f;
        constexpr float kBaseHeight = kBenchGround;
        constexpr glm::vec2 kMiddle{kBenchMiddle, kBenchMiddle};
        constexpr uint8_t kUnwritten = 255;       // no material has this id (RegisterDefaultWorldMaterials stays below it)
        constexpr const char* kFacing[4] = {"north", "east", "south", "west"};

        glm::vec2 Facing(int f) {
            switch (f & 3) {
            case 0: return {0.0f, -1.0f};
            case 1: return {1.0f, 0.0f};
            case 2: return {0.0f, 1.0f};
            default: return {-1.0f, 0.0f};
            }
        }

        float Dot(glm::vec2 a, glm::vec2 b) { return a.x * b.x + a.y * b.y; }

        /// The synthetic terrain's height over the base at `d` metres from the middle.
        float Shape(const BenchTerrain& t, glm::vec2 d) {
            switch (t.ground) {
            case BenchGround::Slope: return std::tan(float(t.degrees) * 0.017453293f) * Dot(d, Facing(t.facing));
            case BenchGround::Ridge: return std::max(0.0f, 6.0f - 0.57735027f * std::abs(d.y));
            case BenchGround::Valley: return -std::max(0.0f, 6.0f - 0.57735027f * std::abs(d.y));
            case BenchGround::Step: return Dot(d, Facing(t.facing)) >= 0.0f ? 2.0f : 0.0f;
            case BenchGround::Mound: return 6.0f * std::max(0.0f, 1.0f - (d.x * d.x + d.y * d.y) / 196.0f);
            default: return 0.0f;
            }
        }

        /// A land map of level coarse cells with the preset's shape in the fine grid (1 m cells, no detail noise, no
        /// water): the land generator then makes exactly the preset's ground.
        std::shared_ptr<LandMap> SyntheticMap(const BenchTerrain& terrain) {
            auto m = std::make_shared<LandMap>();
            m->width = m->height = kCells;
            m->cellSize = kMapMetres / float(kCells);
            const size_t n = size_t(kCells) * size_t(kCells);
            m->heights.assign(n, kBaseHeight);
            m->rawHeights = m->heights;
            m->eroded = m->heights;
            m->water.assign(n, 0.0f);
            m->waterKind.assign(n, WaterKind::None);
            m->biomes.assign(n, uint8_t(LandBiome::Grassland));
            m->regions.assign(n, 1);
            m->hardness.assign(n, 8);
            m->flow.assign(n, 0.0f);
            m->lakeOf.assign(n, 0);
            m->starterRegion = 1;
            LandFine& f = m->fine;
            f.x0 = f.z0 = 0;
            f.width = f.height = int(kMapMetres);
            const size_t cells = size_t(f.width) * size_t(f.height);
            f.delta.resize(cells);
            f.surface.assign(cells, LandSurface::Natural);
            f.detail.assign(cells, 0);
            for (int j = 0; j < f.height; ++j)
                for (int i = 0; i < f.width; ++i)
                    f.delta[f.Index(i, j)] = Shape(terrain, glm::vec2(float(i) + 0.5f, float(j) + 0.5f) - kMiddle);
            return m;
        }

        /// The voxel box of a record's nominal shape when it is an axis-aligned box (Box, a level axis-aligned Beam, an
        /// axis-aligned Block's shell); false for the other shapes.
        bool Nominal(const FortRecord& r, glm::vec3& lo, glm::vec3& hi) {
            switch (r.shape) {
            case FortShape::Box:
                lo = {r.a.x, r.lo, r.a.y};
                hi = {r.b.x, r.hi, r.b.y};
                return true;
            case FortShape::Beam: {
                const glm::vec2 d = r.b - r.a;
                if (r.height != 0.0f || (std::abs(d.x) > kEps && std::abs(d.y) > kEps)) return false;
                const glm::vec2 h = std::abs(d.x) > kEps ? glm::vec2(0.0f, r.half) : glm::vec2(r.half, 0.0f);
                const glm::vec2 a = glm::min(r.a, r.b) - h, b = glm::max(r.a, r.b) + h;
                lo = {a.x, r.lo, a.y};
                hi = {b.x, r.hi, b.y};
                return true;
            }
            case FortShape::Block:
                if (std::abs(r.b.x) < 0.9999f && std::abs(r.b.y) < 0.9999f) return false;
                // Its plain shell: over the batter (3 m over its floor at most) and under the machicolations' corbels.
                lo = {r.a.x - r.half, r.lo + 3.0f, r.a.y - r.half};
                hi = {r.a.x + r.half, r.hi - ((r.trim & FortTrim_Machicolations) != 0 ? 1.125f : 0.0f), r.a.y + r.half};
                return hi.y > lo.y;
            default: return false;
            }
        }

        bool Solid(const FortRecord& r) {
            switch (r.shape) {
            case FortShape::Box:
            case FortShape::Beam: return r.id != 0;
            case FortShape::Trench:
            case FortShape::Cavern:
            case FortShape::Vein:
            case FortShape::Vault: return false;
            default: return true;
            }
        }

        bool AxisAligned(glm::vec2 d) { return std::abs(d.x) > 0.9999f || std::abs(d.y) > 0.9999f; }

        struct Box3 {
            glm::ivec3 min{INT32_MAX}, max{INT32_MIN};   // inclusive
            uint32_t count = 0;
            void Add(const glm::ivec3& v) {
                min = glm::min(min, v);
                max = glm::max(max, v);
                ++count;
            }
            bool Empty() const { return count == 0; }
        };

        /// Union-find over graph nodes.
        struct Sets {
            std::vector<uint32_t> parent;
            explicit Sets(size_t n) : parent(n) {
                for (size_t i = 0; i < n; ++i) parent[i] = uint32_t(i);
            }
            uint32_t Find(uint32_t a) {
                while (parent[a] != a) {
                    parent[a] = parent[parent[a]];
                    a = parent[a];
                }
                return a;
            }
            void Join(uint32_t a, uint32_t b) {
                a = Find(a);
                b = Find(b);
                if (a != b) parent[std::max(a, b)] = std::min(a, b);
            }
        };

        class BenchGenerator final : public IWorldGenerator {
        public:
            explicit BenchGenerator(std::shared_ptr<const BenchResult> result) : m_Result(std::move(result)) {}

            ChunkContent Generate(const glm::ivec3& coord, Chunk& chunk) const override {
                const BenchField& f = *m_Result->field;
                if (!InColumns(coord.x, coord.z) || coord.y >= f.chunkMax.y) return {ChunkKind::Empty, 0};
                if (coord.y < f.chunkMin.y) return {ChunkKind::Uniform, f.below};
                const int i = f.ChunkIndex(coord);
                if (f.dense[size_t(i)]) {
                    std::memcpy(chunk.ids, f.dense[size_t(i)]->ids, sizeof(chunk.ids));
                    return {ChunkKind::Dense, 0};
                }
                const uint8_t id = f.uniform[size_t(i)];
                return id == 0 ? ChunkContent{ChunkKind::Empty, 0} : ChunkContent{ChunkKind::Uniform, id};
            }

            HeightBounds VerticalBounds() const override {
                const BenchField& f = *m_Result->field;
                const float metres = float(kChunkSize) * m_Result->land.voxelSize;
                return {float(f.chunkMin.y) * metres, float(f.chunkMax.y) * metres};
            }

            ColumnClass ClassifyColumn(int cx, int cz) const override {
                const BenchField& f = *m_Result->field;
                ColumnClass c;
                c.known = true;
                if (!InColumns(cx, cz)) {
                    c.emptyFrom = f.chunkMin.y;
                    c.solidBelow = f.chunkMin.y;
                    c.surfaceFrom = f.chunkMin.y;
                    return c;
                }
                c.emptyFrom = f.chunkMax.y;
                c.solidBelow = f.chunkMin.y;
                c.solidId = f.below;
                c.surfaceFrom = f.chunkMin.y;
                return c;
            }

        private:
            bool InColumns(int cx, int cz) const {
                const BenchField& f = *m_Result->field;
                return cx >= f.chunkMin.x && cx < f.chunkMax.x && cz >= f.chunkMin.z && cz < f.chunkMax.z;
            }
            std::shared_ptr<const BenchResult> m_Result;
        };
    }

    // --- names ------------------------------------------------------------------------------------------------------------

    bool ParseBenchTerrain(std::string_view text, BenchTerrain& out, std::string& error) {
        out = {};
        const auto facing = [&](std::string_view s, int& f) {
            for (int k = 0; k < 4; ++k)
                if (s == kFacing[k]) {
                    f = k;
                    return true;
                }
            error = std::format("'{}' is not north, east, south or west", s);
            return false;
        };
        if (text == "flat") return true;
        if (text == "ridge" || text == "valley" || text == "mound" || text == "site") {
            out.ground = text == "ridge" ? BenchGround::Ridge : text == "valley" ? BenchGround::Valley : text == "mound" ? BenchGround::Mound : BenchGround::Site;
            return true;
        }
        if (text == "step" || text.starts_with("step:")) {
            out.ground = BenchGround::Step;
            out.facing = 1;
            return text == "step" || facing(text.substr(5), out.facing);
        }
        if (text.starts_with("slope:")) {
            const std::string_view rest = text.substr(6);
            const size_t colon = rest.find(':');
            if (colon == std::string_view::npos) {
                error = "slope:D:north|east|south|west";
                return false;
            }
            int degrees = 0;
            const auto [end, ec] = std::from_chars(rest.data(), rest.data() + colon, degrees);
            if (ec != std::errc() || end != rest.data() + colon || degrees < 0 || degrees > 60) {
                error = std::format("slope degrees 0..60 expected: '{}'", rest.substr(0, colon));
                return false;
            }
            out.ground = BenchGround::Slope;
            out.degrees = degrees;
            return facing(rest.substr(colon + 1), out.facing);
        }
        if (text.starts_with("world:")) {
            const std::string s(text.substr(6));
            float x = 0.0f, z = 0.0f;
            char* end = nullptr;
            x = std::strtof(s.c_str(), &end);
            if (end == s.c_str() || *end != ',') {
                error = "world:x,z (world metres) expected";
                return false;
            }
            const char* second = end + 1;
            z = std::strtof(second, &end);
            if (end == second || *end != '\0') {
                error = "world:x,z (world metres) expected";
                return false;
            }
            out.ground = BenchGround::World;
            out.at = {x, z};
            return true;
        }
        error = std::format("unknown terrain '{}' (flat, slope:D:dir, ridge, valley, step[:dir], mound, site, world:x,z)", text);
        return false;
    }

    std::string BenchTerrainName(const BenchTerrain& t) {
        switch (t.ground) {
        case BenchGround::Flat: return "flat";
        case BenchGround::Slope: return std::format("slope:{}:{}", t.degrees, kFacing[t.facing & 3]);
        case BenchGround::Ridge: return "ridge";
        case BenchGround::Valley: return "valley";
        case BenchGround::Step: return t.facing == 1 ? "step" : std::format("step:{}", kFacing[t.facing & 3]);
        case BenchGround::Mound: return "mound";
        case BenchGround::Site: return "site";
        case BenchGround::World: return std::format("world:{:.1f},{:.1f}", t.at.x, t.at.y);
        }
        return "?";
    }

    std::vector<BenchTerrain> BenchPresetTerrains() {
        std::vector<BenchTerrain> out;
        out.push_back({});
        for (const int degrees : {10, 20, 30, 40})
            for (int f = 0; f < 4; ++f) out.push_back({BenchGround::Slope, degrees, f, {}});
        out.push_back({BenchGround::Ridge, 0, 0, {}});
        out.push_back({BenchGround::Valley, 0, 0, {}});
        out.push_back({BenchGround::Step, 0, 1, {}});
        out.push_back({BenchGround::Mound, 0, 0, {}});
        return out;
    }

    std::string BenchKindName(LandStructureKind kind) {
        std::string s = LandStructureName(kind);
        std::replace(s.begin(), s.end(), ' ', '-');
        return s;
    }

    bool ParseBenchStructure(std::string_view text, BenchStructure& out, std::string& error) {
        out = {};
        if (text == "fort") {
            out.fort = true;
            return true;
        }
        if (text.starts_with("fort:")) {
            out.fort = true;
            const std::string_view part = text.substr(5);
            for (int p = 1; p < kFortParts; ++p)
                if (part == FortPartName(FortPart(p))) {
                    out.part = FortPart(p);
                    return true;
                }
            error = std::format("unknown fort part '{}'", part);
            return false;
        }
        if (text == "village") {
            out.group = LandStructureGroup::Village;
            return true;
        }
        if (text.starts_with("site:")) {
            const std::string_view n = text.substr(5);
            int site = -1;
            const auto [end, ec] = std::from_chars(n.data(), n.data() + n.size(), site);
            if (ec != std::errc() || end != n.data() + n.size() || site < 0) {
                error = std::format("site:N expects a site number, not '{}'", n);
                return false;
            }
            out.site = site;
            return true;
        }
        std::string names;
        for (int k = 0; k < kLandStructureKinds; ++k) {
            if (text == BenchKindName(LandStructureKind(k))) {
                out.kind = LandStructureKind(k);
                return true;
            }
            names += ", " + BenchKindName(LandStructureKind(k));
        }
        error = std::format("unknown structure '{}' (fort, fort:<part>, site:N, village{})", text, names);
        return false;
    }

    const char* BenchDefaultTerrain(const BenchStructure& s) {
        return s.fort || s.site >= 0 || s.group != LandStructureGroup::Wayside ? "site" : "flat";
    }

    std::string BenchStructureName(const BenchStructure& s) {
        if (s.custom) return "custom";
        if (s.site >= 0) return std::format("site:{}", s.site);
        if (s.group == LandStructureGroup::Village) return "village";
        if (s.fort) return s.part == FortPart::None ? std::string("fort") : std::format("fort:{}", FortPartName(s.part));
        return std::format("{} seed {} rot {}", BenchKindName(s.kind), s.seed, s.turn & 3);
    }

    const char* BenchCheckName(BenchCheck check) {
        switch (check) {
        case BenchCheck::Floating: return "floating";
        case BenchCheck::Seam: return "seams";
        case BenchCheck::Buried: return "buried";
        case BenchCheck::Unsupported: return "unsupported";
        case BenchCheck::Step: return "steps";
        case BenchCheck::Misaligned: return "misaligned";
        case BenchCheck::Reach: return "unreachable";
        case BenchCheck::Sealed: return "unsealed";
        case BenchCheck::Route: return "blocked routes";
        case BenchCheck::Interior: return "slow defences";
        case BenchCheck::Footing: return "footings";
        case BenchCheck::Sight: return "hidden glyphs";
        case BenchCheck::Core: return "cores";
        }
        return "?";
    }

    // --- the field ----------------------------------------------------------------------------------------------------------

    int BenchField::ChunkIndex(const glm::ivec3& c) const {
        if (c.x < chunkMin.x || c.y < chunkMin.y || c.z < chunkMin.z || c.x >= chunkMax.x || c.y >= chunkMax.y || c.z >= chunkMax.z) return -1;
        const glm::ivec3 s = chunkMax - chunkMin, l = c - chunkMin;
        return (l.y * s.z + l.z) * s.x + l.x;
    }

    uint8_t BenchField::Get(const glm::ivec3& v) const {
        const glm::ivec3 c(v.x >> kChunkShift, v.y >> kChunkShift, v.z >> kChunkShift);
        const int i = ChunkIndex(c);
        if (i < 0) return c.y < chunkMin.y && c.x >= chunkMin.x && c.x < chunkMax.x && c.z >= chunkMin.z && c.z < chunkMax.z ? below : 0;
        const Chunk* chunk = dense[size_t(i)].get();
        return chunk ? chunk->Get(v.x & kChunkMask, v.y & kChunkMask, v.z & kChunkMask) : uniform[size_t(i)];
    }

    uint16_t BenchField::Owner(const glm::ivec3& v) const {
        const int i = ChunkIndex(glm::ivec3(v.x >> kChunkShift, v.y >> kChunkShift, v.z >> kChunkShift));
        if (i < 0 || !owner[size_t(i)]) return 0;
        return owner[size_t(i)][Chunk::VoxelIndex(v.x & kChunkMask, v.y & kChunkMask, v.z & kChunkMask)];
    }

    float BenchField::Ground(int x, int z) const {
        const int i = std::clamp(x - columnMin.x, 0, columnSize.x - 1), j = std::clamp(z - columnMin.y, 0, columnSize.y - 1);
        return ground[size_t(j) * size_t(columnSize.x) + size_t(i)];
    }

    // --- the run -------------------------------------------------------------------------------------------------------------

    BenchResult RunStructureBench(const BenchStructure& structure, const BenchTerrain& terrain, const BenchOptions& options) {
        const auto start = std::chrono::steady_clock::now();
        BenchResult out;
        out.structure = structure;
        out.terrain = terrain;
        out.name = std::format("{} on {}", BenchStructureName(structure), BenchTerrainName(terrain));
        const float vs = options.voxelSize;
        const float inv = 1.0f / vs;

        // The map and the generator's settings.
        MaterialLibrary library;
        LandGeneratorSettings land;
        land.voxelSize = vs;
        land.materials = RegisterDefaultWorldMaterials(library);
        land.trees = false;
        land.fort = false;
        land.structures = false;
        land.relief = false;
        const bool worldTerrain = terrain.ground == BenchGround::World || terrain.ground == BenchGround::Site;
        if (worldTerrain) {
            if (!options.world) {
                out.error = "this terrain needs the baked world map";
                return out;
            }
            out.map = options.world;
            land.origin = LandWorldOrigin(*options.world);
        } else {
            out.map = SyntheticMap(terrain);
        }
        const bool planned = structure.site >= 0 || structure.group != LandStructureGroup::Wayside;
        if (planned && terrain.ground != BenchGround::Site) {
            out.error = "a planned site stands on its own place: use the site terrain";
            return out;
        }
        if (terrain.ground == BenchGround::Site && !structure.fort && !planned) {
            out.error = "the site terrain is Hollowkeep's or a planned site's: use world:x,z for a structure type";
            return out;
        }
        if (terrain.ground == BenchGround::World && structure.fort) {
            out.error = "the fort stands on its site or on a preset, not at world:x,z";
            return out;
        }
        const LandMap& map = *out.map;
        if (!library.Name(kWorldPalette, kUnwritten).empty()) {
            out.error = "the world palette uses the id the bench marks unwritten voxels with";
            return out;
        }

        // The plan.
        if (structure.custom) {
            out.plan = *structure.custom;
            out.plan.placed = true;
            out.plan.origin = land.origin;
            out.middle = kMiddle;
        } else if (structure.group != LandStructureGroup::Wayside) {
            // Every site of the group as one plan: the records one after another, each opening on its record.
            LandStructures all = PlanLandStructures(map, land);
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            int sites = 0;
            for (LandStructureSite& site : all.sites) {
                if (site.group != structure.group) continue;
                const int offset = int(out.plan.records.size());
                for (const FortRecord& r : site.plan.records) out.plan.records.push_back(r);
                for (FortOpening o : site.plan.openings) {
                    o.record = o.record < 0 ? -1 : o.record + offset;
                    out.plan.openings.push_back(o);
                }
                for (const FortFooting& f : site.plan.footings) out.plan.footings.push_back(f);
                lo = glm::min(lo, site.at);
                hi = glm::max(hi, site.at);
                ++sites;
            }
            if (sites == 0) {
                out.error = "the map plans no site of this group";
                return out;
            }
            out.name = std::format("{} ({} sites) on site", BenchStructureName(structure), sites);
            out.middle = 0.5f * (lo + hi);
            out.plan.placed = true;
            out.plan.keep = out.middle;
            out.plan.origin = land.origin;
        } else if (structure.site >= 0) {
            LandStructures planned = PlanLandStructures(map, land);
            if (size_t(structure.site) >= planned.sites.size()) {
                out.error = std::format("the map plans {} site(s): no site {}", planned.sites.size(), structure.site);
                return out;
            }
            LandStructureSite& site = planned.sites[size_t(structure.site)];
            out.name = std::format("site:{} ({}) on site", structure.site, LandStructureName(site.kind));
            out.structure.kind = site.kind;
            out.plan = std::move(site.plan);
            out.plan.placed = true;
            out.plan.keep = site.at;
            out.plan.origin = land.origin;
            out.middle = site.at;
        } else if (structure.fort) {
            if (terrain.ground != BenchGround::Site) {
                // Hollowkeep's site moved to the preset's middle: the baked site's radii and gate when there is one.
                LandSite site;
                if (options.world && options.world->site.placed) {
                    site = options.world->site;
                } else {
                    site.curtain.fill(26.0f);
                    site.inner.fill(15.0f);
                    site.gate = 12;
                }
                site.placed = true;
                site.x = kMiddle.x;
                site.z = kMiddle.y;
                site.keepGround = LandHeight(map, land, kMiddle.x, kMiddle.y);
                std::const_pointer_cast<LandMap>(out.map)->site = site;
            } else if (!map.site.placed) {
                out.error = "the world map has no site for Hollowkeep";
                return out;
            }
            out.plan = PlanFort(map, land);
            if (structure.part != FortPart::None) {
                std::vector<FortRecord> kept;
                for (const FortRecord& r : out.plan.records)
                    if (r.part == structure.part) kept.push_back(r);
                out.plan.records = std::move(kept);
            }
            out.middle = out.plan.keep;
        } else {
            const glm::vec2 at = terrain.ground == BenchGround::World ? terrain.at : kMiddle;
            LandStructureSite site = PlanLandStructureAt(map, land, structure.kind, at, structure.turn, Hash32(structure.seed * 0x9e3779b9u + 0x62656e63u));
            out.plan = std::move(site.plan);
            out.plan.placed = true;
            out.plan.keep = at;
            out.plan.origin = land.origin;
            out.middle = at;
        }
        out.land = land;
        out.groundAtMiddle = LandHeight(map, land, out.middle.x, out.middle.y);
        FortPlan& plan = out.plan;
        if (plan.records.empty()) {
            out.error = "the plan has no records";
            return out;
        }
        // The doors of the blocks (fortress.md "Towers"): each tower's back door to the bailey and its 2 doors onto the
        // wall walks, the keep's front door, as StampFort cuts them. doorKind: 0 the opening's box, 1 a block's front door,
        // 2 and 3 its doors onto the left and right walks (their voxels are those StampFort's test cuts; on a D-shaped
        // tower's chamfer the box would not fit them).
        std::vector<int> doorKind(plan.openings.size(), 0);
        for (size_t i = 0; i < plan.records.size(); ++i) {
            const FortRecord& r = plan.records[i];
            if (r.shape != FortShape::Block) continue;
            const glm::vec2 o = r.b, side(-o.y, o.x);
            const bool keep = r.block == FortBlock::Keep;
            const float shell = keep ? 3.0f : r.block == FortBlock::GateTower ? kGateTowerShell : r.block == FortBlock::MageTower ? kMageTowerShell : 1.5f;
            FortOpening d;
            d.record = int(i);
            d.across = side;
            d.half = keep ? 1.0f : 0.5f;
            d.depth = 0.5f * shell;
            d.at = r.a + (keep ? o : -o) * (r.half - 0.5f * shell);
            d.sill = r.lo;
            d.head = r.lo + (keep ? 2.4f : 2.25f);
            if ((r.trim & FortTrim_NoBackDoor) == 0) {
                plan.openings.push_back(d);
                doorKind.push_back(1);
            }
            if (keep) continue;
            for (const int s : {1, -1}) {
                const float walk = s > 0 ? r.walkLeft : r.walkRight;
                if (walk < -1.0e29f) continue;
                // The door's middle on the face, the walk's line through it (in the block's u, v); the opening's box reaches
                // in through the shell from the face along that line.
                const glm::vec2 at = s > 0 ? glm::vec2(r.walkLeftU, r.walkLeftV) : glm::vec2(r.walkRightU, r.walkRightV);
                const glm::vec2 dir = s > 0 ? r.walkLeftDir : r.walkRightDir;
                const glm::vec2 through = o * dir.x + side * dir.y;
                FortOpening w;
                w.record = int(i);
                w.across = glm::vec2(-through.y, through.x);
                w.half = 0.5f;
                w.depth = 0.5f * shell;
                w.at = r.a + o * at.x + side * at.y - through * (0.5f * shell);
                w.sill = walk;
                w.head = walk + 2.25f;
                plan.openings.push_back(w);
                doorKind.push_back(s > 0 ? 2 : 3);
            }
        }

        // The field: the records' voxel bounds and a margin.
        glm::ivec3 rmin(INT32_MAX), rmax(INT32_MIN);
        for (const FortRecord& r : plan.records) {
            rmin = glm::min(rmin, r.min);
            rmax = glm::max(rmax, r.max);
        }
        out.boundsMin = glm::vec3(rmin) * vs;
        out.boundsMax = glm::vec3(rmax) * vs;
        {
            // The reach check's and the siege checks' points lie in the field too.
            std::vector<glm::vec3> points = plan.walkTargets;
            if (!points.empty() || !plan.defences.empty()) points.push_back(plan.walkFrom);
            if (!plan.wards.empty()) points.push_back(plan.camp);
            for (const glm::vec3& p : plan.wards) points.push_back(p);
            for (const FortDefence& d : plan.defences) points.push_back(d.at);
            for (const FortRoute& r : plan.routes) {
                points.push_back(r.from);
                points.push_back(r.to);
            }
            for (const glm::vec3& p : points) {
                const glm::ivec3 v(int(std::floor(p.x * inv)), int(std::floor(p.y * inv)), int(std::floor(p.z * inv)));
                rmin = glm::min(rmin, v - int(std::ceil(2.0f * inv)));
                rmax = glm::max(rmax, v + int(std::ceil(2.0f * inv)));
            }
        }
        const int pad = int(std::ceil(options.margin * inv));
        auto fieldPtr = std::make_shared<BenchField>();
        BenchField& field = *fieldPtr;
        field.chunkMin = glm::ivec3(math::FloorDiv(rmin.x - pad, kChunkSize), 0, math::FloorDiv(rmin.z - pad, kChunkSize));
        field.chunkMax = glm::ivec3(math::FloorDiv(rmax.x + pad - 1, kChunkSize) + 1, 0, math::FloorDiv(rmax.z + pad - 1, kChunkSize) + 1);
        const std::shared_ptr<IWorldGenerator> generator = CreateLandGenerator(out.map, land);
        int lowRow = math::FloorDiv(rmin.y, kChunkSize) - 1, highRow = math::FloorDiv(rmax.y - 1, kChunkSize) + 1;
        uint8_t below = land.materials.stoneDark;
        const int threads = options.threads > 0 ? options.threads : std::max(1, int(std::thread::hardware_concurrency()));
        {
            const int wide = field.chunkMax.x - field.chunkMin.x, columns = wide * (field.chunkMax.z - field.chunkMin.z);
            std::vector<ColumnClass> classes(static_cast<size_t>(columns));
            std::vector<std::thread> workers;
            for (int w = 0; w < threads; ++w)
                workers.emplace_back([&, w] {
                    for (int col = w; col < columns; col += threads)
                        classes[size_t(col)] = generator->ClassifyColumn(field.chunkMin.x + col % wide, field.chunkMin.z + col / wide);
                });
            for (std::thread& t : workers) t.join();
            for (const ColumnClass& c : classes) {
                lowRow = std::min(lowRow, c.solidBelow - 1);
                highRow = std::max(highRow, c.emptyFrom);
                below = c.solidId;
            }
        }
        field.chunkMin.y = lowRow;
        field.chunkMax.y = highRow + 1;
        field.below = below;
        const glm::ivec3 size = field.chunkMax - field.chunkMin;
        const size_t total = size_t(size.x) * size_t(size.y) * size_t(size.z);
        field.uniform.assign(total, 0);
        field.dense.resize(total);
        field.owner.resize(total);
        field.columnMin = glm::ivec2(field.chunkMin.x, field.chunkMin.z) * kChunkSize;
        field.columnSize = glm::ivec2(size.x, size.z) * kChunkSize;
        field.ground.assign(size_t(field.columnSize.x) * size_t(field.columnSize.y), 0.0f);

        // Generation, column by column on the workers: the ground, then each record alone into a chunk of unwritten
        // voxels, copied over the ground with its owner (stamping the records one by one in plan order gives StampFort's
        // voxels). A Vein and the bands of a Cavern read the rock they replace: those are stamped once more over the chunk
        // as it is, and what changes there is theirs too.
        // Per worker: (earlier record, later record) -> voxels the later one wrote over the earlier one's; [1] only where
        // the id changed.
        std::vector<std::array<std::map<std::pair<int, int>, uint32_t>, 2>> overwrites(static_cast<size_t>(threads));
        {
            std::vector<std::thread> workers;
            const int columns = size.x * size.z;
            for (int w = 0; w < threads; ++w)
                workers.emplace_back([&, w] {
                    FortPlan one;
                    one.placed = true;
                    one.site = plan.site;
                    one.origin = plan.origin;
                    one.keep = plan.keep;
                    one.texts = plan.texts;   // a Carve record names its text by index
                    one.records.resize(1);
                    auto scratch = std::make_unique<Chunk>(), painted = std::make_unique<Chunk>();
                    auto chunk = std::make_unique<Chunk>();
                    float ground[kChunkSize * kChunkSize];
                    std::vector<size_t> over;   // the records over the column, in plan order: the others change nothing in it
                    for (int col = w; col < columns; col += threads) {
                        const int cx = field.chunkMin.x + col % size.x, cz = field.chunkMin.z + col / size.x;
                        for (int z = 0; z < kChunkSize; ++z)
                            for (int x = 0; x < kChunkSize; ++x) {
                                const float wx = (float(cx * kChunkSize + x) + 0.5f) * vs, wz = (float(cz * kChunkSize + z) + 0.5f) * vs;
                                const float h = LandHeight(map, land, wx, wz) * inv;
                                ground[x + z * kChunkSize] = h;
                            }
                        const glm::ivec3 c0(cx * kChunkSize, 0, cz * kChunkSize);
                        // The field's ground is the ground after the terrain records (a crag, a ward's floor, the road).
                        float shaped[kChunkSize * kChunkSize];
                        std::copy(ground, ground + kChunkSize * kChunkSize, shaped);
                        over.clear();
                        for (size_t ri = 0; ri < plan.records.size(); ++ri) {
                            const FortRecord& r = plan.records[ri];
                            if (r.max.x > c0.x && r.min.x < c0.x + kChunkSize && r.max.z > c0.z && r.min.z < c0.z + kChunkSize) over.push_back(ri);
                        }
                        for (const size_t ri : over) ShapeFortGround(plan.records[ri], vs, c0.x, c0.z, shaped);
                        for (int z = 0; z < kChunkSize; ++z)
                            for (int x = 0; x < kChunkSize; ++x) {
                                const int gi = cx * kChunkSize + x - field.columnMin.x, gj = cz * kChunkSize + z - field.columnMin.y;
                                field.ground[size_t(gj) * size_t(field.columnSize.x) + size_t(gi)] = shaped[x + z * kChunkSize];
                            }
                        for (int cy = field.chunkMin.y; cy < field.chunkMax.y; ++cy) {
                            const glm::ivec3 coord(cx, cy, cz);
                            const int index = field.ChunkIndex(coord);
                            *chunk = Chunk{};
                            const ChunkContent content = generator->Generate(coord, *chunk);
                            if (content.kind == ChunkKind::Uniform) std::memset(chunk->ids, content.uniformId, sizeof(chunk->ids));
                            const int y0 = cy * kChunkSize;
                            std::unique_ptr<uint16_t[]> owner;
                            float before[kChunkSize * kChunkSize];
                            std::copy(ground, ground + kChunkSize * kChunkSize, before);
                            for (const size_t ri : over) {
                                const FortRecord& r = plan.records[ri];
                                const glm::ivec3 lo = glm::max(r.min, glm::ivec3(c0.x, y0, c0.z));
                                const glm::ivec3 hi = glm::min(r.max, glm::ivec3(c0.x, y0, c0.z) + kChunkSize);
                                // Each record on the ground the terrain records before it left, as StampFort chains them.
                                if (lo.x >= hi.x || lo.y >= hi.y || lo.z >= hi.z) {
                                    ShapeFortGround(r, vs, c0.x, c0.z, before);
                                    continue;
                                }
                                std::memset(scratch->ids, kUnwritten, sizeof(scratch->ids));
                                one.records[0] = r;
                                StampFort(one, land.materials, vs, coord, before, *scratch);
                                const bool reads = r.shape == FortShape::Vein || (r.shape == FortShape::Cavern && r.fill != 0);
                                if (reads) {
                                    std::memcpy(painted->ids, chunk->ids, sizeof(painted->ids));
                                    StampFort(one, land.materials, vs, coord, before, *painted);
                                }
                                ShapeFortGround(r, vs, c0.x, c0.z, before);
                                if (!owner) {
                                    owner = std::make_unique<uint16_t[]>(size_t(kChunkVolume));
                                    std::memset(owner.get(), 0, sizeof(uint16_t) * size_t(kChunkVolume));
                                }
                                // Neighbouring voxels mostly overwrite the same record: the maps are asked when it changes.
                                uint16_t lastWas = 0;
                                uint32_t* wrote = nullptr;
                                for (int z = lo.z; z < hi.z; ++z)
                                    for (int y = lo.y; y < hi.y; ++y)
                                        for (int x = lo.x; x < hi.x; ++x) {
                                            const uint32_t vi = Chunk::VoxelIndex(x - c0.x, y - y0, z - c0.z);
                                            uint8_t id = scratch->ids[vi];
                                            if (id == kUnwritten && reads && painted->ids[vi] != chunk->ids[vi]) id = painted->ids[vi];
                                            if (id == kUnwritten) continue;
                                            const uint16_t was = owner[vi];
                                            if (was != 0 && int(was) - 1 != int(ri)) {
                                                if (was != lastWas) {
                                                    lastWas = was;
                                                    wrote = &overwrites[size_t(w)][0][{int(was) - 1, int(ri)}];
                                                }
                                                ++*wrote;
                                                if (chunk->ids[vi] != id) ++overwrites[size_t(w)][1][{int(was) - 1, int(ri)}];
                                            }
                                            chunk->ids[vi] = id;
                                            owner[vi] = uint16_t(ri + 1);
                                        }
                            }
                            chunk->RebuildOccupancy();
                            const int uniformId = chunk->UniformId();
                            if (uniformId >= 0 && !owner) {
                                field.uniform[size_t(index)] = uint8_t(uniformId);
                            } else {
                                field.dense[size_t(index)] = std::move(chunk);
                                chunk = std::make_unique<Chunk>();
                            }
                            field.owner[size_t(index)] = std::move(owner);
                        }
                    }
                });
            for (std::thread& t : workers) t.join();
        }
        std::map<std::pair<int, int>, uint32_t> overwrite, changed;
        for (const auto& m : overwrites) {
            for (const auto& [k, count] : m[0]) overwrite[k] += count;
            for (const auto& [k, count] : m[1]) changed[k] += count;
        }
        out.field = fieldPtr;
        out.chunks = total;
        for (const auto& d : field.dense) out.denseChunks += d ? 1 : 0;
        const auto generated = std::chrono::steady_clock::now();
        out.generateSeconds = std::chrono::duration<double>(generated - start).count();
        if (!options.checks) {
            out.seconds = out.generateSeconds;
            return out;
        }

        // --- the checks ------------------------------------------------------------------------------------------------
        std::array<bool, 256> solidId{};
        for (int id = 1; id < 256; ++id) {
            solidId[size_t(id)] = (library.Get(kWorldPalette, uint8_t(id)).flags & kNonStructuralFlags) == 0;
        }
        const auto get = [&](const glm::ivec3& v) { return field.Get(v); };
        const auto solid = [&](const glm::ivec3& v) { return solidId[get(v)]; };
        const auto own = [&](const glm::ivec3& v) { return int(field.Owner(v)) - 1; };
        const auto isTerrain = [&](const glm::ivec3& v) { return solid(v) && field.Owner(v) == 0; };
        const auto V = [&](float metres) { return int(std::floor(metres * inv)); };
        const auto centre = [&](const glm::ivec3& v) { return (glm::vec3(v) + 0.5f) * vs; };
        const auto rowOf = [&](float metres) { return int(std::ceil(metres * inv - 0.5f)); };   // the first row whose centre is at or over it
        const size_t n = plan.records.size();
        // A record that leaves solid voxels (a liquid box does not).
        const auto solidRecord = [&](size_t i) {
            const FortRecord& r = plan.records[i];
            return Solid(r) && ((r.shape != FortShape::Box && r.shape != FortShape::Beam) || solidId[r.id]);
        };
        const auto partOf = [&](int i) { return i >= 0 && size_t(i) < n ? plan.records[size_t(i)].part : FortPart::None; };
        const auto add = [&](BenchCheck check, std::string what, glm::vec3 at, uint32_t voxels, float metres, int record, int other) {
            BenchDefect d;
            d.check = check;
            d.what = std::move(what);
            d.at = at;
            d.voxels = voxels;
            d.size = metres;
            d.record = record;
            d.other = other;
            d.part = partOf(record);
            out.defects.push_back(std::move(d));
        };

        // What each record owns at the end: its solid voxels' box and count.
        std::vector<Box3> owned(n);
        for (int cy = field.chunkMin.y; cy < field.chunkMax.y; ++cy)
            for (int cz = field.chunkMin.z; cz < field.chunkMax.z; ++cz)
                for (int cx = field.chunkMin.x; cx < field.chunkMax.x; ++cx) {
                    const int index = field.ChunkIndex({cx, cy, cz});
                    const uint16_t* o = field.owner[size_t(index)].get();
                    if (!o) continue;
                    const Chunk* chunk = field.dense[size_t(index)].get();
                    for (int z = 0; z < kChunkSize; ++z)
                        for (int y = 0; y < kChunkSize; ++y)
                            for (int x = 0; x < kChunkSize; ++x) {
                                const uint32_t vi = Chunk::VoxelIndex(x, y, z);
                                if (o[vi] == 0) continue;
                                const uint8_t id = chunk ? chunk->ids[vi] : field.uniform[size_t(index)];
                                if (solidId[id]) owned[size_t(o[vi] - 1)].Add(glm::ivec3(cx, cy, cz) * kChunkSize + glm::ivec3(x, y, z));
                            }
                }
        // The box of the solid voxels record i writes by itself within rows [y0, y1) (what later records left of it aside):
        // StampFort of the record alone, on the field's ground.
        FortPlan alone;
        alone.placed = true;
        alone.site = plan.site;
        alone.origin = plan.origin;
        alone.keep = plan.keep;
        alone.texts = plan.texts;
        alone.records.resize(1);
        auto aloneChunk = std::make_unique<Chunk>();
        const auto writtenIn = [&](int i, int y0, int y1) {
            Box3 b;
            const FortRecord& r = plan.records[size_t(i)];
            alone.records[0] = r;
            const glm::ivec3 lo(r.min.x, std::max(r.min.y, y0), r.min.z), hi(r.max.x, std::min(r.max.y, y1), r.max.z);
            if (lo.y >= hi.y) return b;
            float ground[kChunkSize * kChunkSize];
            for (int cy = math::FloorDiv(lo.y, kChunkSize); cy <= math::FloorDiv(hi.y - 1, kChunkSize); ++cy)
                for (int cz = math::FloorDiv(lo.z, kChunkSize); cz <= math::FloorDiv(hi.z - 1, kChunkSize); ++cz)
                    for (int cx = math::FloorDiv(lo.x, kChunkSize); cx <= math::FloorDiv(hi.x - 1, kChunkSize); ++cx) {
                        const glm::ivec3 c0 = glm::ivec3(cx, cy, cz) * kChunkSize;
                        for (int z = 0; z < kChunkSize; ++z)
                            for (int x = 0; x < kChunkSize; ++x) ground[x + z * kChunkSize] = field.Ground(c0.x + x, c0.z + z);
                        std::memset(aloneChunk->ids, kUnwritten, sizeof(aloneChunk->ids));
                        StampFort(alone, land.materials, vs, {cx, cy, cz}, ground, *aloneChunk);
                        const glm::ivec3 a = glm::max(lo, c0), e = glm::min(hi, c0 + kChunkSize);
                        for (int y = a.y; y < e.y; ++y)
                            for (int z = a.z; z < e.z; ++z)
                                for (int x = a.x; x < e.x; ++x) {
                                    const uint8_t id = aloneChunk->ids[Chunk::VoxelIndex(x - c0.x, y - c0.y, z - c0.z)];
                                    if (id != kUnwritten && solidId[id]) b.Add({x, y, z});
                                }
                    }
            return b;
        };
        // True when a voxel of record a touches (shares a face with) a voxel of record b, or one wrote over the other.
        const auto touches = [&](int a, int b) {
            if (overwrite.count({a, b}) || overwrite.count({b, a})) return true;
            const Box3& A = owned[size_t(a)];
            const Box3& B = owned[size_t(b)];
            if (A.Empty() || B.Empty()) return false;
            const glm::ivec3 lo = glm::max(A.min, B.min - 1), hi = glm::min(A.max, B.max + 1);
            for (int y = lo.y; y <= hi.y; ++y)
                for (int z = lo.z; z <= hi.z; ++z)
                    for (int x = lo.x; x <= hi.x; ++x) {
                        const glm::ivec3 v(x, y, z);
                        if (own(v) != a) continue;
                        for (const glm::ivec3 d : {glm::ivec3(1, 0, 0), glm::ivec3(-1, 0, 0), glm::ivec3(0, 1, 0), glm::ivec3(0, -1, 0), glm::ivec3(0, 0, 1),
                                                   glm::ivec3(0, 0, -1)})
                            if (own(v + d) == b) return true;
                    }
            return false;
        };
        // A seam: two records meant to meet that share no voxel face, with air in the box between what they own. A record
        // that later records covered whole is not looked at (nothing of it shows).
        const auto seam = [&](int a, int b, std::string what) {
            const Box3& A = owned[size_t(a)];
            const Box3& B = owned[size_t(b)];
            if (A.Empty() || B.Empty() || touches(a, b)) return;
            glm::ivec3 lo, hi;
            int gap = 0;
            for (int k = 0; k < 3; ++k) {
                if (A.max[k] < B.min[k]) {
                    lo[k] = A.max[k] + 1;
                    hi[k] = B.min[k] - 1;
                } else if (B.max[k] < A.min[k]) {
                    lo[k] = B.max[k] + 1;
                    hi[k] = A.min[k] - 1;
                } else {
                    lo[k] = std::max(A.min[k], B.min[k]);
                    hi[k] = std::min(A.max[k], B.max[k]);
                    continue;
                }
                gap = std::max(gap, hi[k] - lo[k] + 1);
            }
            if (gap == 0) return;   // they meet edge to edge: no hole between them
            uint32_t air = 0;
            for (int y = lo.y; y <= hi.y; ++y)
                for (int z = lo.z; z <= hi.z; ++z)
                    for (int x = lo.x; x <= hi.x; ++x) air += solid({x, y, z}) ? 0u : 1u;
            if (air == 0) return;
            add(BenchCheck::Seam, std::move(what), (glm::vec3(lo + hi) + 1.0f) * 0.5f * vs, air, float(gap) * vs, a, b);
        };

        // 1. Floating: the cell graph's nodes (6-connected components per 8^3 cell, BuildChunkGraph) joined over links
        // and chunk faces; what reaches the field's bottom or sides stands on the ground.
        {
            const GraphMaterials gm = MakeGraphMaterials(&library, kNonStructuralFlags);
            std::vector<ChunkGraph> graphs(total);
            std::array<std::unique_ptr<ChunkGraph>, 256> shared;
            std::vector<const ChunkGraph*> graphOf(total, nullptr);
            for (size_t i = 0; i < total; ++i) {
                if (field.dense[i]) continue;
                const uint8_t id = field.uniform[i];
                if (!shared[id]) {
                    shared[id] = std::make_unique<ChunkGraph>();
                    BuildChunkGraph(*shared[id], glm::ivec3(0), nullptr, id, gm);
                }
                graphOf[i] = shared[id].get();
            }
            {
                std::vector<std::thread> workers;
                for (int w = 0; w < threads; ++w)
                    workers.emplace_back([&, w] {
                        for (size_t i = size_t(w); i < total; i += size_t(threads))
                            if (field.dense[i]) BuildChunkGraph(graphs[i], glm::ivec3(0), field.dense[i].get(), 0, gm);
                    });
                for (std::thread& t : workers) t.join();
            }
            std::vector<uint32_t> base(total + 1, 0);
            for (size_t i = 0; i < total; ++i) {
                if (field.dense[i]) graphOf[i] = &graphs[i];
                base[i + 1] = base[i] + uint32_t(graphOf[i]->nodes.size());
            }
            const uint32_t groundNode = base[total];
            Sets sets(size_t(groundNode) + 1);
            const auto cellIndex = [](int x, int y, int z) { return x + 4 * y + 16 * z; };
            for (int cy = field.chunkMin.y; cy < field.chunkMax.y; ++cy)
                for (int cz = field.chunkMin.z; cz < field.chunkMax.z; ++cz)
                    for (int cx = field.chunkMin.x; cx < field.chunkMax.x; ++cx) {
                        const glm::ivec3 c(cx, cy, cz);
                        const int i = field.ChunkIndex(c);
                        const ChunkGraph& g = *graphOf[size_t(i)];
                        for (size_t k = 0; k < g.nodes.size(); ++k) {
                            const GraphNode& node = g.nodes[k];
                            for (uint32_t l = node.firstLink; l < uint32_t(node.firstLink) + node.linkCount; ++l)
                                sets.Join(base[size_t(i)] + uint32_t(k), base[size_t(i)] + g.links[l].node);
                        }
                        // The field's bottom and sides: the ground goes on there.
                        for (int axis = 0; axis < 3; ++axis)
                            for (int sideOf = 0; sideOf < 2; ++sideOf) {
                                if (axis == 1 && sideOf == 1) continue;   // the sky
                                const int edge = sideOf == 0 ? field.chunkMin[axis] : field.chunkMax[axis] - 1;
                                if (c[axis] != edge) continue;
                                const uint8_t face = uint8_t(axis * 2 + sideOf);
                                const int cell = sideOf == 0 ? 0 : 3;
                                for (size_t k = 0; k < g.nodes.size(); ++k) {
                                    const GraphNode& node = g.nodes[k];
                                    const int nc[3] = {node.cell & 3, (node.cell >> 2) & 3, node.cell >> 4};
                                    if (nc[axis] == cell && node.face[face] != 0) sets.Join(base[size_t(i)] + uint32_t(k), groundNode);
                                }
                            }
                        // The +x, +y, +z neighbours.
                        for (int axis = 0; axis < 3; ++axis) {
                            glm::ivec3 nb = c;
                            ++nb[axis];
                            const int j = field.ChunkIndex(nb);
                            if (j < 0) continue;
                            const ChunkGraph& h = *graphOf[size_t(j)];
                            if (g.nodes.empty() || h.nodes.empty()) continue;
                            const uint8_t face = uint8_t(axis * 2 + 1);
                            for (int u = 0; u < 4; ++u)
                                for (int v = 0; v < 4; ++v) {
                                    int a3[3], b3[3];
                                    const int other[2] = {axis == 0 ? 1 : 0, axis == 2 ? 1 : 2};
                                    a3[axis] = 3;
                                    b3[axis] = 0;
                                    a3[other[0]] = b3[other[0]] = u;
                                    a3[other[1]] = b3[other[1]] = v;
                                    const int ca = cellIndex(a3[0], a3[1], a3[2]), cb = cellIndex(b3[0], b3[1], b3[2]);
                                    for (uint32_t p = g.cellFirst[size_t(ca)]; p < g.cellFirst[size_t(ca) + 1]; ++p)
                                        for (uint32_t q = h.cellFirst[size_t(cb)]; q < h.cellFirst[size_t(cb) + 1]; ++q)
                                            if (BondVoxels(g.nodes[p], h.nodes[q], face) != 0) sets.Join(base[size_t(i)] + p, base[size_t(j)] + q);
                                }
                        }
                    }
            // Components that do not reach the ground and hold a record's voxels.
            const uint32_t groundRoot = sets.Find(groundNode);
            std::map<uint32_t, std::vector<std::pair<int, uint32_t>>> loose;
            for (size_t i = 0; i < total; ++i)
                for (uint32_t k = 0; k < uint32_t(graphOf[i]->nodes.size()); ++k)
                    if (sets.Find(base[i] + k) != groundRoot) loose[sets.Find(base[i] + k)].push_back({int(i), k});
            for (const auto& [root, nodes] : loose) {
                Box3 box;
                std::map<int, uint32_t> byRecord;
                for (const auto& [i, k] : nodes) {
                    const int l = int(i);
                    const glm::ivec3 s = field.chunkMax - field.chunkMin;
                    const glm::ivec3 c = field.chunkMin + glm::ivec3(l % s.x, l / (s.x * s.z), (l / s.x) % s.z);
                    const GraphNode& node = graphOf[size_t(i)]->nodes[k];
                    const std::array<uint64_t, 8> slices = NodeVoxels(field.dense[size_t(i)].get(), field.uniform[size_t(i)], node, gm);
                    const glm::ivec3 cell0 = c * kChunkSize + glm::ivec3(node.cell & 3, (node.cell >> 2) & 3, node.cell >> 4) * kCellSize;
                    for (int z = 0; z < 8; ++z)
                        for (uint64_t bits = slices[size_t(z)]; bits != 0; bits &= bits - 1) {
                            const int b = std::countr_zero(bits);
                            const glm::ivec3 v = cell0 + glm::ivec3(b & 7, b >> 3, z);
                            const int r = own(v);
                            if (r < 0) continue;
                            box.Add(v);
                            ++byRecord[r];
                        }
                }
                if (box.Empty()) continue;
                int record = -1;
                uint32_t most = 0;
                for (const auto& [r, count] : byRecord)
                    if (count > most) {
                        most = count;
                        record = r;
                    }
                add(BenchCheck::Floating, "floating", (glm::vec3(box.min + box.max) + 1.0f) * 0.5f * vs, box.count, 0.0f, record, -1);
            }
        }

        // 2. Seams. Records meant to meet, from the plan's own data: two boxes (Box, level axis-aligned Beam) whose nominal
        // volumes touch or overlap; a beam whose end lies in a box; two Wall runs sharing an end; a Wall run ending at a
        // Block's middle (a tower on the curtain's corner); a Roof over the Block it shares its middle with.
        std::vector<glm::vec3> nlo(n), nhi(n);
        std::vector<uint8_t> hasNominal(n, 0);
        for (size_t i = 0; i < n; ++i) hasNominal[i] = Nominal(plan.records[i], nlo[i], nhi[i]) ? 1 : 0;
        const auto boxLike = [&](size_t i) {
            const FortRecord& r = plan.records[i];
            return (r.shape == FortShape::Box || r.shape == FortShape::Beam) && solidId[r.id] && r.id != 0 && hasNominal[i];
        };
        // A near miss: the plan puts two boxes at most a voxel apart (0.13 m at the finer sizes) side by side, along x or
        // z, while they share at least a voxel on the other axes: a slot no plan means (a table's top beside its legs).
        const float nearMiss = std::max(vs, 0.13f) + kEps;
        struct Pair {
            int a, b;
            bool butt;   // the nominal volumes touch and do not overlap
            bool near;   // a near miss
        };
        std::vector<Pair> pairs;
        for (size_t i = 0; i < n; ++i) {
            if (!boxLike(i)) continue;
            for (size_t j = i + 1; j < n; ++j) {
                if (!boxLike(j)) continue;
                int touching = 0, apart = 0;
                for (int k = 0; k < 3; ++k) {
                    const float g = std::max(nlo[j][k] - nhi[i][k], nlo[i][k] - nhi[j][k]);
                    if (g > nearMiss) {
                        touching = -10;
                        break;
                    }
                    if (g > kEps && k == 1) {
                        touching = -10;   // one over the other with a clearance (a hanging bell): no near miss
                        break;
                    }
                    if (g > kEps) ++apart;
                    else if (g >= -kEps) ++touching;
                    else if (g > -(vs - kEps)) touching = -10;   // they share less than a voxel on this axis
                }
                if (touching < 0 || touching + apart > 1) continue;
                pairs.push_back({int(i), int(j), touching == 1, apart == 1});
            }
        }
        for (const Pair& p : pairs) {
            seam(p.a, p.b, p.near ? "near miss" : "gap");
            if (p.butt) {
                const auto it = changed.find({p.a, p.b});
                if (it != changed.end()) {
                    const Box3& A = owned[size_t(p.a)];
                    add(BenchCheck::Seam, "overlap", (glm::vec3(A.min + A.max) + 1.0f) * 0.5f * vs, it->second, 0.0f, p.a, p.b);
                }
            }
        }
        for (size_t i = 0; i < n; ++i) {
            const FortRecord& r = plan.records[i];
            if (r.shape == FortShape::Beam && solidRecord(i) && !hasNominal[i]) {
                // A beam's ends in a box they rest in or on.
                for (int e = 0; e < 2; ++e) {
                    const glm::vec2 p = e == 0 ? r.a : r.b;
                    const float y0 = r.lo + (e == 1 ? r.height : 0.0f), y1 = r.hi + (e == 1 ? r.height : 0.0f);
                    for (size_t j = 0; j < n; ++j) {
                        if (j == i || !boxLike(j)) continue;
                        if (p.x < nlo[j].x - kEps || p.x > nhi[j].x + kEps || p.y < nlo[j].z - kEps || p.y > nhi[j].z + kEps) continue;
                        if (y1 < nlo[j].y - kEps || y0 > nhi[j].y + kEps) continue;
                        seam(int(i), int(j), "beam end");
                    }
                }
            }
            if (r.shape == FortShape::Wall) {
                for (size_t j = 0; j < n; ++j) {
                    const FortRecord& s = plan.records[j];
                    const bool inGap = (r.gapHi >= r.gapLo && glm::length(r.b - r.a) - r.half <= r.gapHi) || (s.gapHi >= s.gapLo && s.half >= s.gapLo);
                    if (j != i && s.shape == FortShape::Wall && glm::length(r.b - s.a) < kEps && !inGap) seam(int(i), int(j), "wall joint");
                    if (s.shape == FortShape::Block && (glm::length(r.a - s.a) < kEps || glm::length(r.b - s.a) < kEps)) seam(int(i), int(j), "wall to tower");
                }
            }
            // The mage tower's cone is a cupola on posts over the deck: the posts carry it, and the floating check sees them.
            if (r.shape == FortShape::Roof && r.block != FortBlock::MageTower) {
                for (size_t j = 0; j < n; ++j) {
                    const FortRecord& s = plan.records[j];
                    if (s.shape == FortShape::Block && glm::length(r.a - s.a) < kEps) seam(int(i), int(j), "roof on block");
                }
            }
        }

        // Near misses count once per cluster: records joined by near misses are one slot in the plan (a rubble mound of
        // many boxes beside a wall), one defect with their voxels summed.
        {
            std::vector<BenchDefect> kept, near;
            for (BenchDefect& d : out.defects) (d.check == BenchCheck::Seam && d.what == "near miss" ? near : kept).push_back(std::move(d));
            Sets joined(n);
            for (const BenchDefect& d : near) joined.Join(uint32_t(d.record), uint32_t(d.other));
            std::map<uint32_t, size_t> cluster;
            for (const BenchDefect& d : near) {
                const uint32_t root = joined.Find(uint32_t(d.record));
                const auto it = cluster.find(root);
                if (it == cluster.end()) {
                    cluster[root] = kept.size();
                    kept.push_back(d);
                } else {
                    kept[it->second].voxels += d.voxels;
                }
            }
            out.defects = std::move(kept);
        }

        // 3. Buried and cut.
        // Openings: their volume must be air, and no ground may stand in front of them.
        const auto openingVoxels = [&](const FortOpening& o, float through0, float through1, auto&& visit) {
            const glm::vec2 nrm(o.across.y, -o.across.x);
            const float reach = std::abs(o.half) + std::max(std::abs(through0), std::abs(through1)) + vs;
            const glm::ivec3 lo(V(o.at.x - reach), rowOf(o.sill), V(o.at.y - reach));
            const glm::ivec3 hi(V(o.at.x + reach), rowOf(o.head) - 1, V(o.at.y + reach));
            for (int z = lo.z; z <= hi.z; ++z)
                for (int x = lo.x; x <= hi.x; ++x) {
                    const glm::vec2 q = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - o.at;
                    const float along = Dot(q, o.across), through = Dot(q, nrm);
                    if (std::abs(along) >= o.half || through < through0 || through > through1) continue;
                    for (int y = lo.y; y <= hi.y; ++y) visit(glm::ivec3(x, y, z));
                }
        };
        // A voxel of a block's door, by the test StampFort cuts it with.
        const auto inDoor = [&](int kind, const FortOpening& o, const glm::ivec3& v) {
            if (kind == 0) return true;
            const FortRecord& r = plan.records[size_t(o.record)];
            const glm::vec2 ax = r.b, side(-ax.y, ax.x);
            const glm::vec2 q = glm::vec2(centre(v).x, centre(v).z) - r.a;
            const float u = Dot(q, ax), w = Dot(q, side), au = std::abs(u), aw = std::abs(w);
            const bool keep = r.block == FortBlock::Keep;
            const float dist = keep || u <= 0.0f ? std::max(au, aw) : std::max(std::max(u, aw), (u + aw) * 0.70710678f);
            const float shell = keep ? 3.0f : r.block == FortBlock::GateTower ? kGateTowerShell : r.block == FortBlock::MageTower ? kMageTowerShell : 1.5f;
            if (dist < r.half - shell) return false;
            if (kind == 1) return aw < o.half && (keep ? u > 0.0f : u < 0.0f) && dist <= r.half;
            const glm::vec2 c = kind == 2 ? glm::vec2(r.walkLeftU, r.walkLeftV) : glm::vec2(r.walkRightU, r.walkRightV);
            const glm::vec2 d = kind == 2 ? r.walkLeftDir : r.walkRightDir;
            return std::abs((u - c.x) * d.y - (w - c.y) * d.x) < 0.5f && u * d.x + w * d.y > 0.0f && dist <= r.half + 0.25f;
        };
        // For a block's door the box is widened by a metre: its test decides.
        for (size_t oi = 0; oi < plan.openings.size(); ++oi) {
            const FortOpening& o = plan.openings[oi];
            const int kind = doorKind[oi];
            uint32_t blocked = 0, ground = 0;
            Box3 where, groundAt;
            FortOpening wide = o;
            if (kind != 0) {
                wide.half += 1.0f;
                wide.depth += 1.0f;
            }
            std::map<int, uint32_t> by;
            openingVoxels(wide, -wide.depth, wide.depth, [&](const glm::ivec3& v) {
                if (inDoor(kind, o, v) && solid(v)) {
                    ++blocked;
                    where.Add(v);
                    ++by[own(v)];
                }
            });
            int blocker = -1;
            uint32_t most = 0;
            for (const auto& [rec, count] : by)
                if (count > most) {
                    most = count;
                    blocker = rec;
                }
            for (const float s : {-1.0f, 1.0f})
                openingVoxels(o, s > 0.0f ? o.depth : -o.depth - vs, s > 0.0f ? o.depth + vs : -o.depth, [&](const glm::ivec3& v) {
                    if (isTerrain(v)) {
                        ++ground;
                        groundAt.Add(v);
                    }
                });
            if (blocked) add(BenchCheck::Buried, "opening blocked", (glm::vec3(where.min + where.max) + 1.0f) * 0.5f * vs, blocked, 0.0f, o.record, blocker);
            if (ground) add(BenchCheck::Buried, "ground before opening", (glm::vec3(groundAt.min + groundAt.max) + 1.0f) * 0.5f * vs, ground, 0.0f, o.record, -1);
        }
        // Floors under the ground and tops cut by it: a record's top voxel in a column with ground on it.
        for (size_t i = 0; i < n; ++i) {
            const FortRecord& r = plan.records[i];
            if ((r.trim & FortTrim_Rooted) != 0 && r.shape == FortShape::Box) continue;
            if (!solidRecord(i) || r.shape == FortShape::Tunnel || r.shape == FortShape::Spiral || owned[i].Empty()) continue;
            const bool floor = r.shape == FortShape::Box && r.hi - r.lo <= 0.5f + kEps && r.b.x - r.a.x >= 1.0f && r.b.y - r.a.y >= 1.0f;
            const Box3& b = owned[i];
            // Per column of its box: its top voxel, and whether that top lies under the ground (terrain on it). A column
            // under the ground near one where the record stands out of it is the buried toe of a face (a batter, a skirt):
            // only buried columns with no such column near count.
            const int sx = b.max.x - b.min.x + 1, sz = b.max.z - b.min.z + 1;
            std::vector<int> tops(size_t(sx) * size_t(sz), INT32_MIN);
            std::vector<uint8_t> under(tops.size(), 0);
            for (int z = b.min.z; z <= b.max.z; ++z)
                for (int x = b.min.x; x <= b.max.x; ++x) {
                    const size_t c = size_t(z - b.min.z) * size_t(sx) + size_t(x - b.min.x);
                    for (int y = b.max.y; y >= b.min.y; --y)
                        if (own({x, y, z}) == int(i) && solid({x, y, z})) {
                            tops[c] = y;
                            under[c] = isTerrain({x, y + 1, z}) ? 1 : 0;
                            break;
                        }
                }
            // Within 1.5 m of a column where it stands out (a batter's or a skirt's reach), a buried column is a toe.
            const int reach = int(std::ceil(1.5f * inv));
            std::vector<uint8_t> out(tops.size(), 0), rows(tops.size(), 0);
            for (size_t c = 0; c < tops.size(); ++c) out[c] = tops[c] != INT32_MIN && !under[c] ? 1 : 0;
            for (int z = 0; z < sz; ++z)
                for (int x = 0; x < sx; ++x)
                    for (int k = std::max(0, x - reach); k <= std::min(sx - 1, x + reach) && !rows[size_t(z) * size_t(sx) + size_t(x)]; ++k)
                        rows[size_t(z) * size_t(sx) + size_t(x)] = out[size_t(z) * size_t(sx) + size_t(k)];
            uint32_t columns = 0;
            Box3 at;
            for (int z = 0; z < sz; ++z)
                for (int x = 0; x < sx; ++x) {
                    const size_t c = size_t(z) * size_t(sx) + size_t(x);
                    if (!under[c]) continue;
                    bool toe = false;
                    for (int k = std::max(0, z - reach); k <= std::min(sz - 1, z + reach) && !toe; ++k) toe = rows[size_t(k) * size_t(sx) + size_t(x)] != 0;
                    if (toe) continue;
                    ++columns;
                    at.Add({b.min.x + x, tops[c], b.min.z + z});
                }
            if (columns) add(BenchCheck::Buried, floor ? "floor under ground" : "top under ground", (glm::vec3(at.min + at.max) + 1.0f) * 0.5f * vs, columns, 0.0f, int(i), -1);
        }

        // Faces banked by the land: a castle wall or block whose outer face has land (natural ground or a terrain record)
        // standing more than 2 m over its foot 1.5-3 m out of it. Such a face is no face: the hill runs onto the wall and no
        // one reaches its foot (the owner's rule: a structure adapts to its terrain and its walls stand free).
        {
            const auto land = [&](const glm::ivec3& v) {
                if (!solid(v)) return false;
                const int o = own(v);
                return o < 0 || plan.records[size_t(o)].shape == FortShape::Crag || plan.records[size_t(o)].shape == FortShape::Road;
            };
            // The top of the land in the column of p (metres) under `from` and over `to` (metres); -1e30 when the first
            // solid voxel there is a building's (a tower, a wall: no ground to judge) or there is none. With `hill`, a
            // ward's terrace is no land: another ward beside a wall is the plan's layout, not hill banking it.
            const auto landTop = [&](glm::vec2 p, float from, float to, bool hill) {
                const int x = V(p.x), z = V(p.y);
                for (int y = V(from), stop = V(to); y >= stop; --y)
                    if (solid({x, y, z})) {
                        if (!land({x, y, z})) return -1.0e30f;
                        const int o = own({x, y, z});
                        // Its bank past its outline is the hill's (castle-siege.md "The castle on its hill" 8).
                        if (hill && o >= 0 && (plan.records[size_t(o)].trim & FortTrim_Ward) != 0 && plan.records[size_t(o)].shape == FortShape::Crag &&
                            fortplan::OutlineDistance(plan.records[size_t(o)], p) <= 0.0f)
                            return -1.0e30f;
                        return (float(y) + 1.0f) * vs;
                    }
                return -1.0e30f;
            };
            for (size_t i = 0; i < n; ++i) {
                const FortRecord& r = plan.records[i];
                // The outer walls and the blocks; an inner wall's outside is another ward, laid out by the plan.
                const bool wall = r.shape == FortShape::Wall && (r.part == FortPart::Curtain || r.part == FortPart::Barbican);
                const bool block = r.shape == FortShape::Block && (r.part == FortPart::Towers || r.part == FortPart::GateTowers || r.part == FortPart::Keep);
                if (!wall && !block) continue;
                uint32_t columns = 0;
                float worst = 0.0f;
                Box3 at;
                const auto probe = [&](glm::vec2 p, float foot, float from) {
                    const float top = landTop(p, from, foot + 2.0f, true);
                    if (top < -1.0e29f || top <= foot + 2.0f) return;
                    ++columns;
                    worst = std::max(worst, top - foot);
                    at.Add({V(p.x), V(top) - 1, V(p.y)});
                };
                if (wall) {
                    const float len = glm::length(r.b - r.a);
                    if (len < 0.5f) continue;
                    const glm::vec2 d = (r.b - r.a) / len;
                    const glm::vec2 o = r.out.x != 0.0f || r.out.y != 0.0f ? r.out : glm::vec2(d.y, -d.x);
                    const float walk = std::max(r.lo, r.hi);
                    // 3 m from each end a tower or the rock the run meets (the curtain runs into the Anvil) stands beside it.
                    for (float t = 3.0f; t <= len - 3.0f; t += 0.5f) {
                        if (t >= r.gapLo && t <= r.gapHi) continue;
                        const glm::vec2 q = r.a + d * t;
                        // The foot: the land on the wall's inner side (its ward's floor).
                        const float foot = landTop(q - o * (r.half + 1.5f), walk, walk - 40.0f, false);
                        if (foot < -1.0e29f) continue;
                        for (const float s : {1.5f, 2.25f, 3.0f}) probe(q + o * (r.half + s), foot, walk + 6.0f);
                    }
                } else {
                    // The keep is square: a square ring round it; a tower's front is round: a ring of radius half + s.
                    const glm::vec2 ax = r.b, side(-ax.y, ax.x);
                    for (const float s : {1.5f, 2.25f, 3.0f}) {
                        const float e = r.half + s;
                        if (r.block == FortBlock::Keep) {
                            for (float t = -e; t < e; t += 0.5f)
                                for (const glm::vec2 p : {ax * e + side * t, -ax * e + side * t, side * e + ax * t, -side * e + ax * t})
                                    probe(r.a + p, r.lo, r.hi);
                        } else {
                            const int count = int(std::ceil(6.2831853f * e / 0.5f));
                            for (int k = 0; k < count; ++k) {
                                const float angle = 6.2831853f * float(k) / float(count);
                                probe(r.a + (ax * std::cos(angle) + side * std::sin(angle)) * e, r.lo, r.hi);
                            }
                        }
                    }
                }
                if (columns)
                    add(BenchCheck::Buried, "face banked", (glm::vec3(at.min + at.max) + 1.0f) * 0.5f * vs, columns, worst, int(i), -1);
            }
        }

        // Hill cut sheer (castle-siege.md "The castle on its hill" 8): in a castle (a plan with a ward's terrace), a point off
        // every ward's terrace (within half a voxel of one is its face, a retaining wall), and not on a record's level part
        // over ground another record shaped (a face the plan lays out), whose neighbour 0.5 m away lies on
        // ground the plan shaped more than a bank of 2 in 1 (and a voxel) lower. The hill there falls in a sheer cut: a box
        // dug into the land, not a bank.
        {
            std::vector<const FortRecord*> terrain;
            bool castle = false;
            glm::ivec2 lo(INT32_MAX), hi(INT32_MIN);
            for (const FortRecord& r : plan.records) {
                if (r.shape != FortShape::Crag && r.shape != FortShape::Road) continue;
                terrain.push_back(&r);
                castle = castle || (r.shape == FortShape::Crag && (r.trim & FortTrim_Ward) != 0);
                lo = glm::min(lo, glm::ivec2(r.min.x, r.min.z));
                hi = glm::max(hi, glm::ivec2(r.max.x, r.max.z));
            }
            lo = glm::max(lo, field.columnMin);
            hi = glm::min(hi, field.columnMin + field.columnSize);
            if (castle && lo.x < hi.x && lo.y < hi.y) {
                const int stride = std::max(1, int(std::lround(0.5f * inv)));
                const float step = float(stride) * vs;
                const int nx = (hi.x - lo.x) / stride, nz = (hi.y - lo.y) / stride;
                std::vector<float> designed(size_t(std::max(nx, 0)) * size_t(std::max(nz, 0))), natural(designed.size());
                std::vector<uint8_t> level(designed.size()), ward(designed.size()), flank(designed.size());   // flank: a rock built up there (its ledges)
                std::vector<int> rec(designed.size(), -1), by(designed.size(), -1);   // whose level part; who shaped it last
                for (int z = 0; z < nz; ++z)
                    for (int x = 0; x < nx; ++x) {
                        const int vx = lo.x + x * stride, vz = lo.y + z * stride;
                        const glm::vec2 p((float(vx) + 0.5f) * vs, (float(vz) + 0.5f) * vs);
                        const size_t i = size_t(z) * size_t(nx) + size_t(x);
                        natural[i] = field.Ground(vx, vz) * vs;
                        float g = natural[i];
                        // On a level part, or on its sheer face's rim: the last such record owns the point; on any ward's
                        // it is that ward's face (a retaining wall).
                        for (const FortRecord* r : terrain) {
                            float d = 0.0f, top = 0.0f;
                            const float before = g;
                            g = fortplan::TerrainSurface(*r, p, g, d, top);
                            if (std::abs(g - before) > 1.0e-4f) {
                                by[i] = int(r - plan.records.data());
                                flank[i] = !r->runs.empty() && d > 0.0f && g > before ? 1 : 0;
                            }
                            if (d <= 0.5f * vs) {
                                level[i] = 1;
                                ward[i] |= r->shape == FortShape::Crag && (r->trim & FortTrim_Ward) != 0 ? 1 : 0;
                                rec[i] = int(r - plan.records.data());
                            }
                        }
                        designed[i] = g;
                    }
                constexpr float kHeldCut = 6.5f;   // the most a wall holds: the hill outside stays under half of its height
                const auto underWall = [&](glm::vec2 p) {
                    for (const FortRecord& r : plan.records) {
                        if (r.shape != FortShape::Wall || (r.part != FortPart::Curtain && r.part != FortPart::KeepWall)) continue;
                        const glm::vec2 e = r.b - r.a;
                        const float t = std::clamp(glm::dot(p - r.a, e) / std::max(glm::dot(e, e), 1.0e-6f), 0.0f, 1.0f);
                        if (glm::length(p - r.a - e * t) <= r.half) return true;
                    }
                    return false;
                };
                uint32_t columns = 0;
                float worst = 0.0f;
                int worstRecord = -1;   // the record whose level part the worst cut drops to (or stands on)
                Box3 at;
                const auto pair = [&](size_t a, size_t b, int x, int z) {
                    if (designed[a] < designed[b]) std::swap(a, b);
                    const bool shaped = level[b] || std::abs(designed[b] - natural[b]) > 0.25f;
                    const float drop = designed[a] - designed[b];
                    // A step from one record's level part down to ground another record shaped is a face the plan lays
                    // out (the ditch's counterscarp under the bridge's apron), as a ward's retaining wall.
                    const bool faces = level[a] && by[b] >= 0 && by[b] != rec[a];
                    if (ward[a] || flank[a] || faces || !shaped || drop <= 2.0f * step + vs) return;
                    // A castle's outer wall on the step holds the hill: the wall is the retaining wall.
                    if (drop <= kHeldCut && underWall(glm::vec2(float(lo.x + x * stride), float(lo.y + z * stride)) * vs)) return;
                    ++columns;
                    if (drop > worst) worstRecord = rec[b] >= 0 ? rec[b] : rec[a];
                    worst = std::max(worst, drop);
                    at.Add({lo.x + x * stride, V(designed[a]) - 1, lo.y + z * stride});
                };
                for (int z = 0; z < nz; ++z)
                    for (int x = 0; x < nx; ++x) {
                        const size_t i = size_t(z) * size_t(nx) + size_t(x);
                        if (x + 1 < nx) pair(i, i + 1, x, z);
                        if (z + 1 < nz) pair(i, i + size_t(nx), x, z);
                    }
                if (columns) add(BenchCheck::Buried, "hill cut sheer", (glm::vec3(at.min + at.max) + 1.0f) * 0.5f * vs, columns, worst, worstRecord, -1);
            }
        }

        // 4. Unsupported: a beam's or a thin slab's end with nothing under, over, beside or beyond it but itself; a roof whose
        // sides rest on nothing.
        for (size_t i = 0; i < n; ++i) {
            const FortRecord& r = plan.records[i];
            // A beam the plan means to hang free of its ends (a collapse set piece) is not asked for support.
            if (owned[i].Empty() || (r.trim & FortTrim_Free) != 0) continue;
            glm::vec2 a, d;
            float len = 0.0f;
            if (r.shape == FortShape::Beam && solidRecord(i)) {
                len = glm::length(r.b - r.a);
                a = r.a;
                d = (r.b - r.a) / std::max(len, kEps);
            } else if (r.shape == FortShape::Box && solidRecord(i) && r.hi - r.lo <= 0.5f + kEps && std::max(r.b.x - r.a.x, r.b.y - r.a.y) >= 1.0f) {
                const bool alongX = r.b.x - r.a.x >= r.b.y - r.a.y;
                a = alongX ? glm::vec2(r.a.x, 0.5f * (r.a.y + r.b.y)) : glm::vec2(0.5f * (r.a.x + r.b.x), r.a.y);
                d = alongX ? glm::vec2(1.0f, 0.0f) : glm::vec2(0.0f, 1.0f);
                len = alongX ? r.b.x - r.a.x : r.b.y - r.a.y;
            } else {
                continue;
            }
            if (len < 1.0f) continue;
            const Box3& b = owned[i];
            for (int e = 0; e < 2; ++e) {
                bool held = false;
                Box3 end;
                for (int y = b.min.y; y <= b.max.y && !held; ++y)
                    for (int z = b.min.z; z <= b.max.z && !held; ++z)
                        for (int x = b.min.x; x <= b.max.x && !held; ++x) {
                            const glm::ivec3 v(x, y, z);
                            if (own(v) != int(i)) continue;
                            const float t = Dot(glm::vec2(centre(v).x, centre(v).z) - a, d);
                            if (e == 0 ? t > 0.25f : t < len - 0.25f) continue;
                            end.Add(v);
                            const glm::ivec3 out(int(std::lround(d.x)) * (e == 0 ? -1 : 1), 0, int(std::lround(d.y)) * (e == 0 ? -1 : 1));
                            for (const glm::ivec3 nb : {v + glm::ivec3(0, -1, 0), v + glm::ivec3(0, 1, 0), v + glm::ivec3(1, 0, 0), v + glm::ivec3(-1, 0, 0),
                                                        v + glm::ivec3(0, 0, 1), v + glm::ivec3(0, 0, -1), v + out})
                                if (own(nb) != int(i) && solid(nb)) held = true;
                        }
                if (!held && !end.Empty())
                    add(BenchCheck::Unsupported, r.shape == FortShape::Beam ? "beam end" : "slab end", (glm::vec3(end.min + end.max) + 1.0f) * 0.5f * vs, end.count,
                        0.0f, int(i), -1);
            }
        }
        for (size_t i = 0; i < n; ++i) {
            const FortRecord& r = plan.records[i];
            if (r.shape != FortShape::Roof || owned[i].Empty()) continue;
            const glm::vec2 o = r.b, side(-o.y, o.x);
            const float alongHalf = r.roof == FortRoof::Gable ? r.length : r.half, acrossHalf = r.half;
            // Each side: roof voxels within 1 m in from its eave line, one of them over something solid of another record.
            const Box3& b = owned[i];
            std::array<bool, 4> held{};
            std::array<Box3, 4> band;
            for (int y = b.min.y; y <= std::min(b.max.y, b.min.y + 8); ++y)
                for (int z = b.min.z; z <= b.max.z; ++z)
                    for (int x = b.min.x; x <= b.max.x; ++x) {
                        const glm::ivec3 v(x, y, z);
                        if (own(v) != int(i)) continue;
                        const glm::vec2 q = glm::vec2(centre(v).x, centre(v).z) - r.a;
                        const float u = Dot(q, o), w = Dot(q, side);
                        const float in[4] = {alongHalf - u, alongHalf + u, acrossHalf - w, acrossHalf + w};
                        for (int s = 0; s < 4; ++s) {
                            if (in[s] > 1.25f) continue;
                            band[size_t(s)].Add(v);
                            for (int k = 1; k <= 2 && !held[size_t(s)]; ++k) {
                                const glm::ivec3 nb = v - glm::ivec3(0, k, 0);
                                if (own(nb) != int(i) && solid(nb)) held[size_t(s)] = true;
                            }
                        }
                    }
            for (int s = 0; s < 4; ++s)
                if (!held[size_t(s)] && !band[size_t(s)].Empty())
                    add(BenchCheck::Unsupported, "roof side", (glm::vec3(band[size_t(s)].min + band[size_t(s)].max) + 1.0f) * 0.5f * vs, band[size_t(s)].count, 0.0f,
                        int(i), -1);
        }

        // 5. Steps. The floor a player stands on at a column near `row`: the first air row over solid ground, looking down
        // from `row` + the step height; INT32_MIN when none within 3 m under it, INT32_MAX when solid all the way up.
        const int stepVoxels = int(std::floor(options.stepHeight * inv + kEps));
        const auto standRow = [&](int x, int z, int row) {
            const int top = row + stepVoxels + 1;
            if (solid({x, top, z})) return INT32_MAX;
            for (int y = top - 1; y >= row - int(std::ceil(3.0f * inv)); --y)
                if (solid({x, y, z})) return y + 1;
            return INT32_MIN;
        };
        for (const FortOpening& o : plan.openings) {
            const glm::vec2 nrm(o.across.y, -o.across.x);
            const int sill = rowOf(o.sill);
            for (const float s : {-1.0f, 1.0f}) {
                // The best foothold over 3 columns across the opening, in the column next to its face and 0.5 m out (a ramp that
                // starts at the face is climbed voxel by voxel).
                int best = INT32_MIN, walled = 0, wall = -1;
                glm::vec2 at(0.0f);
                for (int k = 0; k < 6; ++k) {
                    const float f = -0.5f + 0.5f * float(k % 3), out = k < 3 ? 1.5f * vs : 0.5f;
                    const glm::vec2 p = o.at + o.across * (f * o.half) + nrm * (s * (o.depth + out));
                    const int stand = standRow(V(p.x), V(p.y), sill);
                    if (stand == INT32_MAX) {
                        ++walled;
                        wall = own({V(p.x), sill + stepVoxels + 1, V(p.y)});
                        continue;
                    }
                    if (best == INT32_MIN || std::abs(stand - sill) < std::abs(best - sill)) {
                        best = stand;
                        at = p;
                    }
                }
                const glm::vec2 p = o.at + nrm * (s * (o.depth + 0.5f));
                if (walled == 6) {
                    // Solid over a step's height all across, next to the face and half a metre out: the opening faces a wall or a
                    // bank.
                    add(BenchCheck::Buried, "opening faces solid", glm::vec3(p.x, o.sill, p.y), 6, 0.5f, o.record, wall);
                } else if (best == INT32_MIN) {
                    add(BenchCheck::Step, "drop before opening", glm::vec3(p.x, o.sill, p.y), 1, 3.0f, o.record, -1);
                } else if (sill - best > stepVoxels) {
                    add(BenchCheck::Step, "sill over floor", glm::vec3(at.x, o.sill, at.y), uint32_t(sill - best), float(sill - best) * vs, o.record, -1);
                }
            }
        }
        // Spiral stairs (Spiral records, the blocks' shafts): following the circle 0.6 m round the newel, the step tops of
        // neighbouring columns rise at most a step.
        {
            struct Stair {
                glm::vec2 at;
                float lo, hi;
                int record;
            };
            std::vector<Stair> stairs;
            for (size_t i = 0; i < n; ++i) {
                const FortRecord& r = plan.records[i];
                const FortStair s = FortStairOf(r);
                if (s.radius <= 0.0f) continue;
                stairs.push_back({s.centre, s.foot, r.shape == FortShape::Block ? s.top - 0.5f : s.top, int(i)});
            }
            for (const Stair& st : stairs) {
                constexpr int kSamples = 48;
                std::vector<std::vector<int>> tops(kSamples);
                std::vector<glm::ivec2> cols(kSamples);
                for (int k = 0; k < kSamples; ++k) {
                    const float angle = 6.2831853f * float(k) / float(kSamples);
                    const glm::vec2 p = st.at + 0.6f * glm::vec2(std::cos(angle), std::sin(angle));
                    cols[size_t(k)] = glm::ivec2(V(p.x), V(p.y));
                    for (int y = rowOf(st.lo); y < rowOf(st.hi); ++y)
                        if (solid({cols[size_t(k)].x, y - 1, cols[size_t(k)].y}) && !solid({cols[size_t(k)].x, y, cols[size_t(k)].y})) tops[size_t(k)].push_back(y);
                }
                // The largest rise met climbing round in each direction; the stair climbs one way.
                int bestRise = INT32_MAX;
                glm::ivec3 worstAt(0);
                for (const int dir : {1, -1}) {
                    int rise = 0;
                    glm::ivec3 at(0);
                    for (int k = 0; k < kSamples; ++k) {
                        const int j = (k + dir + kSamples) % kSamples;
                        if (cols[size_t(k)] == cols[size_t(j)]) continue;
                        for (const int t : tops[size_t(k)]) {
                            int next = INT32_MAX;
                            for (const int u : tops[size_t(j)])
                                if (u >= t) next = std::min(next, u);
                            if (next == INT32_MAX || next - t > int(std::ceil(1.0f * inv))) continue;   // the stair's top
                            if (next - t > rise) {
                                rise = next - t;
                                at = glm::ivec3(cols[size_t(j)].x, next, cols[size_t(j)].y);
                            }
                        }
                    }
                    if (rise < bestRise) {
                        bestRise = rise;
                        worstAt = at;
                    }
                }
                if (bestRise != INT32_MAX && bestRise > stepVoxels)
                    add(BenchCheck::Step, "stair rise", centre(worstAt), uint32_t(bestRise), float(bestRise) * vs, st.record, -1);
            }
        }
        // Wall walks where two runs meet: the walk's top on each run's centre line beside the joint.
        const auto walkTop = [&](int i, glm::vec2 p, float walk) {
            const int x = V(p.x), z = V(p.y);
            for (int y = V(walk + 1.0f); y >= V(walk - 3.0f); --y)
                if (own({x, y, z}) == i && solid({x, y, z})) return y + 1;
            return INT32_MIN;
        };
        for (size_t i = 0; i < n; ++i) {
            const FortRecord& r = plan.records[i];
            if (r.shape != FortShape::Wall) continue;
            for (size_t j = 0; j < n; ++j) {
                const FortRecord& s = plan.records[j];
                if (j == i || s.shape != FortShape::Wall || glm::length(r.b - s.a) >= kEps) continue;
                const float lr = glm::length(r.b - r.a), ls = glm::length(s.b - s.a);
                if (lr < 1.0f || ls < 1.0f) continue;
                const glm::vec2 pr = r.b - (r.b - r.a) / lr * 0.4f, ps = s.a + (s.b - s.a) / ls * 0.4f;
                if ((r.gapHi >= r.gapLo && lr - 0.4f >= r.gapLo && lr - 0.4f <= r.gapHi) || (s.gapHi >= s.gapLo && 0.4f >= s.gapLo && 0.4f <= s.gapHi)) continue;
                const int a = walkTop(int(i), pr, FortWalk(r, lr - 0.4f)), b = walkTop(int(j), ps, FortWalk(s, 0.4f));
                if (a == INT32_MIN || b == INT32_MIN || a == b) continue;
                const glm::vec3 at(r.b.x, float(std::max(a, b)) * vs, r.b.y);
                if (std::abs(a - b) > stepVoxels) add(BenchCheck::Step, "walk joint", at, uint32_t(std::abs(a - b)), float(std::abs(a - b)) * vs, int(i), int(j));
                else add(BenchCheck::Misaligned, "walk joint", at, uint32_t(std::abs(a - b)), float(std::abs(a - b)) * vs, int(i), int(j));
            }
        }

        // 6. Misaligned.
        // Twins: two boxes of one size, one height range and one line along x or z (two posts, two jambs, the two faces
        // of a wall) must have the same size in voxels. Segments of a run (boxes of one line and height range that butt
        // end to end, as a ruined wall's pieces) are left out: their lengths may differ by a voxel without a visible seam.
        std::vector<uint8_t> segment(n, 0);   // bit 0: in a run along z, bit 1: along x
        for (size_t i = 0; i < n; ++i) {
            const FortRecord& r = plan.records[i];
            if (r.shape != FortShape::Box) continue;
            for (size_t j = 0; j < n; ++j) {
                const FortRecord& s = plan.records[j];
                if (j == i || s.shape != FortShape::Box || std::abs(r.lo - s.lo) > kEps || std::abs(r.hi - s.hi) > kEps) continue;
                if (std::abs(r.a.x - s.a.x) < kEps && std::abs(r.b.x - s.b.x) < kEps && (std::abs(r.b.y - s.a.y) < kEps || std::abs(r.a.y - s.b.y) < kEps))
                    segment[i] |= 1;
                if (std::abs(r.a.y - s.a.y) < kEps && std::abs(r.b.y - s.b.y) < kEps && (std::abs(r.b.x - s.a.x) < kEps || std::abs(r.a.x - s.b.x) < kEps))
                    segment[i] |= 2;
            }
        }
        for (size_t i = 0; i < n; ++i) {
            const FortRecord& r = plan.records[i];
            if (r.shape != FortShape::Box) continue;
            for (size_t j = i + 1; j < n; ++j) {
                const FortRecord& s = plan.records[j];
                if (s.shape != FortShape::Box || (r.id == 0) != (s.id == 0)) continue;
                if (std::abs(r.lo - s.lo) > kEps || std::abs(r.hi - s.hi) > kEps) continue;
                if (std::abs((r.b.x - r.a.x) - (s.b.x - s.a.x)) > kEps || std::abs((r.b.y - r.a.y) - (s.b.y - s.a.y)) > kEps) continue;
                const bool lineX = std::abs(r.a.x - s.a.x) < kEps, lineZ = std::abs(r.a.y - s.a.y) < kEps;
                if (!lineX && !lineZ) continue;
                if ((lineX && ((segment[i] | segment[j]) & 1)) || (lineZ && ((segment[i] | segment[j]) & 2))) continue;
                const glm::ivec3 sr = r.max - r.min, ss = s.max - s.min;
                if (sr == ss) continue;
                const int diff = std::max(std::abs(sr.x - ss.x), std::abs(sr.z - ss.z));
                if (diff == 0) continue;
                add(BenchCheck::Misaligned, "twins differ", (glm::vec3(s.min + s.max)) * 0.5f * vs, uint32_t(diff), float(diff) * vs, int(i), int(j));
            }
        }
        // Flush faces: records meant to meet whose nominal faces lie in one plane must end on one voxel plane. A record has
        // many neighbours over few row ranges, and a stamp costs far more than a look-up.
        std::map<std::array<int, 3>, Box3> stamped;
        const auto writtenOnce = [&](int i, int y0, int y1) {
            const auto [it, fresh] = stamped.try_emplace({i, y0, y1});
            if (fresh) it->second = writtenIn(i, y0, y1);
            return it->second;
        };
        for (size_t i = 0; i < n; ++i) {
            if (!hasNominal[i] || !solidRecord(i)) continue;
            for (size_t j = i + 1; j < n; ++j) {
                if (!hasNominal[j] || !solidRecord(j)) continue;
                bool meet = true;
                for (int k = 0; k < 3 && meet; ++k) meet = std::max(nlo[j][k] - nhi[i][k], nlo[i][k] - nhi[j][k]) <= kEps;
                if (!meet) continue;
                const float yl = std::max(nlo[i].y, nlo[j].y), yh = std::min(nhi[i].y, nhi[j].y);
                const int y0 = yh > yl + kEps ? rowOf(yl) : INT32_MIN, y1 = yh > yl + kEps ? rowOf(yh) : INT32_MAX;
                for (const int k : {0, 2}) {
                    const int other = 2 - k;
                    if (std::min(nhi[i][other], nhi[j][other]) - std::max(nlo[i][other], nlo[j][other]) <= kEps) continue;
                    for (int side = 0; side < 2; ++side) {
                        const float fi = side == 0 ? nlo[i][k] : nhi[i][k], fj = side == 0 ? nlo[j][k] : nhi[j][k];
                        if (std::abs(fi - fj) > kEps) continue;
                        const Box3 bi = writtenOnce(int(i), y0, y1);
                        const Box3 bj = writtenOnce(int(j), y0, y1);
                        if (bi.Empty() || bj.Empty()) continue;
                        const int vi = side == 0 ? bi.min[k] : bi.max[k], vj = side == 0 ? bj.min[k] : bj.max[k];
                        if (vi == vj) continue;
                        glm::vec3 at = (glm::vec3(bj.min + bj.max) + 1.0f) * 0.5f * vs;
                        at[k] = fi;
                        add(BenchCheck::Misaligned, "faces not flush", at, uint32_t(std::abs(vi - vj)), float(std::abs(vi - vj)) * vs, int(i), int(j));
                    }
                }
            }
        }
        // Jambs: an axis-aligned opening's air, on its middle row and halfway through, reaches as far either side of its
        // middle line.
        for (const FortOpening& o : plan.openings) {
            if (!AxisAligned(o.across)) continue;
            const int ax = std::abs(o.across.x) > 0.5f ? 0 : 2;
            const float sign = ax == 0 ? o.across.x : o.across.y;
            const int y = rowOf(o.sill + std::min(1.0f, 0.5f * (o.head - o.sill)));
            const glm::ivec3 mid(V(o.at.x), y, V(o.at.y));
            if (solid(mid)) continue;
            const int limit = int(std::ceil((o.half + 1.0f) * inv));
            int lo = 0, hi = 0;
            glm::ivec3 step(0);
            step[ax] = 1;
            while (lo < limit && !solid(mid - step * (lo + 1))) ++lo;
            while (hi < limit && !solid(mid + step * (hi + 1))) ++hi;
            if (lo >= limit || hi >= limit) continue;
            // Along the opening's own axis (across), from its middle: the air's two edges.
            const float c = ax == 0 ? o.at.x : o.at.y;
            const float e0 = float(mid[ax] - lo) * vs - c, e1 = float(mid[ax] + hi + 1) * vs - c;
            const float left = sign > 0.0f ? -e0 : e1, right = sign > 0.0f ? e1 : -e0;
            const float off = std::abs(left - right);
            if (off >= vs - kEps) add(BenchCheck::Misaligned, "jambs", glm::vec3(o.at.x, float(y) * vs, o.at.y), uint32_t(std::lround(off * inv)), off, o.record, -1);
        }
        // Roof centring: over an axis-aligned roof, what carries its eaves (the records' voxels in the 2 m under them: a
        // parapet with its merlons, a ring beam) is centred under it.
        for (size_t i = 0; i < n; ++i) {
            const FortRecord& r = plan.records[i];
            if (r.shape != FortShape::Roof || owned[i].Empty() || !AxisAligned(r.b)) continue;
            const Box3& b = owned[i];
            const int eave = b.min.y;
            // Over a block that shares its middle, only that block carries it (a neighbour's top in the band is no carrier).
            int block = -1;
            for (size_t j = 0; j < n; ++j)
                if (plan.records[j].shape == FortShape::Block && glm::length(plan.records[j].a - r.a) < kEps) block = int(j);
            Box3 carry;
            for (int y = eave - int(std::ceil(2.0f * inv)); y < eave; ++y)
                for (int z = b.min.z; z <= b.max.z; ++z)
                    for (int x = b.min.x; x <= b.max.x; ++x) {
                        const int o = own({x, y, z});
                        if (solid({x, y, z}) && o >= 0 && o != int(i) && (block < 0 || o == block)) carry.Add({x, y, z});
                    }
            if (carry.Empty()) continue;
            for (const int k : {0, 2}) {
                const int before = carry.min[k] - b.min[k], after = b.max[k] - carry.max[k];
                if (before == after) continue;
                glm::vec3 at = (glm::vec3(b.min + b.max) + 1.0f) * 0.5f * vs;
                at.y = float(eave) * vs;
                add(BenchCheck::Misaligned, "eaves off centre", at, uint32_t(std::abs(before - after)), float(std::abs(before - after)) * vs, int(i), -1);
            }
        }

        // 7. Reach: a walk from the plan's walkFrom over standing places (solid under, walkHead of air over), between
        // neighbouring columns at most walkStep up or down with the head room over the higher of the two, must come within
        // 0.75 m and a step of every walk target (a room's floor). The same walk runs the siege checks (castle-siege.md
        // "Static checks first (the structure bench)"): from the camp with the plan's `closed` boxes solid it must reach no ward (sealed); from
        // each route's start with its breaches air and its build steps solid it must reach the route's goal (route); from
        // walkFrom each defence point must lie within 7 m/s x its seconds x 1.2 of walk (interior).
        if (!plan.walkTargets.empty() || !plan.wards.empty() || !plan.routes.empty() || !plan.defences.empty()) {
            const int head = int(std::ceil(options.walkHead * inv - kEps));
            int climb = int(std::floor(options.walkStep * inv + kEps));
            const glm::ivec3 lo(field.chunkMin.x * kChunkSize, field.chunkMin.y * kChunkSize + 1, field.chunkMin.z * kChunkSize);
            const glm::ivec3 hi(field.chunkMax.x * kChunkSize, field.chunkMax.y * kChunkSize - head, field.chunkMax.z * kChunkSize);
            // One byte a voxel, a chunk's page made when a walk first asks for it: a walk sees the surfaces, a few percent of
            // the field.
            std::vector<std::unique_ptr<uint8_t[]>> pages(total);
            const auto seen = [&](const glm::ivec3& v) -> uint8_t& {
                std::unique_ptr<uint8_t[]>& page = pages[size_t(field.ChunkIndex(v >> 5))];
                if (!page) page = std::make_unique<uint8_t[]>(size_t(kChunkVolume));
                return page[Chunk::VoxelIndex(v.x & 31, v.y & 31, v.z & 31)];
            };
            const auto inside = [&](const glm::ivec3& v) {
                return v.x >= lo.x && v.y >= lo.y && v.z >= lo.z && v.x < hi.x && v.y < hi.y && v.z < hi.z;
            };
            struct VoxelBox {
                glm::ivec3 min, max;
            };
            std::vector<VoxelBox> air, fill;
            const auto voxels = [&](const std::vector<FortBox>& boxes, std::vector<VoxelBox>& out) {
                out.clear();
                for (const FortBox& b : boxes)
                    out.push_back({glm::ivec3(glm::floor(b.min * inv + 0.5f)), glm::ivec3(glm::floor(b.max * inv + 0.5f))});
            };
            const auto in = [](const std::vector<VoxelBox>& boxes, const glm::ivec3& v) {
                for (const VoxelBox& b : boxes)
                    if (glm::all(glm::greaterThanEqual(v, b.min)) && glm::all(glm::lessThan(v, b.max))) return true;
                return false;
            };
            const auto blocked = [&](const glm::ivec3& v) { return in(fill, v) || (!in(air, v) && solid(v)); };
            const auto clear = [&](int x, int y0, int y1, int z) {
                for (int y = y0; y <= y1; ++y)
                    if (blocked({x, y, z})) return false;
                return true;
            };
            const auto rawStand = [&](const glm::ivec3& v) { return blocked({v.x, v.y - 1, v.z}) && clear(v.x, v.y, v.y + head - 1, v.z); };
            // A column next to an override box is judged afresh; every other place's answer is kept in the top 2 bits of `seen`
            // (1 stands, 2 does not): a walk asks for each one from 4 sides and at every step height.
            const auto affected = [&](const glm::ivec3& v) {
                for (const std::vector<VoxelBox>* boxes : {&air, &fill})
                    for (const VoxelBox& b : *boxes)
                        if (v.x >= b.min.x - 1 && v.x <= b.max.x && v.z >= b.min.z - 1 && v.z <= b.max.z) return true;
                return false;
            };
            const auto stand = [&](const glm::ivec3& v) {
                if (!inside(v)) return false;
                if ((!air.empty() || !fill.empty()) && affected(v)) return rawStand(v);
                uint8_t& c = seen(v);
                if ((c >> 6) != 0) return (c >> 6) == 1;
                const bool s = rawStand(v);
                c = uint8_t((c & 63) | (s ? 0x40 : 0x80));
                return s;
            };
            // The walk: every standing place it reaches with its steps from the start (empty when no start stands).
            std::vector<std::pair<glm::ivec3, int32_t>> queue;
            uint8_t generation = 0;   // (seen(v) & 63) == generation: reached by this walk (no clearing between walks)
            const int near = int(std::ceil(0.75f * inv));
            const auto nearTo = [&](const glm::ivec3& v, glm::vec3 t) {
                return std::abs(v.x - V(t.x)) <= near && std::abs(v.z - V(t.z)) <= near && std::abs(v.y - V(t.y + 0.5f * vs)) <= climb;
            };
            // The walk from `from`; with a goal it stops once a place near the goal is reached. With `more` it goes on from the
            // last walk's places: `queue` keeps them and grows by what `from` reaches beyond them (one flood for many starts).
            const auto walk = [&](glm::vec3 from, const glm::vec3* goal, bool more = false) {
                if (!more || generation == 0) {
                    if (++generation == 64) {
                        for (const std::unique_ptr<uint8_t[]>& page : pages)
                            if (page)
                                for (int i = 0; i < kChunkVolume; ++i) page[size_t(i)] = uint8_t(page[size_t(i)] & 0xC0);
                        generation = 1;
                    }
                    queue.clear();
                }
                const size_t first = queue.size();
                const int x = V(from.x), z = V(from.z), y0 = V(from.y), reach = int(std::ceil(1.0f * inv));
                for (int d = 0; d <= reach && queue.size() == first; ++d)
                    for (const int y : {y0 - d, y0 + d}) {
                        if (queue.size() != first || !stand({x, y, z})) continue;
                        // A start the last walks reached already adds nothing.
                        if ((seen({x, y, z}) & 63) == generation) return;
                        queue.push_back({{x, y, z}, 0});
                    }
                for (size_t q = first; q < queue.size(); ++q) seen(queue[q].first) = uint8_t((seen(queue[q].first) & 0xC0) | generation);
                // Within the head room over one standing place there is no other: then a column has one place at most in
                // reach, and the search starts at the same height.
                const bool single = 2 * climb <= head;
                static constexpr int kDx[4] = {1, -1, 0, 0}, kDz[4] = {0, 0, 1, -1};
                for (size_t q = first; q < queue.size(); ++q) {
                    const glm::ivec3 v = queue[q].first;
                    const int32_t steps = queue[q].second;
                    for (int k = 0; k < 4; ++k)
                        for (int i = 0; i <= 2 * climb; ++i) {
                            const int dy = !single ? i - climb : (i & 1) != 0 ? (i + 1) / 2 : -i / 2;
                            const glm::ivec3 w(v.x + kDx[k], v.y + dy, v.z + kDz[k]);
                            if (!inside(w)) continue;
                            uint8_t& at = seen(w);
                            if ((at & 63) != generation && !stand(w)) continue;
                            if (single) i = 2 * climb;   // the column's one place: nothing left to look for
                            if ((at & 63) == generation) continue;
                            const int top = std::max(v.y, w.y) + head - 1;
                            if (!clear(v.x, v.y + head, top, v.z) || !clear(w.x, w.y + head, top, w.z)) continue;   // both stand
                            at = uint8_t((at & 0xC0) | generation);
                            queue.push_back({w, steps + 1});
                            if (goal && nearTo(w, *goal)) return;
                        }
                }
            };
            // The fewest steps to within 0.75 m and a step of `t`, or -1.
            const auto steps = [&](glm::vec3 t) {
                const int tx = V(t.x), tz = V(t.z), ty = V(t.y + 0.5f * vs);
                int32_t best = -1;
                for (const auto& [v, s] : queue)
                    if (std::abs(v.x - tx) <= near && std::abs(v.z - tz) <= near && std::abs(v.y - ty) <= climb && (best < 0 || s < best)) best = s;
                return best;
            };
            if (!plan.walkTargets.empty() || !plan.defences.empty()) {
                walk(plan.walkFrom, nullptr);
                const bool started = !queue.empty();
                for (const glm::vec3& t : plan.walkTargets)
                    if (steps(t) < 0) add(BenchCheck::Reach, started ? "room" : "no start", t, 1, 0.0f, -1, -1);
                for (const FortDefence& d : plan.defences) {
                    const int32_t s = steps(d.at);
                    const float metres = float(s) * vs;
                    if (s >= 0) out.walks.push_back({d.name, metres});
                    if (s < 0 || metres > 7.0f * d.seconds * 1.2f) add(BenchCheck::Interior, d.name, d.at, 1, s < 0 ? -1.0f : metres, -1, -1);
                }
            }
            if (!plan.wards.empty()) {
                voxels(plan.closed, fill);
                // From the camp, then from the highest standing place over each outside point.
                std::vector<std::pair<glm::vec3, const char*>> starts = {{plan.camp, "ward reached"}};
                for (const glm::vec3& o : plan.outside) {
                    const int x = V(o.x), z = V(o.z);
                    for (int y = hi.y - 1; y >= lo.y; --y)
                        if (stand({x, y, z})) {
                            starts.push_back({glm::vec3(o.x, (float(y) + 0.5f) * vs, o.z), "ward reached from the land"});
                            break;
                        }
                }
                for (const glm::vec3& b : plan.below) starts.push_back({b, "ward reached from below"});
                // An attacker jumps: the sealed walks climb a jump's height between columns, not a step's.
                const int stepClimb = climb;
                climb = int(std::floor(options.jumpStep * inv + kEps));
                // One flood: each start goes on from the places the ones before it reached (a ward first reached once a start
                // is added is reached from that start's side).
                bool leaked = false, first = true;
                for (const auto& [from, what] : starts) {
                    if (leaked) break;
                    walk(from, nullptr, !first);
                    first = false;
                    for (const glm::vec3& wpt : plan.wards)
                        if (steps(wpt) >= 0) {
                            add(BenchCheck::Sealed, what, wpt, 1, 0.0f, -1, -1);
                            leaked = true;
                        }
                }
                climb = stepClimb;
                fill.clear();
            }
            for (const FortRoute& r : plan.routes) {
                voxels(r.open, air);
                voxels(r.build, fill);
                walk(r.from, &r.to);
                const int32_t s = steps(r.to);
                if (s >= 0) out.walks.push_back({r.name, float(s) * vs});
                else add(BenchCheck::Route, r.name, r.to, 1, 0.0f, -1, -1);
            }
            air.clear();
            fill.clear();
        }

        // 8. Footings (land.md "Foundations"): no air between a building's floor and the ground within 0.75 m inside its faces
        // (its walls and the floor's edge), and the floor no deeper than the cut allows under the ground of its footprint.
        for (const FortFooting& f : plan.footings) {
            BenchFooting m;
            m.min = f.min;
            m.max = f.max;
            m.floor = f.floor;
            const int x0 = rowOf(f.min.x), x1 = rowOf(f.max.x), z0 = rowOf(f.min.y), z1 = rowOf(f.max.y);   // columns whose centres lie in it
            const int band = int(std::ceil(0.75f * inv));
            const int fv = rowOf(f.floor);
            float lo = 1.0e30f, hi = -1.0e30f;
            int dug = 0;
            Box3 gapAt, dugAt;
            for (int z = z0; z < z1; ++z)
                for (int x = x0; x < x1; ++x) {
                    // The land's own ground (before the pad's cut and fill).
                    const float g = LandHeight(map, land, (float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                    lo = std::min(lo, g);
                    hi = std::max(hi, g);
                    if (g - f.floor > kBenchFootingCut) {
                        ++dug;
                        dugAt.Add({x, fv, z});
                    }
                    if (x >= x0 + band && x < x1 - band && z >= z0 + band && z < z1 - band) continue;
                    // From the row under the floor down to the generator's ground: every voxel solid.
                    const int stop = int(std::floor(std::min(g, field.Ground(x, z) * vs) * inv));
                    int air = 0;
                    for (int y = fv - 1; y >= stop; --y) air += solid({x, y, z}) ? 0 : 1;
                    if (air > 0) {
                        ++m.gapColumns;
                        m.gap = std::max(m.gap, float(air) * vs);
                        gapAt.Add({x, fv, z});
                    }
                }
            if (lo > hi) continue;
            m.relief = hi - lo;
            m.raised = std::max(0.0f, f.floor - lo);
            m.dugIn = std::max(0.0f, hi - f.floor);
            out.footings.push_back(m);
            if (m.gapColumns) add(BenchCheck::Footing, "floor over air", (glm::vec3(gapAt.min + gapAt.max) + 1.0f) * 0.5f * vs, m.gapColumns, m.gap, -1, -1);
            if (dug) add(BenchCheck::Footing, "dug in", (glm::vec3(dugAt.min + dugAt.max) + 1.0f) * 0.5f * vs, uint32_t(dug), m.dugIn, -1, -1);
        }

        // 9. Sight lines (puzzles.md "Readability" 5): from a shrine's door to each glyph at most kFortSightSolid metres of
        // solid, sampled every quarter voxel; the last half voxel (the glyph's own face) does not count.
        for (const FortSight& sight : plan.sights) {
            const glm::vec3 d = sight.to - sight.from;
            const float len = glm::length(d);
            const float step = 0.25f * vs;
            float solidMetres = 0.0f;
            for (float t = 0.5f * step; t < len - 0.5f * vs; t += step)
                if (solid(glm::ivec3(glm::floor((sight.from + d * (t / len)) * inv)))) solidMetres += step;
            if (solidMetres > kFortSightSolid) add(BenchCheck::Sight, sight.name, sight.to, uint32_t(std::ceil(solidMetres * inv)), solidMetres, -1, -1);
        }
        // 10. Cores (structures.md "The tally shrine"): every voxel whose centre lies in a core box is bedrock.
        for (const FortBox& c : plan.cores) {
            const glm::ivec3 a(rowOf(c.min.x), rowOf(c.min.y), rowOf(c.min.z)), b(rowOf(c.max.x), rowOf(c.max.y), rowOf(c.max.z));
            uint32_t other = 0;
            Box3 at;
            for (int z = a.z; z < b.z; ++z)
                for (int y = a.y; y < b.y; ++y)
                    for (int x = a.x; x < b.x; ++x)
                        if (get({x, y, z}) != land.materials.bedrock) {
                            ++other;
                            at.Add({x, y, z});
                        }
            if (other > 0) add(BenchCheck::Core, "not bedrock", (glm::vec3(at.min + at.max) + 1.0f) * 0.5f * vs, other, 0.0f, -1, -1);
        }

        for (const BenchDefect& d : out.defects) ++out.counts[size_t(d.check)];
        const auto end = std::chrono::steady_clock::now();
        out.checkSeconds = std::chrono::duration<double>(end - generated).count();
        out.seconds = std::chrono::duration<double>(end - start).count();
        return out;
    }

    std::string BenchSummary(const BenchResult& r) {
        if (!r.error.empty()) return std::format("Bench: {}: error: {}", r.name, r.error);
        std::string s = std::format("Bench: {}:", r.name);
        for (int c = 0; c < kBenchChecks; ++c) s += std::format("{} {} {}", c == 0 ? "" : ",", r.counts[size_t(c)], BenchCheckName(BenchCheck(c)));
        s += std::format(" ({:.2f} s)", r.seconds);
        return s;
    }

    std::string BenchDefectLine(const BenchResult& r, const BenchDefect& d) {
        const auto name = [&](int i) {
            if (i < 0 || size_t(i) >= r.plan.records.size()) return std::string("-");
            const FortRecord& rec = r.plan.records[size_t(i)];
            static constexpr const char* kShapes[] = {"box", "wall", "block", "trench", "vault", "tunnel", "spiral", "roof", "lean-to", "scaffold", "beam", "crag", "road", "carve", "cavern", "vein"};
            const char* shape = size_t(rec.shape) < std::size(kShapes) ? kShapes[size_t(rec.shape)] : "?";
            return r.structure.fort ? std::format("#{} {} ({})", i, shape, FortPartName(rec.part)) : std::format("#{} {}", i, shape);
        };
        std::string s = std::format("  {} {} at ({:.2f}, {:.2f}, {:.2f}) m: {} voxel(s)", BenchCheckName(d.check), d.what, d.at.x, d.at.y, d.at.z, d.voxels);
        if (d.size > 0.0f) s += std::format(", {:.3f} m", d.size);
        s += "; " + name(d.record);
        if (d.other >= 0) s += " and " + name(d.other);
        return s;
    }

    std::shared_ptr<IWorldGenerator> CreateBenchGenerator(std::shared_ptr<const BenchResult> result) {
        return std::make_shared<BenchGenerator>(std::move(result));
    }
}
