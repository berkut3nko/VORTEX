// Lasting effect sites (fx-budget.md "Lasting sites"): the presentation set of burning, hot, frosted and smouldering
// voxels, its capacity, its nearest-first and cluster selections, and the spawn budget helpers.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

import vortex.fx;

using vortex::fx::EffectSites;
using vortex::fx::PickByWeight;
using vortex::fx::Site;
using vortex::fx::SiteBit;
using vortex::fx::SiteCluster;
using vortex::fx::SiteKey;
using vortex::fx::SiteKind;
using vortex::fx::SiteVoxel;
using vortex::fx::TakeSpawns;

namespace {
    constexpr uint32_t kAll = ~0u;
}

TEST(EffectSites, KeyRoundTripsNegativeAndLargeVoxels) {
    for (const glm::ivec3 v : {glm::ivec3(0), glm::ivec3(-1, -400, 7), glm::ivec3(1000000, -1000000, 12345)})
        EXPECT_EQ(SiteVoxel(SiteKey(v)), v);
}

TEST(EffectSites, SetReplacesAndNoneErases) {
    EffectSites sites(8);
    EXPECT_TRUE(sites.Set({1, 2, 3}, SiteKind::Flame, 200));
    EXPECT_TRUE(sites.Set({1, 2, 3}, SiteKind::Frost));
    EXPECT_EQ(sites.Size(), 1u);
    EXPECT_EQ(sites.KindAt({1, 2, 3}), SiteKind::Frost);
    EXPECT_EQ(sites.Count(SiteKind::Flame), 0u);
    EXPECT_EQ(sites.Count(SiteKind::Frost), 1u);
    EXPECT_TRUE(sites.Set({1, 2, 3}, SiteKind::None));
    EXPECT_EQ(sites.Size(), 0u);
    EXPECT_EQ(sites.Count(SiteKind::Frost), 0u);
}

TEST(EffectSites, AFullSetRefusesNewSitesAndKeepsTheOld) {
    EffectSites sites(2);
    EXPECT_TRUE(sites.Set({0, 0, 0}, SiteKind::Flame));
    EXPECT_TRUE(sites.Set({1, 0, 0}, SiteKind::Flame));
    EXPECT_FALSE(sites.Set({2, 0, 0}, SiteKind::Flame));
    EXPECT_EQ(sites.Refused(), 1u);
    EXPECT_EQ(sites.Size(), 2u);
    EXPECT_EQ(sites.KindAt({0, 0, 0}), SiteKind::Flame);
    // A site already held can still change its look when the set is full.
    EXPECT_TRUE(sites.Set({1, 0, 0}, SiteKind::Smoulder));
}

TEST(EffectSites, ExpiryRemovesOnlyTimedSites) {
    EffectSites sites(8);
    sites.Set({0, 0, 0}, SiteKind::Smoulder, 255, 2.0);
    sites.Set({1, 0, 0}, SiteKind::Smoulder, 255, 5.0);
    sites.Set({2, 0, 0}, SiteKind::Flame);
    sites.Expire(2.0);
    EXPECT_EQ(sites.KindAt({0, 0, 0}), SiteKind::None);
    EXPECT_EQ(sites.KindAt({1, 0, 0}), SiteKind::Smoulder);
    EXPECT_EQ(sites.KindAt({2, 0, 0}), SiteKind::Flame);
    sites.Expire(100.0);
    EXPECT_EQ(sites.Size(), 1u);
}

TEST(EffectSites, ASiteSetAgainKeepsOnlyItsNewExpiry) {
    EffectSites sites(4);
    sites.Set({0, 0, 0}, SiteKind::Smoulder, 255, 2.0);
    sites.Set({0, 0, 0}, SiteKind::Flame);              // burning again: no expiry
    sites.Set({1, 0, 0}, SiteKind::Smoulder, 255, 2.0);
    sites.Set({1, 0, 0}, SiteKind::Smoulder, 255, 6.0); // smouldering for longer
    sites.Expire(3.0);
    EXPECT_EQ(sites.KindAt({0, 0, 0}), SiteKind::Flame);
    EXPECT_EQ(sites.KindAt({1, 0, 0}), SiteKind::Smoulder);
    // Many replacements outgrow the queue (twice the capacity) and rebuild it from the live expiries.
    for (int i = 0; i < 40; ++i) sites.Set({2, 0, 0}, SiteKind::Smoulder, 255, 10.0 + i);
    EXPECT_EQ(sites.KindAt({1, 0, 0}), SiteKind::Smoulder);
    sites.Expire(6.0);
    EXPECT_EQ(sites.KindAt({1, 0, 0}), SiteKind::None);
    sites.Expire(48.0);
    EXPECT_EQ(sites.KindAt({2, 0, 0}), SiteKind::Smoulder);
    sites.Expire(49.0);
    EXPECT_EQ(sites.KindAt({2, 0, 0}), SiteKind::None);
    EXPECT_EQ(sites.Size(), 1u);
}

