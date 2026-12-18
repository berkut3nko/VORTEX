// The starter location open on the map from the start (docs/design/map.md "The starter location is open").

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;

using namespace vortex;
using namespace vortex::voxel;

namespace {
    /// A plain (the starter region) with a mountain knoll for Hollowkeep, a ridge to the west, the sea to the south.
    LandSource StarterPlain() {
        LandSource s;
        s.width = 200;
        s.height = 160;
        s.metresPerPixel = 5.0f;
        s.heights.resize(size_t(200) * 160);
        s.biomes.resize(s.heights.size());
        s.regions.resize(s.heights.size());
        for (int z = 0; z < 160; ++z)
            for (int x = 0; x < 200; ++x) {
                const size_t i = size_t(z) * 200 + size_t(x);
                if (z >= 140) {
                    s.heights[i] = -6.0f;
                    s.biomes[i] = uint8_t(LandBiome::Sea);
                    continue;
                }
                if (x < 70) {
                    s.heights[i] = 20.0f + float(std::min(70 - x, 30)) * 3.0f;
                    s.biomes[i] = uint8_t(LandBiome::Mountain);
                    s.regions[i] = 6;
                    continue;
                }
                s.heights[i] = 3.0f + float(x - 70) * 0.02f + float(140 - z) * 0.03f;
                s.biomes[i] = uint8_t(x < 170 ? LandBiome::Grassland : LandBiome::Forest);   // a forest region next to the plain
                s.regions[i] = x < 170 ? 2 : 3;
                const float dx = float(x - 110), dz = float(z - 60);
                const float d = std::sqrt(dx * dx + dz * dz);
                if (d < 18.0f) {
                    s.heights[i] += 32.0f * (1.0f - d / 18.0f) - (dz > 0.0f ? dz * 0.2f : 0.0f);
                    s.biomes[i] = uint8_t(LandBiome::Mountain);
                    s.regions[i] = 6;
                }
            }
        s.starterRegion = 2;
        return s;
    }

    struct StarterWorld {
        std::shared_ptr<const LandMap> map;
        MaterialLibrary materials;
        LandGeneratorSettings land;
        LandStructures structures;
        std::shared_ptr<IWorldGenerator> generator;
        MapExtent extent;
    };

    const StarterWorld& Starter() {
        static const StarterWorld* w = [] {
            auto* out = new StarterWorld;
            out->map = std::make_shared<const LandMap>(BakeLand(StarterPlain()));
            out->land.materials = RegisterDefaultWorldMaterials(out->materials);
            out->land.origin = LandWorldOrigin(*out->map);
            out->structures = PlanLandStructures(*out->map, out->land);
            out->generator = CreateLandGenerator(out->map, out->land);
            out->extent = MapExtentAround(glm::dvec2(LandSpawn(*out->map, out->land)), kMapMaxSide, -48.0f);
            return out;
        }();
        return *w;
    }

    MapSurveyStats OpenStarter(MapBaker& baker, unsigned threads) {
        const StarterWorld& w = Starter();
        JobSystem jobs(threads);
        return baker.OpenStarterArea(w.map, w.land, w.structures, *w.generator, jobs);
    }

    bool InExtent(glm::vec2 metres) {
        const glm::vec2 rel = metres - glm::vec2(Starter().extent.originMetres);
        return rel.x >= 0.0f && rel.y >= 0.0f && rel.x < float(Starter().extent.sizeMetres.x) && rel.y < float(Starter().extent.sizeMetres.y);
    }

    bool CellOpen(const std::vector<glm::ivec2>& cells, glm::vec2 metres) {
        const glm::ivec2 c = glm::ivec2(glm::floor((metres - glm::vec2(Starter().extent.originMetres)) / float(kMapCellMetres)));
        return std::find(cells.begin(), cells.end(), c) != cells.end();
    }
}

