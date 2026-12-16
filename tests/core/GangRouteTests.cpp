// The smugglers' camps and their trail through the eastern forest (engine/docs/design/enemies.md "[foe-4] as built"): the band and its rules, the same plan on two bakes, and the worn ground with no tree on it.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

import vortex.voxel;

using namespace vortex::voxel;

namespace {
    /// A sawtooth of `period` pixels between -1 and 1, exact on every machine.
    float Wave(int v, int period) {
        const int k = v % period;
        return std::abs(float(k) / float(period) * 4.0f - 2.0f) - 1.0f;
    }

    /// A plain with a village, and east of it a hilly forest; `forestTo` is the forest's last pixel column.
    LandSource Woods(int forestTo = 239) {
        LandSource s;
        s.width = 240;
        s.height = 160;
        s.metresPerPixel = 5.0f;
        s.heights.resize(size_t(s.width) * size_t(s.height));
        s.biomes.resize(s.heights.size());
        s.regions.resize(s.heights.size());
        for (int z = 0; z < s.height; ++z)
            for (int x = 0; x < s.width; ++x) {
                const size_t i = size_t(z) * size_t(s.width) + size_t(x);
                if (z >= 150) {
                    s.heights[i] = -6.0f;
                    s.biomes[i] = uint8_t(LandBiome::Sea);
                    continue;
                }
                const bool forest = x >= 112 && x <= forestTo;
                s.heights[i] = 8.0f + (forest ? 4.0f + 2.5f * Wave(x, 37) + 2.0f * Wave(z, 29) : 0.0f);
                s.biomes[i] = uint8_t(forest ? LandBiome::Forest : LandBiome::Grassland);
                s.regions[i] = forest ? 4 : 2;
            }
        s.starterRegion = 2;
        s.points.push_back({LandPointKind::Village, 400.0f, 400.0f, true});
        return s;
    }

    struct WoodsWorld {
        std::shared_ptr<const LandMap> map;
        LandGeneratorSettings land;
        LandStructures plan;
    };

    WoodsWorld MakeWoods(const LandSource& source) {
        WoodsWorld w;
        w.map = std::make_shared<const LandMap>(BakeLand(source));
        MaterialLibrary library;
        w.land.materials = RegisterDefaultWorldMaterials(library);
        w.land.origin = LandWorldOrigin(*w.map);
        w.plan = PlanLandStructures(*w.map, w.land);
        return w;
    }

    const WoodsWorld& TheWoods() {
        static const WoodsWorld w = MakeWoods(Woods());
        return w;
    }
}

TEST(GangRoutes, TheGroundUnderTheTrailIsThePlansGround) {
    const WoodsWorld& w = TheWoods();
    ASSERT_FALSE(w.plan.smugglers.Empty());
    const LandRelief relief = PlanLandRelief(*w.map, w.land, PlanFort(*w.map, w.land), w.plan);
    const auto off = [&](float x, float z) { return std::abs(LandReliefHeight(*w.map, w.land, relief, x, z) - LandHeight(*w.map, w.land, x, z)); };
    for (const glm::vec3& p : w.plan.smugglers.points) EXPECT_EQ(off(p.x, p.z), 0.0f) << p.x << ", " << p.z;
    for (const SmugglerStop& s : w.plan.smugglers.stops) EXPECT_EQ(off(s.middle.x, s.middle.z), 0.0f) << s.middle.x << ", " << s.middle.z;
    float most = 0.0f;
    for (float z = w.plan.smugglers.min.y; z < w.plan.smugglers.max.y; z += 5.0f)
        for (float x = w.plan.smugglers.min.x; x < w.plan.smugglers.max.x; x += 5.0f) most = std::max(most, off(x, z));
    EXPECT_GT(most, 0.5f);   // the forest round it has relief
}