TEST(EffectSites, NearestIsNearestFirstWithinTheRadiusAndKinds) {
    EffectSites sites(64);
    sites.Set({10, 0, 0}, SiteKind::Flame);
    sites.Set({3, 0, 0}, SiteKind::Flame);
    sites.Set({0, 3, 0}, SiteKind::Flame);   // as near as (3, 0, 0): the key (y first) puts it after
    sites.Set({1, 0, 0}, SiteKind::Frost);
    sites.Set({50, 0, 0}, SiteKind::Flame);  // outside the radius
    std::vector<Site> out;
    sites.Nearest({0, 0, 0}, 20, SiteBit(SiteKind::Flame), 8, out);
    ASSERT_EQ(out.size(), 3u);
    EXPECT_EQ(out[0].voxel, glm::ivec3(3, 0, 0));
    EXPECT_EQ(out[1].voxel, glm::ivec3(0, 3, 0));
    EXPECT_EQ(out[2].voxel, glm::ivec3(10, 0, 0));
    sites.Nearest({0, 0, 0}, 20, kAll, 2, out);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(out[0].voxel, glm::ivec3(1, 0, 0));
    EXPECT_EQ(out[0].kind, SiteKind::Frost);
}

TEST(EffectSites, NearestIsIndependentOfInsertionOrder) {
    EffectSites a(64), b(64);
    std::vector<glm::ivec3> voxels;
    for (int i = 0; i < 20; ++i) voxels.push_back({(i * 7) % 5 - 2, (i * 3) % 4 - 2, (i * 11) % 6 - 3});
    for (const glm::ivec3& v : voxels) a.Set(v, SiteKind::Flame);
    for (auto it = voxels.rbegin(); it != voxels.rend(); ++it) b.Set(*it, SiteKind::Flame);
    std::vector<Site> oa, ob;
    a.Nearest({0, 0, 0}, 10, kAll, 7, oa);
    b.Nearest({0, 0, 0}, 10, kAll, 7, ob);
    ASSERT_EQ(oa.size(), ob.size());
    for (size_t i = 0; i < oa.size(); ++i) EXPECT_EQ(oa[i].voxel, ob[i].voxel);
}

TEST(EffectSites, ClustersGroupByCubeLargestFirst) {
    EffectSites sites(256);
    // Cube (0, 0, 0) of 16 voxels: 5 sites, the highest at row 9. Cube (1, 0, 0): 2 sites. Cube (-1, 0, 0): 1 site.
    for (int i = 0; i < 5; ++i) sites.Set({i, 2 * i + 1, 3}, SiteKind::Flame, 100);
    sites.Set({16, 0, 0}, SiteKind::Pitch, 50);
    sites.Set({20, 1, 0}, SiteKind::Flame, 50);
    sites.Set({-1, 0, 0}, SiteKind::Flame, 10);
    sites.Set({2, 2, 2}, SiteKind::Frost);   // not asked for
    std::vector<SiteCluster> out;
    sites.Clusters({0, 0, 0}, 100, SiteBit(SiteKind::Flame) | SiteBit(SiteKind::Pitch), 16, 8, out);
    ASSERT_EQ(out.size(), 3u);
    EXPECT_EQ(out[0].cell, glm::ivec3(0, 0, 0));
    EXPECT_EQ(out[0].count, 5u);
    EXPECT_EQ(out[0].heat, 500u);
    EXPECT_EQ(out[0].top, 9);
    EXPECT_DOUBLE_EQ(out[0].centre.x, 2.5);
    EXPECT_EQ(out[1].cell, glm::ivec3(1, 0, 0));
    EXPECT_EQ(out[1].count, 2u);
    EXPECT_EQ(out[2].cell, glm::ivec3(-1, 0, 0));
    sites.Clusters({0, 0, 0}, 100, SiteBit(SiteKind::Flame) | SiteBit(SiteKind::Pitch), 16, 1, out);
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].count, 5u);
}

TEST(EffectSites, TakeSpawnsCarriesTheFractionAndDropsAboveTheCap) {
    float carry = 0.0f;
    uint32_t total = 0;
    for (int i = 0; i < 60; ++i) total += TakeSpawns(carry, 30.0f, 1.0f / 60.0f, 100);
    EXPECT_NEAR(static_cast<double>(total), 30.0, 1.0);
    carry = 0.5f;
    EXPECT_EQ(TakeSpawns(carry, 1000.0f, 1.0f, 40), 40u);   // a slow frame does not burst past the cap
    EXPECT_EQ(carry, 0.0f);
    EXPECT_EQ(TakeSpawns(carry, 0.0f, 1.0f, 40), 0u);
}

TEST(EffectSites, PickByWeightFollowsTheWeights) {
    std::vector<uint32_t> out;
    const std::vector<float> weights{1.0f, 0.0f, 3.0f, -1.0f};
    PickByWeight(weights, 8, 0.5f, out);
    ASSERT_EQ(out.size(), 8u);
    uint32_t picks[4]{};
    for (const uint32_t i : out) ++picks[i];
    EXPECT_EQ(picks[0], 2u);
    EXPECT_EQ(picks[1], 0u);
    EXPECT_EQ(picks[2], 6u);
    EXPECT_EQ(picks[3], 0u);
    for (size_t i = 1; i < out.size(); ++i) EXPECT_LE(out[i - 1], out[i]);
    PickByWeight(std::vector<float>{0.0f, 0.0f}, 4, 0.0f, out);
    EXPECT_TRUE(out.empty());
}
