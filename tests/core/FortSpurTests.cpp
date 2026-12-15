// Hollowkeep on its spur (docs/design/castle-siege.md "The castle on its hill"): the whole castle climbs the hill in
// terraces, no terrace is a platform on the plain, and a player walks from the road through every terrace to the keep.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

import vortex.voxel;

using namespace vortex::voxel;

namespace {
    constexpr float kFoot = 520.0f, kHead = 350.0f;   // the spur's lower and upper end (map metres, east)

    /// A plain with a spur that climbs west out of it, 0.45 m a metre, to a mountain; the sea in the south.
    LandSource SpurLand() {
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
                const float mx = 5.0f * float(x), across = std::abs(5.0f * float(z) - 300.0f);
                const float plain = 5.0f + float(140 - z) * 0.03f;
                const float crest = std::min(kFoot - mx, kFoot - kHead) * 0.45f - across * 0.25f;
                const float hill = std::max(crest, mx < 330.0f ? std::min(330.0f - mx, 150.0f) * 0.6f : 0.0f);
                s.heights[i] = plain + std::max(hill, 0.0f);
                s.biomes[i] = uint8_t(hill > 0.0f ? LandBiome::Mountain : LandBiome::Grassland);
                s.regions[i] = hill > 0.0f ? 6 : 2;
            }
        s.starterRegion = 2;
        s.points.push_back({LandPointKind::Castle, kFoot - 50.0f, 300.0f, true});
        return s;
    }

    const BenchResult& SpurBench() {
        static const BenchResult result = [] {
            BenchOptions options;
            options.world = std::make_shared<const LandMap>(BakeLand(SpurLand()));
            options.threads = 2;
            BenchStructure fort;
            BenchTerrain site;
            std::string error;
            EXPECT_TRUE(ParseBenchStructure("fort", fort, error)) << error;
            EXPECT_TRUE(ParseBenchTerrain("site", site, error)) << error;
            return RunStructureBench(fort, site, options);
        }();
        return result;
    }

    float Natural(const BenchResult& b, float x, float z) {
        const glm::vec2 o = b.land.origin;
        return LandCoarseHeight(*b.map, x - o.x, z - o.y) + LandFineDelta(*b.map, x - o.x, z - o.y);
    }

    bool Inside(const FortRecord& r, float x, float z) {
        bool in = false;
        for (size_t i = 0, j = r.points.size() - 1; i < r.points.size(); j = i++) {
            const glm::vec3 a = r.points[i], b = r.points[j];
            if ((a.y > z) != (b.y > z) && x < (b.x - a.x) * (z - a.y) / (b.y - a.y) + a.x) in = !in;
        }
        return in;
    }
}

TEST(FortSpur, TheGateFacesDownTheSpurAndTheKeepStandsHighest) {
    const BenchResult& b = SpurBench();
    ASSERT_TRUE(b.error.empty()) << b.error;
    const FortPlan& p = b.plan;
    EXPECT_GT(p.axis.x, 0.7f) << "the spur falls to the east";
    EXPECT_LT(p.gateGround, p.keepGround - 18.0f);
    ASSERT_EQ(p.levels.size(), 7u);
    for (size_t i = 1; i < p.levels.size(); ++i) EXPECT_GE(p.levels[i] - p.levels[i - 1], 3.0f);
    EXPECT_FLOAT_EQ(p.keepGround, p.base + p.levels.back());
}

// The rebuild's reason: one wide flat floor with a tower on it, beside a cut in the mountain.
TEST(FortSpur, NoTerraceIsAPlatformAndEachFollowsItsGround) {
    const BenchResult& b = SpurBench();
    ASSERT_TRUE(b.error.empty()) << b.error;
    size_t terraces = 0;
    for (const FortRecord& r : b.plan.records) {
        if (r.shape != FortShape::Crag) continue;
        ++terraces;
        glm::vec2 lo(1.0e30f), hi(-1.0e30f);
        for (const glm::vec3& q : r.points) {
            lo = glm::min(lo, glm::vec2(q.x, q.y));
            hi = glm::max(hi, glm::vec2(q.x, q.y));
        }
        int area = 0;
        float moved = 0.0f;
        for (float z = lo.y; z < hi.y; z += 1.0f)
            for (float x = lo.x; x < hi.x; x += 1.0f)
                if (Inside(r, x, z)) {
                    ++area;
                    moved += std::abs(Natural(b, x, z) - r.hi);
                }
        EXPECT_GT(area, 250) << "terrace " << terraces;
        EXPECT_LT(area, 1300) << "terrace " << terraces;
        EXPECT_LT(moved / float(std::max(area, 1)), 4.0f) << "terrace " << terraces << ": mean metres cut or filled";
    }
    EXPECT_EQ(terraces, b.plan.levels.size());
}

TEST(FortSpur, APlayerWalksFromTheRoadToTheKeepThroughEveryTerrace) {
    const BenchResult& b = SpurBench();
    ASSERT_TRUE(b.error.empty()) << b.error;
    EXPECT_GE(b.plan.walkTargets.size(), 10u);
    EXPECT_EQ(b.counts[size_t(BenchCheck::Reach)], 0u);
    for (const BenchDefect& d : b.defects)
        if (d.check == BenchCheck::Reach) ADD_FAILURE() << d.what << " at " << d.at.x << ", " << d.at.y << ", " << d.at.z;
}

TEST(FortSpur, TheCurtainsWalksRiseAtMostOneInTwo) {
    const BenchResult& b = SpurBench();
    ASSERT_TRUE(b.error.empty()) << b.error;
    int runs = 0;
    for (const FortRecord& r : b.plan.records) {
        if (r.shape != FortShape::Wall || (r.part != FortPart::Curtain && r.part != FortPart::KeepWall)) continue;
        ++runs;
        const float sloped = glm::length(r.b - r.a) - r.flatA - r.flatB;
        EXPECT_LE(std::abs(r.hi - r.lo), 0.5f * sloped + 0.5f);
    }
    EXPECT_EQ(runs, 14);
}
