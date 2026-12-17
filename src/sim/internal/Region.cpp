module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;

namespace vortex::sim {

    namespace {
        bool SameBits(float a, float b) { return std::bit_cast<uint32_t>(a) == std::bit_cast<uint32_t>(b); }

        bool SameTerrain(const voxel::TerrainSettings& a, const voxel::TerrainSettings& b) {
            const voxel::WorldMaterials& x = a.materials;
            const voxel::WorldMaterials& y = b.materials;
            const bool ids = x.grass == y.grass && x.grassDry == y.grassDry && x.dirt == y.dirt && x.stone == y.stone &&
                             x.stoneDark == y.stoneDark && x.sand == y.sand && x.snow == y.snow && x.water == y.water && x.wood == y.wood &&
                             x.leaves == y.leaves && x.leavesAutumn == y.leavesAutumn && x.planks == y.planks && x.brick == y.brick &&
                             x.iron == y.iron && x.gold == y.gold && x.crystal == y.crystal && x.lava == y.lava && x.torch == y.torch &&
                             x.glass == y.glass && x.bedrock == y.bedrock;
            return ids && a.seed == b.seed && SameBits(a.voxelSize, b.voxelSize) && SameBits(a.seaLevel, b.seaLevel) &&
                   SameBits(a.baseHeight, b.baseHeight) && SameBits(a.continentHeight, b.continentHeight) &&
                   SameBits(a.hillHeight, b.hillHeight) && SameBits(a.mountainHeight, b.mountainHeight) &&
                   SameBits(a.horizontalScale, b.horizontalScale) && SameBits(a.snowLine, b.snowLine) && a.caves == b.caves &&
                   SameBits(a.caveMaxDepth, b.caveMaxDepth) && a.trees == b.trees && SameBits(a.treeSpacing, b.treeSpacing) &&
                   SameBits(a.treeDensity, b.treeDensity) && a.skipClassifiedRows == b.skipClassifiedRows;
        }

    }

    bool RegionDesc::operator==(const RegionDesc& o) const {
        return templateId == o.templateId && seed == o.seed && playMinChunk == o.playMinChunk && playMaxChunk == o.playMaxChunk &&
               SameBits(heightRange.x, o.heightRange.x) && SameBits(heightRange.y, o.heightRange.y) && generator == o.generator &&
               flatGroundVoxels == o.flatGroundVoxels && landHash == o.landHash && landSourceHash == o.landSourceHash &&
               SameTerrain(terrain, o.terrain);
    }

    bool IsValid(const RegionDesc& region, std::string* why) {
        auto fail = [why](const char* reason) {
            if (why) *why = reason;
            return false;
        };
        if (!voxel::IsValid(region.terrain)) return fail("terrain settings out of range");
        // The game supports one voxel size: a session at another is refused, whatever the engine could build.
        if (std::bit_cast<uint32_t>(region.terrain.voxelSize) != std::bit_cast<uint32_t>(voxel::kDefaultVoxelSize))
            return fail("voxel size is not 0.125 m (the only size the game supports)");
        // The game supports one voxel size: a session at another is refused, whatever the engine could build.
        if (std::bit_cast<uint32_t>(region.terrain.voxelSize) != std::bit_cast<uint32_t>(voxel::kDefaultVoxelSize))
            return fail("voxel size is not 0.125 m (the only size the game supports)");
        if (region.templateId != RegionTemplateId::Empty && region.templateId != RegionTemplateId::Playground &&
            region.templateId != RegionTemplateId::Hollowkeep)
            return fail("unknown template");
        if (region.templateId == RegionTemplateId::Hollowkeep && region.generator != RegionGenerator::Land)
            return fail("the hollowkeep template needs the land generator");
        if (region.generator != RegionGenerator::Terrain && region.generator != RegionGenerator::Flat &&
            region.generator != RegionGenerator::Land)
            return fail("unknown generator");
        const glm::ivec2 size = region.playMaxChunk - region.playMinChunk;
        if (size.x <= 0 || size.y <= 0) return fail("empty play bounds");
        if (size.x > kMaxWorldRegionChunks || size.y > kMaxWorldRegionChunks) return fail("play bounds too large");
        constexpr int32_t kLimit = 1 << 24;        // chunk coordinates stay far inside +-2^25
        if (std::abs(region.playMinChunk.x) > kLimit || std::abs(region.playMinChunk.y) > kLimit ||
            std::abs(region.playMaxChunk.x) > kLimit || std::abs(region.playMaxChunk.y) > kLimit)
            return fail("play bounds out of range");
        const glm::vec2 h = region.heightRange;
        if (!std::isfinite(h.x) || !std::isfinite(h.y) || !(h.y > h.x) || std::abs(h.x) > 100000.0f || std::abs(h.y) > 100000.0f)
            return fail("bad height range");
        const glm::ivec2 rows = RegionRows(region);
        const int rowMin = rows.x, rowMax = rows.y;
        if (rowMax - rowMin <= 0 || rowMax - rowMin > 128) return fail("height range is not 1..128 chunk rows");
        if (region.generator == RegionGenerator::Flat) {
            const int64_t g = region.flatGroundVoxels;
            if (g < static_cast<int64_t>(rowMin) * voxel::kChunkSize || g > static_cast<int64_t>(rowMax) * voxel::kChunkSize)
                return fail("flat ground outside the height range");
        }
        if (region.templateId == RegionTemplateId::Playground) {
            // PlaygroundTemplate searches sites around the origin and keeps those whose plaza lies in
            // the play bounds: the one at the origin must be among them.
            const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(region.terrain.voxelSize);
            const glm::dvec2 lo = glm::dvec2(region.playMinChunk) * chunkMetres, hi = glm::dvec2(region.playMaxChunk) * chunkMetres;
            if (lo.x > -kPlaygroundHalfMetres || lo.y > -kPlaygroundHalfMetres || hi.x < kPlaygroundHalfMetres || hi.y < kPlaygroundHalfMetres)
                return fail("a playground's play bounds must contain the plaza site around the origin");
        }
        return true;
    }

    glm::ivec2 RegionRows(const RegionDesc& region) {
        // The same arithmetic as World's constructor for a full-height range.
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * region.terrain.voxelSize;
        const double snap = static_cast<double>(kRegionHeightSnap);
        const double lo = std::floor(static_cast<double>(region.heightRange.x) / snap) * snap;
        const double hi = std::ceil(static_cast<double>(region.heightRange.y) / snap) * snap;
        return glm::ivec2(static_cast<int>(std::floor(lo / chunkMetres + 1.0e-6)), static_cast<int>(std::ceil(hi / chunkMetres - 1.0e-6)));
    }

    glm::ivec3 RegionWindowMinChunk(const RegionDesc& region) {
        return glm::ivec3(region.playMinChunk.x - kServerWindowMarginChunks, 0, region.playMinChunk.y - kServerWindowMarginChunks);
    }

    PlayArea PlayAreaOf(const RegionDesc& region, const PlayerTuning& tuning) {
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(region.terrain.voxelSize);
        const double radius = static_cast<double>(tuning.radius);
        PlayArea area;
        area.min = glm::vec2(static_cast<float>(region.playMinChunk.x * chunkMetres + radius),
                             static_cast<float>(region.playMinChunk.y * chunkMetres + radius));
        area.max = glm::vec2(static_cast<float>(region.playMaxChunk.x * chunkMetres - radius),
                             static_cast<float>(region.playMaxChunk.y * chunkMetres - radius));
        return area;
    }

    PlayArea PlayBoundsOf(const RegionDesc& region) {
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(region.terrain.voxelSize);
        PlayArea b;
        b.min = glm::vec2(static_cast<float>(region.playMinChunk.x * chunkMetres), static_cast<float>(region.playMinChunk.y * chunkMetres));
        b.max = glm::vec2(static_cast<float>(region.playMaxChunk.x * chunkMetres), static_cast<float>(region.playMaxChunk.y * chunkMetres));
        return b;
    }

    glm::ivec3 RegionWindowSize(const RegionDesc& region) {
        const glm::ivec2 s = region.playMaxChunk - region.playMinChunk + glm::ivec2(2 * kServerWindowMarginChunks);
        return glm::ivec3(s.x, 1, s.y);
    }