TEST(MapStarter, TheAreaHoldsTheRegionTheRoadsAndTheLandmarks) {
    const StarterWorld& w = Starter();
    const std::vector<glm::ivec2> cells = StarterCells(*w.map, w.land, w.extent, &w.structures);
    ASSERT_FALSE(cells.empty());
    ASSERT_TRUE(w.map->site.placed) << "the castle stands outside the region: the landmark part of the rule";
    const std::vector<MapLandmark> marks = LandLandmarks(*w.map, w.land, w.extent, &w.structures);
    ASSERT_GE(marks.size(), 3u);
    const float reach = float((kMapRevealCells - 1) * kMapCellMetres);
    for (const MapLandmark& m : marks)
        for (const glm::vec2 d : {glm::vec2(0, 0), glm::vec2(reach, 0), glm::vec2(-reach, 0), glm::vec2(0, reach), glm::vec2(0, -reach)}) {
            const glm::vec2 at = glm::vec2(m.metres) + d;
            if (InExtent(at)) EXPECT_TRUE(CellOpen(cells, at)) << m.name << " " << d.x << ", " << d.y;
        }
    ASSERT_FALSE(w.map->roads.empty());
    for (const LandRoad& road : w.map->roads)
        for (size_t k = 0; k < road.x.size(); k += 16) {
            const glm::vec2 at = w.land.origin + glm::vec2(road.x[k], road.z[k]);
            if (InExtent(at)) EXPECT_TRUE(CellOpen(cells, at)) << at.x << ", " << at.y;
        }

    // Every open cell lies within the reveal disc of the region, a road or a landmark; the region's own cells are open.
    const auto inRegion = [&](glm::vec2 world) {
        const glm::ivec2 c = glm::ivec2(glm::floor((world - w.land.origin) / w.map->cellSize));
        return c.x >= 0 && c.y >= 0 && c.x < w.map->width && c.y < w.map->height && w.map->regions[w.map->Index(c.x, c.y)] == w.map->starterRegion;
    };
    const float radius = float((kMapRevealCells + 2) * kMapCellMetres);
    for (size_t i = 0; i < cells.size(); i += 37) {
        const glm::vec2 at = glm::vec2(w.extent.originMetres + cells[i] * kMapCellMetres) + 2.0f;
        bool near = false;
        for (float dz = -radius; dz <= radius && !near; dz += 4.0f)
            for (float dx = -radius; dx <= radius && !near; dx += 4.0f) near = dx * dx + dz * dz <= radius * radius && inRegion(at + glm::vec2(dx, dz));
        for (const MapLandmark& m : marks) near = near || glm::length(glm::vec2(m.metres) - at) <= radius;
        for (const LandRoad& road : w.map->roads)
            for (size_t k = 0; k < road.x.size() && !near; ++k) near = glm::length(w.land.origin + glm::vec2(road.x[k], road.z[k]) - at) <= radius;
        EXPECT_TRUE(near) << at.x << ", " << at.y;
    }
    const size_t all = size_t(w.extent.sizeMetres.x / kMapCellMetres) * size_t(w.extent.sizeMetres.y / kMapCellMetres);
    EXPECT_LT(cells.size(), all * 3 / 4) << "the rest of the extent stays unexplored";

    LandMap none = *w.map;
    none.starterRegion = 0;
    EXPECT_TRUE(StarterCells(none, w.land, w.extent, &w.structures).empty());
}

TEST(MapStarter, TheMazeHasItsEntranceAndItsExitOnTheMap) {
    const StarterWorld& w = Starter();
    const std::vector<MapLandmark> marks = LandLandmarks(*w.map, w.land, w.extent, &w.structures);
    int mazes = 0;
    for (const LandStructureSite& site : w.structures.sites) {
        if (site.kind != LandStructureKind::MineMaze) continue;
        ++mazes;
        const MineMaze maze = MineMazeOf(site);
        const auto find = [&](const char* name, MapLandmarkKind kind, glm::vec3 at) {
            const glm::ivec2 metres(static_cast<int>(std::floor(at.x)), static_cast<int>(std::floor(at.z)));
            const bool found = std::any_of(marks.begin(), marks.end(), [&](const MapLandmark& m) { return m.name == name && m.kind == kind && m.metres == metres; });
            EXPECT_TRUE(found) << name << " at " << metres.x << ", " << metres.y;
        };
        find("MAZE", MapLandmarkKind::Dungeon, maze.entrance);
        find("MAZE EXIT", MapLandmarkKind::Site, maze.exit);
    }
    EXPECT_EQ(mazes, 1) << "the first map has one goblin mine and one maze under it";
}