TEST(GangRoutes, StayInTheEasternBand) {
    const WoodsWorld& w = TheWoods();
    const SmugglerRoute& route = w.plan.smugglers;
    ASSERT_FALSE(route.Empty());
    EXPECT_EQ(CheckSmugglerRoute(*w.map, w.land, w.plan), "");
    size_t camps = 0;
    for (const SmugglerStop& s : route.stops) {
        camps += s.camp ? 1u : 0u;
        EXPECT_NEAR(std::sqrt(s.facing.x * s.facing.x + s.facing.y * s.facing.y), 1.0f, 1.0e-4f);
        ASSERT_LT(s.point, route.points.size());
        EXPECT_EQ(s.at, route.points[s.point]);
        if (!s.camp) continue;
        ASSERT_GE(s.site, 0);
        EXPECT_EQ(w.plan.sites[size_t(s.site)].kind, LandStructureKind::SmugglersCamp);
        const float d = glm::length(glm::vec2(s.at.x - s.middle.x, s.at.z - s.middle.z));
        EXPECT_GT(d, 5.0f) << "the file halts outside the camp's things";
        EXPECT_LT(d, 10.0f);
    }
    EXPECT_GE(camps, 3u);
    EXPECT_EQ(route.stops.size() - camps, 2u) << "two lookouts";
    EXPECT_TRUE(route.stops.front().camp);
    EXPECT_GT(route.Length(), 400.0f);
    EXPECT_LT(route.Length(), 1600.0f);
    for (size_t k = 0; k < route.points.size(); ++k) {
        const glm::vec3 d = route.points[(k + 1) % route.points.size()] - route.points[k];
        EXPECT_LT(glm::length(glm::vec2(d.x, d.z)), 1.6f) << k;
    }
}

TEST(GangRoutes, GoldenHash) {
    const WoodsWorld& w = TheWoods();
    const WoodsWorld again = MakeWoods(Woods());
    uint64_t hash = SmugglerRouteHash(w.plan.smugglers);
    EXPECT_EQ(hash, SmugglerRouteHash(again.plan.smugglers));
    for (const SmugglerStop& s : w.plan.smugglers.stops)
        if (s.camp) hash = hash * 0x100000001b3ull ^ FortPlanHash(w.plan.sites[size_t(s.site)].plan);
    std::printf("Smugglers golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, kLandSmugglersGoldenHash);
}

TEST(GangRoutes, ANarrowForestHasNoGangAndKeepsItsOtherStructures) {
    const WoodsWorld w = MakeWoods(Woods(124));
    EXPECT_TRUE(w.plan.smugglers.Empty());
    EXPECT_FALSE(w.plan.smugglers.OnTrail(0.0f, 0.0f));
    for (const LandStructureSite& s : w.plan.sites) EXPECT_NE(s.kind, LandStructureKind::SmugglersCamp);
}

// The gang walks the trail with its feet on voxels: no trunk, no boulder and no structure stands on it.
TEST(GangRoutes, TheTrailIsClearGround) {
    const WoodsWorld& w = TheWoods();
    const SmugglerRoute& route = w.plan.smugglers;
    ASSERT_FALSE(route.Empty());
    const auto generator = CreateLandGenerator(w.map, w.land);
    const float vs = w.land.voxelSize;
    auto chunk = std::make_unique<Chunk>();
    glm::ivec3 held(INT32_MAX);
    const auto solid = [&](glm::vec3 p) {
        const glm::ivec3 v(glm::floor(p / vs));
        const glm::ivec3 c(v.x >> 5, v.y >> 5, v.z >> 5);
        if (c != held) {
            held = c;
            chunk->Clear();
            const ChunkContent content = generator->Generate(c, *chunk);
            if (content.kind != ChunkKind::Dense) {
                std::fill(std::begin(chunk->ids), std::end(chunk->ids), uint8_t(content.uniformId));
            }
        }
        const glm::ivec3 l = v - c * kChunkSize;
        return chunk->Get(l.x, l.y, l.z) != 0;
    };
    size_t checked = 0;
    for (size_t n = 0; n < route.points.size() * 3; ++n) {
        // The file's middle and its two sides.
        const size_t k = n / 3;
        const glm::vec3 next = route.points[(k + 1) % route.points.size()] - route.points[k];
        const glm::vec2 way = glm::normalize(glm::vec2(next.x, next.z));
        const float side = 0.35f * (float(n % 3) - 1.0f);
        const glm::vec3 p = route.points[k] + glm::vec3(-way.y * side, 0.0f, way.x * side);
        EXPECT_TRUE(route.OnTrail(p.x, p.z));
        bool ground = false;
        for (float y = -1.0f; y <= 0.75f; y += vs) ground = ground || solid(p + glm::vec3(0.0f, y, 0.0f));
        EXPECT_TRUE(ground) << "no ground at " << p.x << " " << p.z;
        for (float y = 1.0f; y <= 2.0f; y += 0.25f) EXPECT_FALSE(solid(p + glm::vec3(0.0f, y, 0.0f))) << "blocked at " << p.x << " " << p.z;
        ++checked;
    }
    EXPECT_GT(checked, 50u);
}