    voxel::WorldConfig RegionWorldConfig(const RegionDesc& region, voxel::WorldConfig base) {
        base.voxelSize = region.terrain.voxelSize;
        base.windowSize = RegionWindowSize(region);
        base.saveDirectory.clear();
        base.fullHeight = true;
        base.heightRange = region.heightRange;
        base.heightSnap = kRegionHeightSnap;
        return base;
    }

    glm::dvec3 RegionWindowFocus(const RegionDesc& region) {
        const glm::ivec2 rows = RegionRows(region);
        const glm::ivec3 size = RegionWindowSize(region);
        const glm::ivec3 chunk = RegionWindowMinChunk(region) + size / 2;
        const glm::ivec3 voxel = voxel::ChunkToVoxel(glm::ivec3(chunk.x, (rows.x + rows.y) / 2, chunk.z)) + glm::ivec3(voxel::kChunkSize / 2);
        return (glm::dvec3(voxel) + glm::dvec3(0.5)) * static_cast<double>(region.terrain.voxelSize);
    }

    voxel::LandGeneratorSettings RegionLandSettings(const RegionDesc& region, const voxel::LandMap& map, const voxel::WorldMaterials& ids) {
        voxel::LandGeneratorSettings s;
        s.voxelSize = region.terrain.voxelSize;
        s.materials = ids;
        s.origin = voxel::LandWorldOrigin(map);
        return s;
    }

    void SetRegionLand(RegionDesc& region, std::shared_ptr<const voxel::LandMap> map) {
        region.generator = RegionGenerator::Land;
        region.landHash = map ? voxel::LandHash(*map) : 0;
        region.landSourceHash = map ? map->sourceHash : 0;
        region.land = std::move(map);
    }

    bool CheckRegionLand(RegionDesc& region, std::shared_ptr<const voxel::LandMap> map, std::string& why) {
        if (!map) {
            why = "the server's region is the world map, and this client has no map to bake";
            return false;
        }
        const uint64_t baked = voxel::LandHash(*map);
        if (baked != region.landHash) {
            why = map->sourceHash != region.landSourceHash
                      ? std::format("this client's map files differ from the server's (map files {:016x}, the server's {:016x})",
                                    map->sourceHash, region.landSourceHash)
                      : std::format("the same map files bake to another map here (baked {:016x}, the server's {:016x}): another "
                                    "build of the bake",
                                    baked, region.landHash);
            return false;
        }
        region.land = std::move(map);
        return true;
    }

    std::shared_ptr<voxel::IWorldGenerator> MakeRegionGenerator(const RegionDesc& region, const voxel::WorldMaterials& ids) {
        if (region.generator == RegionGenerator::Flat) return voxel::CreateFlatGenerator(region.flatGroundVoxels, ids.grass, ids.stone);
        if (region.generator == RegionGenerator::Land) {
            if (!region.land) return nullptr;
            return voxel::CreateLandGenerator(region.land, RegionLandSettings(region, *region.land, ids));
        }
        voxel::TerrainSettings settings = region.terrain;
        settings.materials = ids;
        return voxel::CreateTerrainGenerator(settings);
    }

    bool InPlayBounds(const RegionDesc& region, const voxel::World& world, const voxel::SphereQ& sphere) {
        const glm::ivec3 chunk = voxel::VoxelToChunk(math::FloorDiv(sphere.center, voxel::kQuantaPerVoxel));
        const int rowMin = world.WindowMinChunk().y;
        return chunk.x >= region.playMinChunk.x && chunk.x < region.playMaxChunk.x && chunk.z >= region.playMinChunk.y &&
               chunk.z < region.playMaxChunk.y && chunk.y >= rowMin && chunk.y < rowMin + world.WindowSize().y;
    }

    bool CastFitsRegion(const RegionDesc& region, const voxel::World& world, const voxel::SphereQ& sphere, bool insideWindow) {
        if (!InPlayBounds(region, world, sphere) || sphere.radius > kMaxCastRadiusQ) return false;
        if (insideWindow) {
            const glm::ivec3 chunk = voxel::VoxelToChunk(math::FloorDiv(sphere.center, voxel::kQuantaPerVoxel));
            const glm::ivec3 lo = world.WindowMinChunk() + glm::ivec3(kServerWindowMarginChunks);
            const glm::ivec3 hi = world.WindowMinChunk() + world.WindowSize() - glm::ivec3(kServerWindowMarginChunks);
            if (chunk.x < lo.x || chunk.z < lo.z || chunk.x >= hi.x || chunk.z >= hi.z) return false;
        }
        glm::ivec3 min, max;
        voxel::SphereVoxelBounds(sphere, min, max);
        const int rowMin = world.WindowMinChunk().y;
        return min.y >= rowMin * voxel::kChunkSize && max.y <= (rowMin + world.WindowSize().y) * voxel::kChunkSize;
    }

    bool WindowIsRegions(const voxel::World& world, const RegionDesc& region) {
        const glm::ivec3 corner = RegionWindowMinChunk(region);
        const glm::ivec2 rows = RegionRows(region);
        const glm::ivec3 size = RegionWindowSize(region);
        return world.WindowMinChunk() == glm::ivec3(corner.x, rows.x, corner.z) &&
               world.WindowSize() == glm::ivec3(size.x, rows.y - rows.x, size.z);
    }

    uint32_t RegionChunkCapacity(const RegionDesc& region) {
        const glm::ivec3 size = RegionWindowSize(region);
        const glm::ivec2 rows = RegionRows(region);
        const uint64_t cells = static_cast<uint64_t>(size.x) * static_cast<uint64_t>(size.z) * static_cast<uint64_t>(rows.y - rows.x);
        return static_cast<uint32_t>(std::clamp<uint64_t>(cells, 1024, kMaxRegionStoreSlots));
    }

    bool ClientWindowMoves(const RegionDesc& region, int32_t windowChunks) {
        if (windowChunks <= 0) return false;
        const glm::ivec3 size = RegionWindowSize(region);
        return size.x != windowChunks || size.z != windowChunks;
    }

    glm::ivec3 ClientWindowSize(const RegionDesc& region, int32_t windowChunks) {
        const glm::ivec2 rows = RegionRows(region);
        if (!ClientWindowMoves(region, windowChunks)) {
            const glm::ivec3 size = RegionWindowSize(region);
            return glm::ivec3(size.x, rows.y - rows.x, size.z);
        }
        return glm::ivec3(windowChunks, rows.y - rows.x, windowChunks);
    }

    voxel::WorldConfig ClientWorldConfig(const RegionDesc& region, int32_t windowChunks, voxel::WorldConfig base) {
        base = RegionWorldConfig(region, base);
        if (ClientWindowMoves(region, windowChunks)) {
            base.windowSize = glm::ivec3(windowChunks, 1, windowChunks);
            // Review of stage 7a: a player who steps back and forth across a chunk border does not
            // drop and fetch a slab (modified chunks come back as ChunkData) every time.
            base.recenterSlackChunks = kClientWindowSlackChunks;
        }
        base.reportLoads = true;
        base.keepUnloadedEdits = false;
        return base;
    }

    glm::ivec3 ClientWindowMinChunk(const RegionDesc& region, int32_t windowChunks, const glm::dvec3& focus) {
        const glm::ivec2 rows = RegionRows(region);
        if (!ClientWindowMoves(region, windowChunks)) {
            const glm::ivec3 corner = RegionWindowMinChunk(region);
            return glm::ivec3(corner.x, rows.x, corner.z);
        }
        // World::WorldToVoxel and World::WindowMinFor, the same arithmetic.
        const double inv = 1.0 / static_cast<double>(region.terrain.voxelSize);
        const glm::ivec3 chunk = voxel::VoxelToChunk(glm::ivec3(glm::floor(focus * inv)));
        const glm::ivec3 half = glm::ivec3(windowChunks, 1, windowChunks) / 2;
        return glm::ivec3(chunk.x - half.x, rows.x, chunk.z - half.z);
    }

    uint32_t ClientChunkCapacity(const RegionDesc& region, int32_t windowChunks) {
        if (!ClientWindowMoves(region, windowChunks)) return RegionChunkCapacity(region);
        const glm::ivec3 size = ClientWindowSize(region, windowChunks);
        const uint64_t cells = static_cast<uint64_t>(size.x) * static_cast<uint64_t>(size.y) * static_cast<uint64_t>(size.z);
        return static_cast<uint32_t>(std::clamp<uint64_t>(cells, 1024, kMaxRegionStoreSlots));
    }