TEST(MapStarter, EveryStarterTexelIsKnownAndTheRestStaysBlank) {
    const StarterWorld& w = Starter();
    MapBaker baker;
    ASSERT_TRUE(baker.Start(w.extent, w.materials, w.land.materials));
    const MapSurveyStats s = OpenStarter(baker, 3);
    EXPECT_GT(s.starterCells, 0u);
    EXPECT_EQ(s.unknown, 0u);
    EXPECT_EQ(s.texels, s.starterCells * uint32_t(kMapCellMetres * kMapCellMetres));
    EXPECT_GT(s.builtColumns, 0u);
    EXPECT_EQ(baker.Explored().Count(), s.starterCells);
    EXPECT_EQ(baker.Stats().KnownTexels(baker.Image()), s.texels);
    RecordProperty("survey_ms", std::to_string(s.ms));

    // Open water is water: the sea, a lake or a river at its level, where no deck, reed or rock stands in it.
    uint32_t deep = 0, water = 0;
    for (int z = 0; z < baker.Image().Height(); ++z)
        for (int x = 0; x < baker.Image().Width(); ++x) {
            const MapTexel t = UnpackMapTexel(baker.Image().Texel(x, z));
            const glm::vec2 at = glm::vec2(w.extent.originMetres) + glm::vec2(float(x), float(z)) + 0.5f;
            const float level = t.known ? LandWaterLevel(*w.map, w.land, at.x, at.y) : kNoLandWater;
            if (level <= kNoLandWater || level - LandHeight(*w.map, w.land, at.x, at.y) < 1.0f) continue;
            ++deep;
            water += t.id == w.land.materials.water && std::abs(float(t.heightDm) * 0.1f - 48.0f - level) < 0.2f ? 1u : 0u;
        }
    std::printf("water: %u of %u texels over a bed 1 m deep\n", water, deep);
    EXPECT_GE(water, deep * 95 / 100);

    // Another voxel size of the world.
    LandGeneratorSettings tenth = w.land;
    tenth.voxelSize = 0.1f;
    const LandStructures tenthStructures = PlanLandStructures(*w.map, tenth);
    MapBaker fine;
    ASSERT_TRUE(fine.Start(w.extent, w.materials, w.land.materials));
    JobSystem jobs(3);
    EXPECT_EQ(fine.OpenStarterArea(w.map, tenth, tenthStructures, *CreateLandGenerator(w.map, tenth), jobs).unknown, 0u);

    // The same words whatever the thread count.
    MapBaker one;
    ASSERT_TRUE(one.Start(w.extent, w.materials, w.land.materials));
    OpenStarter(one, 1);
    EXPECT_TRUE(std::ranges::equal(baker.Image().Words(), one.Image().Words()));
}

TEST(MapStarter, TheSurveyAgreesWithTheBakeThatReplacesIt) {
    const StarterWorld& w = Starter();
    ChunkStore store(8192);
    JobSystem jobs(3);
    WorldConfig config;
    config.voxelSize = w.land.voxelSize;
    config.windowSize = {24, 8, 24};
    config.fullHeight = true;
    // The village (structures), the castle's site (the fort's records and its rock), the forest's edge (trees).
    const glm::vec2 village = LandSpawn(*w.map, w.land), castle = w.land.origin + glm::vec2(w.map->site.x, w.map->site.z);
    const glm::vec2 forest = w.land.origin + glm::vec2(173.0f, 90.0f) * 5.0f;
    for (const glm::vec2 middle : {village, castle, forest}) {
        SCOPED_TRACE(middle == village ? "village" : middle == castle ? "castle" : "forest");
        MapBaker survey;
        ASSERT_TRUE(survey.Start(w.extent, w.materials, w.land.materials));
        OpenStarter(survey, 3);
        World world(config, store, jobs, w.generator, &w.materials);
        world.LoadBlocking(glm::dvec3(middle.x, LandHeight(*w.map, w.land, middle.x, middle.y), middle.y));
        const std::vector<uint32_t> before(survey.Image().Words().begin(), survey.Image().Words().end());
        for (int i = 0; i < 2000; ++i) {
            const uint64_t baked = survey.Stats().columnsBaked;
            survey.Update(world, glm::dvec2(middle));
            if (survey.Stats().columnsBaked == baked) break;
        }
        ASSERT_GE(survey.Stats().columnsBaked, 500u);
        MapBaker fresh;   // the bake alone, every texel explored
        ASSERT_TRUE(fresh.Start(w.extent, w.materials, w.land.materials));
        fresh.RevealAll();
        for (int i = 0; i < 2000; ++i) {
            const uint64_t baked = fresh.Stats().columnsBaked;
            fresh.Update(world, glm::dvec2(middle));
            if (fresh.Stats().columnsBaked == baked) break;
        }
        // The world has a crown within 3 m: its ragged edge differs at another voxel size.
        const auto crown = [&](int x, int z) {
            for (int dz = -3; dz <= 3; ++dz)
                for (int dx = -3; dx <= 3; ++dx) {
                    const int tx = std::clamp(x + dx, 0, fresh.Image().Width() - 1), tz = std::clamp(z + dz, 0, fresh.Image().Height() - 1);
                    const MapTexel t = UnpackMapTexel(fresh.Image().Texel(tx, tz));
                    if (t.known && t.id == w.land.materials.leaves) return true;
                }
            return false;
        };
        uint32_t texels = 0, height = 0, cls = 0, built = 0, builtSame = 0, nearBuilt = 0, falseTrees = 0;
        for (int z = 0; z < survey.Image().Height(); ++z)
            for (int x = 0; x < survey.Image().Width(); ++x) {
                const MapTexel baked = UnpackMapTexel(fresh.Image().Texel(x, z));
                if (!baked.known || !survey.Explored().Test(x / kMapCellMetres, z / kMapCellMetres)) continue;
                EXPECT_EQ(survey.Image().Texel(x, z), fresh.Image().Texel(x, z)) << "the bake replaces the survey";
                const MapTexel guess = UnpackMapTexel(before[kMapTexelWord + size_t(x) + size_t(z) * size_t(survey.Image().Width())]);
                const MapClass want = MapClassOf(w.materials, w.land.materials, baked.id);
                const bool same = MapClassOf(w.materials, w.land.materials, guess.id) == want;
                ++texels;
                height += std::abs(int(guess.heightDm) - int(baked.heightDm)) <= 3 ? 1u : 0u;
                cls += same ? 1u : 0u;
                const glm::vec2 at = glm::vec2(w.extent.originMetres) + glm::vec2(float(x), float(z)) + 0.5f;
                if (NearLandStructure(w.structures, w.land.voxelSize, at.x, at.y, 8.0f)) {
                    ++nearBuilt;
                    falseTrees += int(guess.heightDm) > int(baked.heightDm) + 15 && !crown(x, z) ? 1u : 0u;
                }
                if (want == MapClass::Built) {
                    ++built;
                    builtSame += same ? 1u : 0u;
                }
            }
        std::printf("survey against the bake: %u texels, height %.1f %%, class %.1f %%, built %u of %u\n", texels, 100.0 * height / texels,
                    100.0 * cls / texels, builtSame, built);
        ASSERT_GT(texels, 5000u);
        std::printf("  near structures: %u texels, %u with something that the world does not have\n", nearBuilt, falseTrees);
        EXPECT_EQ(falseTrees, 0u) << "the world keeps its trees away from buildings";
        EXPECT_GE(cls, texels * 90 / 100);
        if (middle == forest) continue;   // a canopy is ragged at another voxel size: its heights differ
        EXPECT_GE(height, texels * 90 / 100);
        EXPECT_GT(built, 100u);
        EXPECT_GE(builtSame, built * 90 / 100);
    }
}

TEST(MapStarter, ALoadedExploredFileIsDrawnAtTheStart) {
    const StarterWorld& w = Starter();
    MapBaker walked;
    ASSERT_TRUE(walked.Start(w.extent, w.materials, w.land.materials));
    const glm::dvec2 corner(w.extent.originMetres + glm::ivec2(40));
    walked.Reveal(corner);
    ASSERT_FALSE(CellOpen(StarterCells(*w.map, w.land, w.extent, &w.structures), glm::vec2(corner))) << "a place outside the starter location";

    MapBaker baker;
    ASSERT_TRUE(baker.Start(w.extent, w.materials, w.land.materials));
    ASSERT_TRUE(baker.Explored().Decode(walked.Explored().Encode()));
    baker.ApplyExplored();
    const MapSurveyStats s = OpenStarter(baker, 3);
    EXPECT_EQ(baker.Explored().Count(), s.starterCells + walked.Explored().Count()) << "the union";
    const MapTexel t = UnpackMapTexel(baker.Image().Texel(40, 40));
    EXPECT_TRUE(t.known);
    EXPECT_TRUE(t.explored);
}