    double PlaygroundScale(float voxelSize) {
        const double scale = 0.1 / static_cast<double>(voxelSize);
        return std::abs(scale - 1.0) < 1.0e-5 ? 1.0 : scale;
    }

    std::shared_ptr<voxel::VoxelModel> CrateModel(const voxel::WorldMaterials& m, double scale) {
        const int n = std::max(3, static_cast<int>(std::lround(8.0 * scale)));     // 0.8 m
        const int e = n - 1;
        voxel::VoxelVolume volume{glm::ivec3(n)};
        volume.FillBox(glm::ivec3(0), glm::ivec3(n), m.planks);
        volume.FillBox(glm::ivec3(1), glm::ivec3(e), 0);           // hollow
        for (int i = 0; i < n; ++i) {                              // iron edges
            volume.Set(i, 0, 0, m.iron); volume.Set(i, e, 0, m.iron); volume.Set(i, 0, e, m.iron); volume.Set(i, e, e, m.iron);
            volume.Set(0, i, 0, m.iron); volume.Set(e, i, 0, m.iron); volume.Set(0, i, e, m.iron); volume.Set(e, i, e, m.iron);
        }
        return std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "crate");
    }

    RegionTemplate PlaygroundTemplate(voxel::World& world, const voxel::WorldMaterials& m, bool loadSite, const PlaygroundArea& area) {
        RegionTemplate t;
        const double scale = PlaygroundScale(world.VoxelSize());
        const auto S1 = [scale](int v) { return static_cast<int>(std::lround(static_cast<double>(v) * scale)); };
        const auto S = [&S1](const glm::ivec3& v) { return glm::ivec3(S1(v.x), S1(v.y), S1(v.z)); };
        auto groundAt = [&world](double x, double z, double& y) {
            const voxel::WorldRayHit hit = world.Raycast(glm::dvec3(x, 60.0, z), glm::vec3(0, -1, 0), 200.0f);
            y = hit.position.y;
            return hit.hit;
        };

        // Pick the candidate spot whose surroundings are highest above the sea and most level.
        glm::dvec3 site(area.centre.x, 0.0, area.centre.y);
        double best = -1.0e9;
        t.sited = false;
        for (int gx = -3; gx <= 3; ++gx)
            for (int gz = -3; gz <= 3; ++gz) {
                const double x = area.centre.x + gx * 8.0, z = area.centre.y + gz * 8.0;
                if (x - kPlaygroundHalfMetres < area.min.x || x + kPlaygroundHalfMetres > area.max.x ||
                    z - kPlaygroundHalfMetres < area.min.y || z + kPlaygroundHalfMetres > area.max.y)
                    continue;                                        // the plaza would leave the area
                double lo = 1.0e9, hi = -1.0e9, y = 0.0;
                bool ok = true;
                for (int i = 0; i < 9 && ok; ++i) {
                    ok = groundAt(x + (i % 3 - 1) * 7.0, z + (i / 3 - 1) * 7.0, y);
                    lo = std::min(lo, y);
                    hi = std::max(hi, y);
                }
                if (!ok || lo < 1.0) continue;                       // under water or not loaded
                const double score = -(hi - lo) * 4.0 - std::abs(x - area.centre.x) * 0.05 - std::abs(z - area.centre.y) * 0.05;
                if (score > best) {
                    best = score;
                    site = glm::dvec3(x, (lo + hi) * 0.5, z);
                    t.sited = true;
                }
            }

        // Everything within the near radius of the site (caves included) before it is edited.
        if (loadSite) world.LoadBlocking(site, voxel::LoadScope::Surface);
        const glm::ivec3 c = world.WorldToVoxel(site);                // plaza centre, floor level
        t.anchor = c;
        // Offsets below are in voxels of 0.1 m, scaled to the world's voxels (S); a box keeps at
        // least one voxel per axis.
        auto box = [&t, &S, c](glm::ivec3 lo, glm::ivec3 hi, uint8_t id) {
            const glm::ivec3 a = S(lo);
            t.ops.push_back(WorldOp::Box(c + a, c + glm::max(S(hi), a + 1), id));
        };
        auto light = [&t, &world, &S, c](glm::ivec3 p, glm::vec3 color, float intensity, float radius) {
            t.lights.push_back({.position = world.VoxelCenter(c + S(p)), .color = color, .intensity = intensity, .radius = radius});
        };
        const int r = 80;                                             // plaza half size: 8 m

        box({-r, 0, -r}, {r, 90, r}, 0);                              // clear the air above
        box({-r, -30, -r}, {r, 0, r}, m.stone);                       // foundation
        box({-r, -1, -r}, {r, 0, r}, m.stoneDark);                    // paving
        for (int i = -r; i < r; i += 20) {                            // paving pattern
            box({i, -1, -r}, {i + 1, 0, r}, m.stone);
            box({-r, -1, i}, {r, 0, i + 1}, m.stone);
        }

        // Ruined brick walls with window openings: good targets.
        box({-60, 0, -62}, {-10, 34, -58}, m.brick);
        box({-48, 10, -62}, {-38, 24, -58}, 0);
        box({-28, 10, -62}, {-18, 24, -58}, 0);
        box({-62, 0, -60}, {-58, 26, -20}, m.brick);
        // World::CarveSphere's quantisation of the same float arguments.
        const glm::vec3 hole(c + S(glm::ivec3(-60, 30, -20)));
        t.ops.push_back(WorldOp::Carve(voxel::QuantizeSphere(glm::dvec3(hole), static_cast<double>(static_cast<float>(12.0 * scale))),
                                       voxel::QuantizePower(100.0f)));

        // Watch tower with a torch on each corner.
        box({30, 0, -60}, {58, 70, -32}, m.stone);
        box({33, 0, -57}, {55, 66, -35}, 0);
        box({41, 0, -35}, {47, 20, -32}, 0);                          // doorway
        box({28, 66, -62}, {60, 70, -30}, m.planks);
        for (int i = 0; i < 4; ++i) {
            const glm::ivec3 p(i & 1 ? 58 : 28, 70, i & 2 ? -32 : -62);
            box(p, p + glm::ivec3(2, 8, 2), m.wood);
            box(p + glm::ivec3(0, 8, 0), p + glm::ivec3(2, 10, 2), m.torch);
            light(p + glm::ivec3(1, 11, 1), glm::vec3(1.0f, 0.62f, 0.3f), 6.0f, 7.0f);
        }

        // Timber frame.
        for (int x : {-50, -20}) {
            box({x, 0, 30}, {x + 3, 40, 33}, m.wood);
            box({x, 0, 57}, {x + 3, 40, 60}, m.wood);
            box({x, 37, 30}, {x + 3, 40, 60}, m.wood);
        }
        box({-50, 40, 28}, {-17, 42, 62}, m.planks);

        // Crystal cluster and a lava pit: emissive voxels lighting their surroundings.
        for (int i = 0; i < 5; ++i) {
            const glm::ivec3 p(34 + i * 5, 0, 40 + (i * 7) % 11);
            box(p, p + glm::ivec3(3, 8 + i * 4, 3), m.crystal);
        }
        light({44, 16, 45}, glm::vec3(0.45f, 0.8f, 1.0f), 4.0f, 6.0f);
        box({-8, -6, -8}, {8, 0, 8}, 0);
        box({-8, -6, -8}, {8, -3, 8}, m.lava);
        light({0, 2, 0}, glm::vec3(1.0f, 0.4f, 0.12f), 5.0f, 7.0f);

        // Gold and iron blocks to compare materials.
        box({-6, 0, 30}, {2, 8, 38}, m.gold);
        box({6, 0, 30}, {14, 8, 38}, m.iron);

        // The player starts on the plaza's edge, looking across it; crates stacked in front.
        t.spawn = world.VoxelToWorld(c + S(glm::ivec3(-55, 2, 62)));
        const std::shared_ptr<voxel::VoxelModel> crate = CrateModel(m, scale);
        for (int i = 0; i < 6; ++i) {
            const glm::ivec3 p(-34 + (i % 3) * 9 + (i / 3) * 4, 1 + (i / 3) * 9, 6);
            t.objects.push_back({.model = crate, .position = world.VoxelToWorld(c + S(p))});
        }
        return t;
    }

    RegionTemplate BuildRegionTemplate(Simulation& simulation, const RegionDesc& region) {
        if (region.templateId == RegionTemplateId::Playground) {
            const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(simulation.World().VoxelSize());
            const PlaygroundArea area{glm::dvec2(region.playMinChunk) * chunkMetres, glm::dvec2(region.playMaxChunk) * chunkMetres};
            return PlaygroundTemplate(simulation.World(), simulation.WorldMaterialIds(), false, area);
        }
        if (region.templateId == RegionTemplateId::Hollowkeep) {
            if (!region.land) {
                RegionTemplate none;
                none.sited = false;
                return none;
            }
            RegionTemplate t = HollowkeepTemplate(*region.land, RegionLandSettings(region, *region.land, simulation.WorldMaterialIds()));
            // What lies outside the play bounds is left out: a body there would stand on chunks outside the window.
            const glm::ivec3 lo(region.playMinChunk.x * voxel::kChunkSize, 0, region.playMinChunk.y * voxel::kChunkSize);
            const glm::ivec3 hi(region.playMaxChunk.x * voxel::kChunkSize, 0, region.playMaxChunk.y * voxel::kChunkSize);
            const auto inside = [&](const glm::ivec3& a, const glm::ivec3& b) {
                return a.x >= lo.x && a.z >= lo.z && b.x <= hi.x && b.z <= hi.z;
            };
            const voxel::World& w = simulation.World();
            std::erase_if(t.objects, [&](const TemplateObject& o) {
                const glm::ivec3 a = w.WorldToVoxel(o.position);
                return !inside(a, a + o.model->Volume().Size());
            });
            std::erase_if(t.lights, [&](const TemplateLight& l) {
                const glm::ivec3 a = w.WorldToVoxel(l.position);
                return !inside(a, a + 1);
            });
            for (const TemplateMechanism& m : t.mechanisms)
                if (!inside(m.spawnVoxel, m.spawnVoxel + m.model->Volume().Size())) t.sited = false;
            if (t.hasSanctum && !inside(t.sanctumMin, t.sanctumMax)) t.sited = false;
            return t;
        }
        RegionTemplate t;
        // Empty: spawn above the middle of the play bounds, on the ground if there is any.
        const glm::ivec2 mid = (region.playMinChunk + region.playMaxChunk) / 2;
        const double vs = static_cast<double>(simulation.World().VoxelSize());
        const glm::dvec2 xz = glm::dvec2(mid * voxel::kChunkSize) * vs + glm::dvec2(0.5 * vs);
        const double top = static_cast<double>(region.heightRange.y) - 1.0;
        const voxel::WorldRayHit hit = simulation.World().Raycast(glm::dvec3(xz.x, top, xz.y), glm::vec3(0, -1, 0),
                                                                  region.heightRange.y - region.heightRange.x);
        t.spawn = glm::dvec3(xz.x, hit.hit ? hit.position.y : top, xz.y);
        t.anchor = simulation.World().WorldToVoxel(t.spawn);
        return t;
    }

    bool InSanctum(const RegionTemplate& t, const glm::ivec3& feet) {
        return t.hasSanctum && glm::all(glm::greaterThanEqual(feet, t.sanctumMin)) && glm::all(glm::lessThan(feet, t.sanctumMax));
    }

    uint32_t ApplyTemplateOps(Simulation& simulation, const RegionTemplate& t) {
        uint32_t changed = 0;
        for (size_t i = 0; i < t.ops.size(); ++i) {
            const OpResult r = ApplyOp(simulation.World(), t.ops[i]);
            changed += r.changed;
            if (!r.Complete() || r.report.outOfBounds) {
                Log::Warn("Template: operation {} of {} applied only in part ({} chunk(s) not loaded, {} without a store slot{})", i + 1,
                          t.ops.size(), r.report.skipped.size(), r.report.unsynced.size(),
                          r.report.outOfBounds ? ", refused above the build ceiling" : "");
            }
        }
        return changed;
    }

    std::vector<scene::Entity> CreateTemplateLights(Simulation& simulation, const RegionTemplate& t) {
        std::vector<scene::Entity> out;
        for (const TemplateLight& l : t.lights)
            out.push_back(simulation.Scene().CreateLight({.position = l.position, .color = l.color, .intensity = l.intensity, .radius = l.radius, .reach = l.reach}));
        return out;
    }

    std::vector<scene::Entity> CreateTemplateObjects(Simulation& simulation, const RegionTemplate& t) {
        std::vector<scene::Entity> out;
        for (const TemplateObject& o : t.objects)
            out.push_back(simulation.Scene().CreateVoxelObject({.model = o.model, .position = glm::vec3(o.position)}));
        return out;
    }

    RegionTemplate VillageGateTemplate(const voxel::LandStructures& structures, float voxelSize, const voxel::WorldMaterials& m,
                                       std::vector<glm::dvec3>* gateMiddles) {
        RegionTemplate t;
        const double vs = static_cast<double>(voxelSize);
        const int height = std::max(2, static_cast<int>(std::lround(2.25 / vs)));
        const auto voxelOf = [vs](double metres) { return static_cast<int>(std::floor(metres / vs)); };
        for (const voxel::LandStructureSite& site : structures.sites) {
            if (site.kind != voxel::LandStructureKind::VillageWall) continue;
            for (const voxel::LandStructureSite::GateSpan& g : site.gateSpans) {
                const glm::dvec2 a(g.a), b(g.b), mid = 0.5 * (a + b);
                const double width = glm::length(b - a);
                if (width < 1.0) continue;
                if (gateMiddles) gateMiddles->emplace_back(mid.x, static_cast<double>(g.floor), mid.y);
                const int floorY = voxelOf(static_cast<double>(g.floor));
                // One leaf from each post to the middle (a hand's gap there), 2 voxels thick on the line between them.
                for (const auto& [hinge, tip0] : {std::pair{a, mid}, std::pair{b, mid}}) {
                    const glm::dvec2 u = (tip0 - hinge) / glm::length(tip0 - hinge);
                    const glm::dvec2 tip = tip0 - u * 0.05;
                    const glm::ivec2 h(voxelOf(hinge.x + u.x * 0.06), voxelOf(hinge.y + u.y * 0.06));
                    const glm::ivec2 e(voxelOf(tip.x), voxelOf(tip.y));
                    const glm::ivec2 lo = glm::min(h, e), hi = glm::max(h, e);
                    const glm::ivec3 size(hi.x - lo.x + 1, height, hi.y - lo.y + 1);
                    if (size.x > 255 || size.z > 255) continue;
                    // A column is in the leaf when its middle lies within 0.095 m of the hinge-to-tip segment (a joined line).
                    const glm::dvec2 s0 = (glm::dvec2(h) + 0.5) * vs, s1 = (glm::dvec2(e) + 0.5) * vs;
                    const auto inLeaf = [&](int x, int z) {
                        const glm::dvec2 c = (glm::dvec2(lo.x + x, lo.y + z) + 0.5) * vs;
                        const glm::dvec2 d = s1 - s0;
                        const double len2 = glm::dot(d, d);
                        const double k = len2 > 0.0 ? std::clamp(glm::dot(c - s0, d) / len2, 0.0, 1.0) : 0.0;
                        return glm::length(c - (s0 + d * k)) <= 0.095;
                    };
                    voxel::VoxelVolume volume(size);
                    for (int z = 0; z < size.z; ++z)
                        for (int x = 0; x < size.x; ++x) {
                            const bool hingeColumn = lo.x + x == h.x && lo.y + z == h.y;
                            if (!hingeColumn && !inLeaf(x, z)) continue;
                            for (int y = 0; y < size.y; ++y)
                                volume.Set(x, y, z, hingeColumn || y == 1 || y == size.y - 2 || y == size.y / 2 ? m.wood : m.planks);
                        }
                    TemplateMechanism door;
                    door.model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "village gate door");
                    door.spawnVoxel = glm::ivec3(lo.x, floorY, lo.y);
                    door.desc.kind = MechanismKind::Door;
                    door.desc.flags = scene::MechanismDesc_Usable;
                    const glm::ivec3 hl(h.x - lo.x, 0, h.y - lo.y);
                    door.desc.pivotQ = {hl.x * 16 + 8, 0, hl.z * 16 + 8};
                    door.desc.axis = 2;
                    door.desc.minPos = -1024;
                    door.desc.maxPos = 1024;
                    door.desc.openTicks = door.desc.closeTicks = 72;
                    door.desc.useBox = door.desc.blockBox = {glm::ivec3(0), size};
                    door.desc.hingeBox = {hl, hl + glm::ivec3(1, size.y, 1)};
                    door.desc.pushAxis = size.x >= size.z ? 4 : 0;   // the leaf's normal, or the nearer axis to it
                    t.mechanisms.push_back(std::move(door));
                }
            }
        }
        return t;
    }

    RegionTemplate MechanismYardTemplate(voxel::World& world, const voxel::WorldMaterials& m, const glm::ivec3& plazaAnchor, bool gatehouse) {
        RegionTemplate t;
        const float vs = world.VoxelSize();
        const double scale = PlaygroundScale(vs);
        const auto S1 = [scale](int v) { return static_cast<int>(std::lround(static_cast<double>(v) * scale)); };
        const auto S = [&S1](const glm::ivec3& v) { return glm::ivec3(S1(v.x), S1(v.y), S1(v.z)); };
        const auto V = [vs](double metres) { return std::max(1, static_cast<int>(std::lround(metres / static_cast<double>(vs)))); };
        const glm::ivec3 c = plazaAnchor;
        t.anchor = c;
        // Offsets in voxels of 0.1 m, scaled as PlaygroundTemplate scales them; the yard lies north (-z) of the plaza.
        auto box = [&t, &S, c](glm::ivec3 lo, glm::ivec3 hi, uint8_t id) {
            const glm::ivec3 a = S(lo);
            t.ops.push_back(WorldOp::Box(c + a, c + glm::max(S(hi), a + 1), id));
        };

        // Pad.
        box({-70, 0, -150}, {60, 90, -84}, 0);
        box({-70, -30, -150}, {60, 0, -84}, m.stone);
        box({-70, -1, -150}, {60, 0, -84}, m.stoneDark);
        // Hut, its roof and doorway.
        box({-60, 0, -140}, {-20, 30, -110}, m.brick);
        box({-57, 0, -137}, {-23, 30, -113}, 0);
        box({-62, 30, -142}, {-18, 32, -108}, m.planks);
        box({-45, 0, -113}, {-36, 21, -110}, 0);
        // Gate wall, its passage, the slot above it for the rising gate.
        box({-10, 0, -100}, {50, 40, -97}, m.brick);
        box({5, 0, -100}, {35, 30, -97}, 0);
        box({5, 30, -99}, {35, 40, -98}, 0);
        // Lever post.
        box({39, 0, -136}, {41, 10, -134}, m.wood);
        // Gallows behind the wall ([mech-2]): two posts and a beam 3 m up; the game hangs a cage and a chandelier from it.
        box({4, 0, -127}, {6, 30, -123}, m.wood);
        box({30, 0, -127}, {32, 30, -123}, m.wood);
        box({4, 30, -126}, {32, 33, -124}, m.wood);

        const auto model = [](const glm::ivec3& size, const char* name, auto solid) {
            voxel::VoxelVolume volume(size);
            for (int z = 0; z < size.z; ++z)
                for (int y = 0; y < size.y; ++y)
                    for (int x = 0; x < size.x; ++x)
                        if (const uint8_t id = solid(x, y, z); id != 0) volume.Set(x, y, z, id);
            return std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, name);
        };

        // Door 0: planks with a wooden hinge column at x = 0 (a cast must be able to break it: iron, hardness 8,
        // never breaks to the cast power 6), hinged about +y, opening either way.
        const glm::ivec3 doorSize(V(0.9), V(2.1), 3);
        TemplateMechanism door;
        door.model = model(doorSize, "yard door", [&](int x, int, int) { return x == 0 ? m.wood : m.planks; });
        door.spawnVoxel = c + S(glm::ivec3(-45, 0, -113));
        door.desc.kind = MechanismKind::Door;
        door.desc.flags = scene::MechanismDesc_Usable;
        door.desc.pivotQ = {0, 0, 24};
        door.desc.axis = 2;
        door.desc.minPos = -1024;
        door.desc.maxPos = 1024;
        door.desc.openTicks = door.desc.closeTicks = 72;
        door.desc.useBox = door.desc.blockBox = {glm::ivec3(0), doorSize};
        door.desc.hingeBox = {glm::ivec3(0), glm::ivec3(1, doorSize.y, doorSize.z)};
        door.desc.pushAxis = 4;
        door.desc.anchorCount = 2;
        door.desc.anchors = {door.spawnVoxel + glm::ivec3(-1, 2, 1), door.spawnVoxel + glm::ivec3(-1, doorSize.y - 3, 1)};
        t.mechanisms.push_back(std::move(door));

        // Gate 1: a wooden lattice portcullis that slides up 2.5 m out of the passage.
        const glm::ivec3 gateSize(V(3.0), V(3.0), 1);
        TemplateMechanism gate;
        gate.model = model(gateSize, "yard portcullis",
                           [&](int x, int y, int) { return (x % 3 == 0 || y % 4 == 0 || y == 0) ? m.wood : uint8_t{0}; });
        gate.spawnVoxel = c + S(glm::ivec3(5, 0, -99));
        gate.desc.kind = MechanismKind::Portcullis;
        gate.desc.axis = 2;
        gate.desc.minPos = 0;
        gate.desc.maxPos = static_cast<int16_t>(V(2.5) * 16);
        gate.desc.openTicks = 180;
        gate.desc.closeTicks = 45;
        gate.desc.useBox = gate.desc.blockBox = {glm::ivec3(0), gateSize};
        gate.desc.hingeBox = {glm::ivec3(0, gateSize.y - 1, 0), gateSize};
        gate.desc.pushAxis = 4;
        t.mechanisms.push_back(std::move(gate));

        // Lever 2: on its post behind the wall, turning 45 deg about +x at its foot; it runs gate 1.
        const glm::ivec3 leverSize(2, 6, 2);
        TemplateMechanism lever;
        lever.model = model(leverSize, "yard lever", [&](int, int, int) { return m.wood; });
        lever.spawnVoxel = c + S(glm::ivec3(39, 10, -136));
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
        lever.link = 1;
        t.mechanisms.push_back(std::move(lever));

        // [mech-2] Rope 0: the cage, wooden bars on its edges and every second column of its sides, on a plain rope 1 m
        // under the gallows beam.
        const glm::ivec3 cageSize(V(0.6), V(0.8), V(0.6));
        TemplateRope cage;
        cage.anchorVoxel = c + S(glm::ivec3(12, 30, -125));
        cage.load = model(cageSize, "cage", [&](int x, int y, int z) {
            const bool edgeX = x == 0 || x == cageSize.x - 1, edgeY = y == 0 || y == cageSize.y - 1, edgeZ = z == 0 || z == cageSize.z - 1;
            const int sides = (edgeX ? 1 : 0) + (edgeY ? 1 : 0) + (edgeZ ? 1 : 0);
            const bool bar = sides >= 2 || (sides == 1 && !edgeY && ((edgeX ? z : x) % 2 == 0)) || edgeY;
            return bar ? m.wood : uint8_t{0};
        });
        cage.drop = 1.0;
        t.ropes.push_back(std::move(cage));
        // Rope 1: the chandelier, an iron ring with a torch on each corner, on a cleat rope (E releases it).
        const glm::ivec3 lampSize(V(0.7), 2, V(0.7));
        TemplateRope lamp;
        lamp.anchorVoxel = c + S(glm::ivec3(24, 30, -125));
        lamp.load = model(lampSize, "chandelier", [&](int x, int y, int z) {
            const bool ring = x == 0 || z == 0 || x == lampSize.x - 1 || z == lampSize.z - 1;
            const bool corner = (x == 0 || x == lampSize.x - 1) && (z == 0 || z == lampSize.z - 1);
            const bool hub = x == lampSize.x / 2 && z == lampSize.z / 2;
            if (y == 0) return ring ? m.iron : uint8_t{0};
            return corner ? m.torch : hub ? m.iron : uint8_t{0};
        });
        lamp.drop = 0.8;
        lamp.flags = scene::RopeFlag_Cleat;
        t.ropes.push_back(std::move(lamp));
        // Rope 2: the portcullis chain, from the wall's top voxel beside the slot to the gate's top corner.
        TemplateRope chain;
        chain.anchorVoxel = c + S(glm::ivec3(3, 40, -99)) - glm::ivec3(0, 1, 0);
        chain.chain = 1;
        chain.attach = glm::vec3(0.5f, static_cast<float>(gateSize.y), 0.5f);
        t.ropes.push_back(std::move(chain));

        if (gatehouse) AddGatehouseKit(t, world, m, c);
        t.spawn = world.VoxelCenter(c + S(glm::ivec3(20, 0, -90)));
        return t;
    }

    void AddGatehouseKit(RegionTemplate& t, voxel::World& world, const voxel::WorldMaterials& m, const glm::ivec3& c) {
        const float vs = world.VoxelSize();
        const double scale = PlaygroundScale(vs);
        const auto S1 = [scale](int v) { return static_cast<int>(std::lround(static_cast<double>(v) * scale)); };
        const auto S = [&S1](const glm::ivec3& v) { return glm::ivec3(S1(v.x), S1(v.y), S1(v.z)); };
        const auto V = [vs](double metres) { return std::max(1, static_cast<int>(std::lround(metres / static_cast<double>(vs)))); };
        auto box = [&t, &S, c](glm::ivec3 lo, glm::ivec3 hi, uint8_t id) {
            const glm::ivec3 a = S(lo);
            t.ops.push_back(WorldOp::Box(c + a, c + glm::max(S(hi), a + 1), id));
        };
        const auto model = [](const glm::ivec3& size, const char* name, auto solid) {
            voxel::VoxelVolume volume(size);
            for (int z = 0; z < size.z; ++z)
                for (int y = 0; y < size.y; ++y)
                    for (int x = 0; x < size.x; ++x)
                        if (const uint8_t id = solid(x, y, z); id != 0) volume.Set(x, y, z, id);
            return std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, name);
        };
        const int32_t first = static_cast<int32_t>(t.mechanisms.size());

        // Pad east of the yard, a gate wall across it (the field north of it, the bailey south), a 3 m passage, a
        // ditch 2 m deep in front of the passage, a doorway for the sally door west of the passage.
        box({70, 0, -175}, {160, 90, -84}, 0);
        box({70, -30, -175}, {160, 0, -84}, m.stone);
        box({70, -1, -175}, {160, 0, -84}, m.stoneDark);
        box({70, 0, -120}, {160, 50, -117}, m.brick);
        box({95, 0, -120}, {125, 30, -117}, 0);
        box({93, -20, -146}, {127, 0, -120}, 0);
        box({75, 0, -120}, {84, 21, -117}, 0);
        // The winch's post inside, east of the passage.
        box({130, 0, -110}, {136, 6, -104}, m.wood);

        // Mechanism first + 0: the drawbridge, planks on two iron ribs, down over the ditch (p = 0) and up against the
        // wall's outer face (p = 1024), hinged about +x at the passage's foot.
        const glm::ivec3 deckSize(V(3.0), 2, V(3.0));
        TemplateMechanism bridge;
        bridge.model = model(deckSize, "drawbridge", [&](int x, int, int) {
            return (x == 1 || x == deckSize.x - 2) ? m.iron : m.planks;
        });
        bridge.spawnVoxel = c + glm::ivec3(S1(95), 0, S1(-120) - deckSize.z);
        bridge.desc.kind = MechanismKind::Drawbridge;
        bridge.desc.flags = 0;
        bridge.desc.pivotQ = {0, 0, deckSize.z * 16};
        bridge.desc.axis = 0;
        bridge.desc.minPos = 0;
        bridge.desc.maxPos = 1024;
        bridge.desc.openTicks = 360;    // raise 6 s (a lever's time; a winch brings its own)
        bridge.desc.closeTicks = 240;   // lower 4 s
        bridge.desc.useBox = bridge.desc.blockBox = {glm::ivec3(0), deckSize};
        bridge.desc.hingeBox = {glm::ivec3(0, 0, deckSize.z - 1), deckSize};
        bridge.desc.pushAxis = 2;
        t.mechanisms.push_back(std::move(bridge));

        // first + 1: the winch, a drum on the post; held E raises (9 s solo) or lowers (6 s) the drawbridge.
        const glm::ivec3 winchSize(V(0.6), V(0.5), V(0.4));
        TemplateMechanism winch;
        winch.model = model(winchSize, "winch", [&](int x, int, int) { return (x == 0 || x == winchSize.x - 1) ? m.iron : m.wood; });
        winch.spawnVoxel = c + S(glm::ivec3(130, 6, -108));
        winch.desc.kind = MechanismKind::Winch;
        winch.desc.flags = scene::MechanismDesc_Usable;
        winch.desc.pivotQ = {0, winchSize.y * 8, winchSize.z * 8};
        winch.desc.axis = 0;
        winch.desc.minPos = 0;
        winch.desc.maxPos = 1024;
        winch.desc.openTicks = 540;
        winch.desc.closeTicks = 360;
        winch.desc.useBox = winch.desc.blockBox = {glm::ivec3(0), winchSize};
        winch.desc.hingeBox = {glm::ivec3(0), glm::ivec3(winchSize.x, 1, winchSize.z)};
        winch.desc.pushAxis = 2;
        winch.link = first;
        t.mechanisms.push_back(std::move(winch));

        // first + 2: the sally door, one way (into the bailey), shut again 10 s after it opened.
        const glm::ivec3 doorSize(V(0.9), V(2.1), 3);
        TemplateMechanism door;
        door.model = model(doorSize, "sally door", [&](int x, int, int) { return x == 0 ? m.wood : m.planks; });
        door.spawnVoxel = c + S(glm::ivec3(75, 0, -120));
        door.desc.kind = MechanismKind::Door;
        door.desc.flags = scene::MechanismDesc_Usable | scene::MechanismDesc_OneWay;
        door.desc.pivotQ = {0, 0, 24};
        door.desc.axis = 2;
        door.desc.minPos = 0;
        door.desc.maxPos = 1024;
        door.desc.openTicks = door.desc.closeTicks = 36;
        door.desc.autoReturnTicks = 600;
        door.desc.useBox = door.desc.blockBox = {glm::ivec3(0), doorSize};
        door.desc.hingeBox = {glm::ivec3(0), glm::ivec3(1, doorSize.y, doorSize.z)};
        door.desc.pushAxis = 4;
        t.mechanisms.push_back(std::move(door));

        // first + 3: the button beside the door on the wall's inner face: pressed in 2 voxels, back after 0.5 s.
        const glm::ivec3 buttonSize(2, 2, 1);
        TemplateMechanism button;
        button.model = model(buttonSize, "button", [&](int, int, int) { return m.iron; });
        button.spawnVoxel = c + glm::ivec3(S1(87), S1(12), S1(-117));
        button.desc.kind = MechanismKind::Button;
        button.desc.flags = scene::MechanismDesc_Usable;
        button.desc.axis = 5;
        button.desc.minPos = 0;
        button.desc.maxPos = 16;
        button.desc.openTicks = button.desc.closeTicks = 6;
        button.desc.autoReturnTicks = 30;
        button.desc.useBox = button.desc.blockBox = {glm::ivec3(0), buttonSize};
        button.desc.hingeBox = {glm::ivec3(0), buttonSize};
        button.desc.pushAxis = 4;
        button.link = first + 2;
        t.mechanisms.push_back(std::move(button));

        // Ropes: the drawbridge's two chains, from the wall above the passage's edges to the deck's far corners.
        for (const int x : {96, 124}) {
            TemplateRope chain;
            chain.anchorVoxel = c + glm::ivec3(S1(x), S1(45), S1(-120));
            chain.chain = first;
            chain.attach = glm::vec3(x == 96 ? 0.5f : static_cast<float>(deckSize.x) - 0.5f, static_cast<float>(deckSize.y), 0.5f);
            t.ropes.push_back(std::move(chain));
        }
        // [mech-5] A climbing rope (rope 5 of the kit's yard): a post on the wall east of the winch with an arm over the
        // bailey; the rope hangs from the arm's end to 0.3 m over the pad. Its top lets the feet up to the wall's top.
        box({140, 50, -120}, {142, 70, -117}, m.wood);
        box({140, 68, -117}, {142, 70, -110}, m.wood);
        TemplateRope climb;
        climb.anchorVoxel = c + S(glm::ivec3(141, 68, -112));
        climb.flags = scene::RopeFlag_Climb;
        climb.length = static_cast<float>(S1(68)) * vs - 0.3f;
        t.ropes.push_back(std::move(climb));
    }

    RegionTemplate PlaygroundCastleTemplate(voxel::World& world, const voxel::WorldMaterials& m, const glm::ivec3& plazaAnchor) {
        RegionTemplate t;
        const float vs = world.VoxelSize();
        const double scale = PlaygroundScale(vs);
        const auto S1 = [scale](int v) { return static_cast<int>(std::lround(static_cast<double>(v) * scale)); };
        const auto S = [&S1](const glm::ivec3& v) { return glm::ivec3(S1(v.x), S1(v.y), S1(v.z)); };
        const auto V = [vs](double metres) { return std::max(1, static_cast<int>(std::lround(metres / static_cast<double>(vs)))); };
        const glm::ivec3 c = plazaAnchor;
        t.anchor = c;
        // Offsets in voxels of 0.1 m, scaled as PlaygroundTemplate scales them. The castle stands west of the plaza
        // (x -340 .. -140, z -100 .. 100), its gate in the north wall.
        auto box = [&t, &S, c](glm::ivec3 lo, glm::ivec3 hi, uint8_t id) {
            const glm::ivec3 a = S(lo);
            t.ops.push_back(WorldOp::Box(c + a, c + glm::max(S(hi), a + 1), id));
        };

        // Pad: clear the air, a stone foundation, a dark paving.
        box({-370, 0, -150}, {-110, 140, 130}, 0);
        box({-370, -30, -150}, {-110, 0, 130}, m.stone);
        box({-370, -1, -150}, {-110, 0, 130}, m.stoneDark);

        // Curtain walls, 6 m high and 1 m thick, merlons on top.
        box({-340, 0, -100}, {-140, 60, -90}, m.stone);     // north
        box({-340, 0, 90}, {-140, 60, 100}, m.stone);       // south
        box({-340, 0, -100}, {-330, 60, 100}, m.stone);     // west
        box({-150, 0, -100}, {-140, 60, 100}, m.stone);     // east
        for (int i = -340; i < -140; i += 20) {
            box({i, 60, -100}, {i + 10, 70, -90}, m.stone);
            box({i, 60, 90}, {i + 10, 70, 100}, m.stone);
        }
        for (int i = -100; i < 100; i += 20) {
            box({-340, 60, i}, {-330, 70, i + 10}, m.stone);
            box({-150, 60, i}, {-140, 70, i + 10}, m.stone);
        }
        // A weak spot: an old brick patch in the west wall (no merlons above it).
        box({-340, 0, -20}, {-330, 70, 20}, 0);
        box({-340, 0, -20}, {-330, 60, 20}, m.brick);

        // Four solid corner towers, 9 m.
        box({-350, 0, -110}, {-320, 90, -80}, m.stone);
        box({-160, 0, -110}, {-130, 90, -80}, m.stone);
        box({-350, 0, 80}, {-320, 90, 110}, m.stone);
        box({-160, 0, 80}, {-130, 90, 110}, m.stone);

        // Gatehouse: two towers and a lintel over a 4 m passage; the portcullis rises into a slot in the lintel.
        box({-280, 0, -110}, {-260, 90, -80}, m.stone);
        box({-220, 0, -110}, {-200, 90, -80}, m.stone);
        box({-260, 40, -110}, {-220, 90, -80}, m.stone);
        box({-260, 0, -110}, {-220, 40, -80}, 0);
        box({-260, 40, -96}, {-220, 80, -95}, 0);

        // Keep: 10 x 6 m, 10 m high, hollow, a door in its north face.
        box({-290, 0, 20}, {-190, 100, 80}, m.stoneDark);
        box({-280, 0, 30}, {-200, 90, 70}, 0);
        box({-245, 0, 20}, {-236, 21, 30}, 0);

        // Sally port in the south wall.
        box({-305, 0, 90}, {-296, 21, 100}, 0);

        // The lever's post, 3.6 m inside the gate's outer face (the authoring rule asks 3.0), east of the passage.
        box({-200, 0, -60}, {-198, 10, -58}, m.wood);

        // A frame over the approach north of the gate: a log hangs from its beam (the game ties it on a rope).
        box({-266, 0, -141}, {-262, 35, -137}, m.wood);
        box({-218, 0, -141}, {-214, 35, -137}, m.wood);
        box({-266, 35, -141}, {-214, 38, -137}, m.wood);

        const auto model = [](const glm::ivec3& size, const char* name, auto solid) {
            voxel::VoxelVolume volume(size);
            for (int z = 0; z < size.z; ++z)
                for (int y = 0; y < size.y; ++y)
                    for (int x = 0; x < size.x; ++x)
                        if (const uint8_t id = solid(x, y, z); id != 0) volume.Set(x, y, z, id);
            return std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, name);
        };
        const auto door = [&](const glm::ivec3& spawn, const char* name) {
            const glm::ivec3 size(V(0.9), V(2.1), 3);
            TemplateMechanism d;
            d.model = model(size, name, [&](int x, int, int) { return x == 0 ? m.wood : m.planks; });
            d.spawnVoxel = c + S(spawn);
            d.desc.kind = MechanismKind::Door;
            d.desc.flags = scene::MechanismDesc_Usable;
            d.desc.pivotQ = {0, 0, 24};
            d.desc.axis = 2;
            d.desc.minPos = -1024;
            d.desc.maxPos = 1024;
            d.desc.openTicks = d.desc.closeTicks = 72;
            d.desc.useBox = d.desc.blockBox = {glm::ivec3(0), size};
            d.desc.hingeBox = {glm::ivec3(0), glm::ivec3(1, size.y, size.z)};
            d.desc.pushAxis = 4;
            d.desc.anchorCount = 2;
            d.desc.anchors = {d.spawnVoxel + glm::ivec3(-1, 2, 1), d.spawnVoxel + glm::ivec3(-1, size.y - 3, 1)};
            return d;
        };
        // 0 the keep door, 1 the sally port.
        t.mechanisms.push_back(door({-245, 0, 20}, "keep door"));
        t.mechanisms.push_back(door({-305, 0, 97}, "sally door"));

        // 2 the portcullis: a 4 x 4 m lattice that rises 3.5 m into the lintel.
        const glm::ivec3 gateSize(V(4.0), V(4.0), 1);
        TemplateMechanism gate;
        gate.model = model(gateSize, "castle portcullis",
                           [&](int x, int y, int) { return (x % 3 == 0 || y % 4 == 0 || y == 0) ? m.iron : uint8_t{0}; });
        gate.spawnVoxel = c + S(glm::ivec3(-260, 0, -96));
        gate.desc.kind = MechanismKind::Portcullis;
        gate.desc.axis = 2;
        gate.desc.minPos = 0;
        gate.desc.maxPos = static_cast<int16_t>(V(3.5) * 16);
        gate.desc.openTicks = 180;
        gate.desc.closeTicks = 45;
        gate.desc.useBox = gate.desc.blockBox = {glm::ivec3(0), gateSize};
        gate.desc.hingeBox = {glm::ivec3(0, gateSize.y - 1, 0), gateSize};
        gate.desc.pushAxis = 4;
        t.mechanisms.push_back(std::move(gate));

        // 3 the lever on its post: it runs the portcullis.
        const glm::ivec3 leverSize(2, 6, 2);
        TemplateMechanism lever;
        lever.model = model(leverSize, "castle lever", [&](int, int, int) { return m.wood; });
        lever.spawnVoxel = c + S(glm::ivec3(-200, 10, -60));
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
        lever.link = 2;
        t.mechanisms.push_back(std::move(lever));

        // Things to carry and stack: crates against the east wall, barrels beside the keep.
        const auto crate = CrateModel(m, scale);
        const auto at = [&](const glm::ivec3& v) { return world.VoxelToWorld(c + S(v)); };
        for (const glm::ivec3& p : {glm::ivec3(-175, 0, -40), glm::ivec3(-166, 0, -40), glm::ivec3(-157, 0, -40), glm::ivec3(-170, 8, -40),
                                    glm::ivec3(-161, 8, -40), glm::ivec3(-166, 16, -40)})
            t.objects.push_back({crate, at(p)});
        const glm::ivec3 barrelSize(V(0.6), V(0.8), V(0.6));
        const auto barrel = model(barrelSize, "barrel", [&](int x, int, int z) {
            const float dx = static_cast<float>(x) + 0.5f - 0.5f * static_cast<float>(barrelSize.x);
            const float dz = static_cast<float>(z) + 0.5f - 0.5f * static_cast<float>(barrelSize.z);
            return dx * dx + dz * dz <= 0.25f * static_cast<float>(barrelSize.x * barrelSize.x) ? m.wood : uint8_t{0};
        });
        for (const glm::ivec3& p : {glm::ivec3(-185, 0, 25), glm::ivec3(-178, 0, 25), glm::ivec3(-185, 0, 33), glm::ivec3(-178, 0, 33)})
            t.objects.push_back({barrel, at(p)});

        t.spawn = world.VoxelCenter(c + S(glm::ivec3(-240, 0, -160)));
        return t;
    }

    namespace {
        glm::quat QuarterTurns(uint8_t turns) {
            constexpr double kPi = 3.14159265358979323846;
            return glm::angleAxis(static_cast<float>(turns * (kPi / 2.0)), glm::vec3(0.0f, 1.0f, 0.0f));
        }

        glm::vec3 AxisUnit(uint8_t axis) {
            switch (axis) {
                case 0: return {1.0f, 0.0f, 0.0f};
                case 1: return {-1.0f, 0.0f, 0.0f};
                case 2: return {0.0f, 1.0f, 0.0f};
                case 3: return {0.0f, -1.0f, 0.0f};
                case 4: return {0.0f, 0.0f, 1.0f};
                default: return {0.0f, 0.0f, -1.0f};
            }
        }

        /// A template mechanism as a timetable at rest at its initial position (no entity).
        Mechanism TemplateAtRest(const TemplateMechanism& tm) {
            Mechanism m;
            m.desc = tm.desc;
            m.spawnVoxel = tm.spawnVoxel;
            m.quarterTurns = tm.quarterTurns;
            PushSegment(m.track, {0, tm.initialPos, tm.initialPos, 0, 0});
            return m;
        }

        /// The 8 world corners of an original-model voxel box of `m` at `pose`.
        std::array<glm::dvec3, 8> PosedCorners(const MechanismPose& pose, const scene::MechanismBox& box, float voxelSize) {
            std::array<glm::dvec3, 8> out{};
            for (int c = 0; c < 8; ++c) {
                const glm::vec3 local((c & 1) ? box.max.x : box.min.x, (c & 2) ? box.max.y : box.min.y, (c & 4) ? box.max.z : box.min.z);
                out[static_cast<size_t>(c)] = pose.position + glm::dvec3(pose.rotation * (local * voxelSize));
            }
            return out;
        }
    }

    std::vector<scene::Entity> CreateTemplateMechanisms(Simulation& simulation, const RegionTemplate& t) {
        std::string why;
        if (!CheckMechanismAuthoring(t, simulation.World().VoxelSize(), &why)) {
            Log::Error("Mechanisms: template refused: {}", why);
            return {};
        }
        std::vector<scene::Entity> made;
        made.reserve(t.mechanisms.size());
        for (const TemplateMechanism& tm : t.mechanisms) {
            const scene::Entity e = simulation.Scene().CreateVoxelObject({.model = tm.model,
                                                                         .position = glm::vec3(simulation.World().VoxelToWorld(tm.spawnVoxel)),
                                                                         .rotation = QuarterTurns(tm.quarterTurns),
                                                                         .motion = physics::MotionType::Kinematic});
            if (e != scene::kNoEntity &&
                !MakeMechanism(simulation, e, tm.desc, tm.spawnVoxel, tm.quarterTurns, tm.initialPos, simulation.Tick())) {
                simulation.Scene().Destroy(e);
                made.push_back(scene::kNoEntity);
                continue;
            }
            made.push_back(e);
        }
        for (size_t i = 0; i < t.mechanisms.size(); ++i) {
            const int32_t link = t.mechanisms[i].link;
            if (link < 0 || static_cast<size_t>(link) >= made.size() || made[i] == scene::kNoEntity) continue;
            if (Mechanism* m = simulation.Scene().TryGet<Mechanism>(made[i])) m->linked = made[static_cast<size_t>(link)];
        }
        for (size_t i = 0; i < t.mechanisms.size(); ++i) {
            const int32_t door = t.mechanisms[i].barFor;
            if (door < 0 || static_cast<size_t>(door) >= made.size() || made[i] == scene::kNoEntity || made[static_cast<size_t>(door)] == scene::kNoEntity)
                continue;
            simulation.Scene().Registry().emplace_or_replace<DoorBar>(made[static_cast<size_t>(door)], DoorBar{made[i]});
            simulation.Scene().Registry().emplace_or_replace<BarLever>(made[i], BarLever{made[static_cast<size_t>(door)]});
        }
        for (size_t i = 0; i < t.mechanisms.size(); ++i)
            if ((t.mechanisms[i].cauldron || t.mechanisms[i].bell) && made[i] != scene::kNoEntity)
                simulation.Scene().Registry().emplace_or_replace<FreeLever>(made[i]);
        return made;
    }

    bool CheckMechanismAuthoring(const RegionTemplate& t, float voxelSize, std::string* why) {
        const float required = kUseReach + 0.5f;
        for (size_t i = 0; i < t.mechanisms.size(); ++i) {
            const TemplateMechanism& lever = t.mechanisms[i];
            if (lever.desc.kind != MechanismKind::Lever || lever.link < 0) continue;
            if (static_cast<size_t>(lever.link) >= t.mechanisms.size()) {
                if (why) *why = std::format("lever {} links to a missing mechanism {}", i, lever.link);
                return false;
            }
            const TemplateMechanism& gate = t.mechanisms[static_cast<size_t>(lever.link)];
            const Mechanism g = TemplateAtRest(gate);
            const Mechanism l = TemplateAtRest(lever);
            const MechanismPose gPose = PoseAt(g, gate.initialPos, voxelSize);
            const MechanismPose lPose = PoseAt(l, lever.initialPos, voxelSize);

            glm::vec3 n = QuarterTurns(gate.quarterTurns) * AxisUnit(gate.desc.pushAxis);
            n.y = 0.0f;
            if (glm::length(n) < 0.5f) continue;   // a vertical push axis has no outer face to measure from
            n = glm::normalize(n);

            const std::array<glm::dvec3, 8> gCorners = PosedCorners(gPose, gate.desc.blockBox, voxelSize);
            glm::dvec3 cG(0.0);
            for (const glm::dvec3& c : gCorners) cG += c / 8.0;
            double hG = 0.0;
            for (const glm::dvec3& c : gCorners) hG = std::max(hG, std::abs(glm::dot(c - cG, glm::dvec3(n))));

            const std::array<glm::dvec3, 8> lCorners = PosedCorners(lPose, lever.desc.useBox, voxelSize);
            glm::dvec3 cL(0.0);
            for (const glm::dvec3& c : lCorners) cL += c / 8.0;
            const double side = glm::dot(cL - cG, glm::dvec3(n)) >= 0.0 ? 1.0 : -1.0;
            const glm::dvec3 plane = cG - glm::dvec3(n) * (side * hG);
            double nearest = std::numeric_limits<double>::max();
            for (const glm::dvec3& c : lCorners) nearest = std::min(nearest, std::abs(glm::dot(c - plane, glm::dvec3(n))));
            if (nearest < required) {
                if (why) *why = std::format("lever {} reachable through its gate ({:.1f} m < {:.1f} m)", i, nearest, required);
                return false;
            }
        }
        return true;
    }
}
