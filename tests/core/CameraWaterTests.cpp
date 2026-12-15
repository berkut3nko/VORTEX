// water.md "The view under water": the rays that pass through the camera's water and the camera's state at the surface.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;

using namespace vortex;
using namespace vortex::voxel;

namespace {
    constexpr int kGround = 40;          // voxels with y < 40 are solid
    constexpr uint8_t kSurface = 2;
    constexpr uint8_t kRock = 3;
    constexpr uint8_t kWater = 9;
    constexpr uint8_t kLava = 10;
    constexpr float kVoxel = 0.125f;

    // A flat world with a basin of water 40 voxels deep over 80 x 80: it holds dense and uniform chunks of water.
    struct Basin {
        explicit Basin(bool fill = true) : store(1024), jobs(3) {
            WorldConfig config;
            config.voxelSize = kVoxel;
            config.windowSize = {8, 8, 8};
            Material water;
            water.flags = MaterialFlag_Liquid | MaterialFlag_Indestructible;
            Material lava = water;
            lava.emissive = 6.0f;
            materials.Set(kWorldPalette, kSurface, Material{}, "surface");
            materials.Set(kWorldPalette, kRock, Material{}, "rock");
            materials.Set(kWorldPalette, kWater, water, "water");
            materials.Set(kWorldPalette, kLava, lava, "lava");
            world = std::make_unique<World>(config, store, jobs, CreateFlatGenerator(kGround, kSurface, kRock), &materials);
            world->LoadBlocking(glm::dvec3(0.0, 5.0, 0.0));
            world->FillBox(glm::ivec3(-40, kGround - 40, -40), glm::ivec3(40, kGround, 40), fill ? kWater : uint8_t{0});
            world->FillBox(glm::ivec3(-12, kGround - 40, -12), glm::ivec3(-8, kGround - 4, -8), kRock);   // a pillar under water
        }
        glm::dvec3 At(double x, double voxelsUnder, double z) const { return {x, (kGround - voxelsUnder) * static_cast<double>(kVoxel), z}; }
        glm::vec3 Local(const glm::dvec3& p) const { return glm::vec3(p - world->WindowOrigin()); }
        ChunkStore store;
        JobSystem jobs;
        MaterialLibrary materials;
        std::unique_ptr<World> world;
    };

    glm::vec3 Direction(Rng& rng) {
        for (;;) {
            const glm::vec3 d(rng.Range(-1.0f, 1.0f), rng.Range(-1.0f, 1.0f), rng.Range(-1.0f, 1.0f));
            const float l = glm::length(d);
            if (l > 0.1f && l <= 1.0f) return d / l;
        }
    }
}

TEST(Trace, SkipIdSeesThroughTheCamerasWater) {
    Basin wet, dry(false);
    Rng rng(11);
    int bed = 0, sky = 0;
    TraceScene through = wet.world->MakeTraceScene();
    through.skipId = kWater;
    for (int i = 0; i < 4000; ++i) {
        const glm::vec3 origin = wet.Local(wet.At(rng.Range(-3.5f, 3.5f), rng.Range(0.5f, 35.5f), rng.Range(-3.5f, 3.5f)));
        const glm::vec3 dir = Direction(rng);
        const RayHit got = TraceWorld(through, origin, dir, 0.0f, 60.0f);
        const RayHit want = TraceWorld(dry.world->MakeTraceScene(), origin, dir, 0.0f, 60.0f);
        ASSERT_EQ(got.hit, want.hit) << i;
        if (!want.hit) {
            ++sky;
            continue;
        }
        ++bed;
        EXPECT_EQ(got.voxel, want.voxel) << i;
        EXPECT_EQ(got.material, want.material) << i;
        EXPECT_NEAR(got.t, want.t, 1.0e-3f) << i;
    }
    EXPECT_GT(bed, 1000);
    EXPECT_GT(sky, 500);
}

TEST(Trace, LiquidRayEndsAtTheBedOrAtTheSurface) {
    Basin wet, dry(false);
    Rng rng(12);
    int bed = 0, surface = 0;
    const double top = kGround * static_cast<double>(kVoxel);
    for (int i = 0; i < 4000; ++i) {
        const glm::dvec3 eye = wet.At(rng.Range(-3.5f, 3.5f), rng.Range(0.5f, 35.5f), rng.Range(-3.5f, 3.5f));
        if (wet.world->GetVoxel(wet.world->WorldToVoxel(eye)) != kWater) continue;
        const glm::vec3 dir = Direction(rng);
        const RayHit got = TraceLiquid(wet.world->MakeTraceScene(), wet.Local(eye), dir, 60.0f, kWater);
        const RayHit want = TraceWorld(dry.world->MakeTraceScene(), wet.Local(eye), dir, 0.0f, 60.0f);
        ASSERT_TRUE(got.hit) << i;
        const float toSurface = dir.y > 0.0f ? static_cast<float>(top - eye.y) / dir.y : 1.0e9f;
        if (want.hit && want.t < toSurface - 1.0e-3f) {
            ++bed;
            EXPECT_EQ(got.voxel, want.voxel) << i;
            EXPECT_EQ(got.material, want.material) << i;
            EXPECT_EQ(got.normal, want.normal) << i;
            EXPECT_NEAR(got.t, want.t, 1.0e-3f) << i;
        } else if (!want.hit || want.t > toSurface + 1.0e-3f) {
            ++surface;
            EXPECT_EQ(got.material, kWater) << i;
            EXPECT_EQ(got.voxel.y, kGround - 1) << i;
            EXPECT_EQ(got.normal, glm::vec3(0.0f, -1.0f, 0.0f)) << i;
            EXPECT_NEAR(got.t, toSurface, 1.0e-3f) << i;
            EXPECT_EQ(wet.world->GetVoxel(got.voxel), kWater) << i;
        }
    }
    EXPECT_GT(bed, 1000);
    EXPECT_GT(surface, 500);
    // The far end of the view: still in the water.
    EXPECT_FALSE(TraceLiquid(wet.world->MakeTraceScene(), wet.Local(wet.At(0.0, 20.0, 0.0)), glm::vec3(1.0f, 0.0f, 0.0f), 2.0f, kWater).hit);
}

TEST(Trace, LiquidMasksAgreeWithTheVoxels) {
    auto chunk = std::make_unique<Chunk>();
    Rng rng(13);
    for (int z = 0; z < kChunkSize; ++z)
        for (int y = 0; y < kChunkSize; ++y)
            for (int x = 0; x < kChunkSize; ++x) chunk->Set(x, y, z, y < 10 ? kRock : y < 26 ? kWater : uint8_t{0});
    for (int i = 0; i < 40; ++i) {
        const auto at = [&] { return static_cast<int>(rng.Range(0.0f, 31.99f)); };
        const int x = at(), y = at(), z = at();
        chunk->Set(x, y, z, i % 4 == 0 ? uint8_t{0} : i % 4 == 1 ? kLava : i % 4 == 2 ? kWater : uint8_t{137});
    }
    const LiquidMasks got = BuildLiquidMasks(*chunk, kWater);
    LiquidMasks want;
    const auto scan = [&](int x0, int y0, int z0, int size, bool& other, bool& full) {
        other = false, full = true;
        for (int z = z0; z < z0 + size; ++z)
            for (int y = y0; y < y0 + size; ++y)
                for (int x = x0; x < x0 + size; ++x) {
                    const uint8_t id = chunk->Get(x, y, z);
                    other |= id != 0 && id != kWater;
                    full &= id == kWater;
                }
    };
    for (int i = 0; i < 512; ++i) {
        bool other, full;
        scan((i & 7) * 4, ((i >> 3) & 7) * 4, (i >> 6) * 4, 4, other, full);
        want.otherBlocks[i >> 6] |= static_cast<uint64_t>(other) << (i & 63);
        want.fullBlocks[i >> 6] |= static_cast<uint64_t>(full) << (i & 63);
    }
    for (int i = 0; i < 64; ++i) {
        bool other, full;
        scan((i & 3) * 8, ((i >> 2) & 3) * 8, (i >> 4) * 8, 8, other, full);
        want.otherCells |= static_cast<uint64_t>(other) << i;
        want.fullCells |= static_cast<uint64_t>(full) << i;
    }
    EXPECT_TRUE(got == want);
    EXPECT_NE(got.fullCells, 0u);
    const LiquidMasks none = BuildLiquidMasks(*chunk, 0);
    EXPECT_EQ(none.otherCells, chunk->occ.cellMask);
    EXPECT_EQ(none.fullCells, 0u);
}

TEST(Trace, LiquidMasksChangeNoHitAndSaveMostSteps) {
    Basin b;
    b.world->FillBox(glm::ivec3(10, kGround - 30, 3), glm::ivec3(11, kGround - 29, 20), kRock);   // a thin rod in the water
    const TraceScene plain = b.world->MakeTraceScene();
    std::vector<LiquidMasks> masks(b.store.Capacity());
    for (uint32_t slot = 0; slot < b.store.Capacity(); ++slot)
        if (const Chunk* chunk = b.store.TryGet(slot)) masks[slot] = BuildLiquidMasks(*chunk, kWater);
    TraceScene fast = plain;
    fast.liquidMasks = masks.data();
    const auto same = [](const RayHit& a, const RayHit& c, int i) {
        ASSERT_EQ(a.hit, c.hit) << i;
        if (!a.hit) return;
        EXPECT_EQ(a.voxel, c.voxel) << i;
        EXPECT_EQ(a.material, c.material) << i;
        EXPECT_EQ(a.normal, c.normal) << i;
        EXPECT_NEAR(a.t, c.t, 1.0e-3f) << i;
    };
    Rng rng(14);
    int64_t slow = 0, quick = 0;
    for (int i = 0; i < 6000; ++i) {
        const glm::vec3 from = b.Local(b.At(rng.Range(-3.5f, 3.5f), rng.Range(0.5f, 35.5f), rng.Range(-3.5f, 3.5f)));
        const glm::vec3 dir = Direction(rng);
        TraceScene seen = plain, seenFast = fast;
        seen.skipId = seenFast.skipId = kWater;
        const RayHit a = TraceWorld(seen, from, dir, 0.0f, 60.0f), c = TraceWorld(seenFast, from, dir, 0.0f, 60.0f);
        same(a, c, i);
        const RayHit d = TraceLiquid(plain, from, dir, 60.0f, kWater), e = TraceLiquid(fast, from, dir, 60.0f, kWater);
        same(d, e, i);
        slow += a.steps + d.steps;
        quick += c.steps + e.steps;
    }
    EXPECT_LT(quick * 2, slow) << quick << " steps with the masks, " << slow << " without";
}

TEST(CameraWater, KnowsTheWaterAndItsDepth) {
    Basin b;
    CameraWaterTracker tracker;
    EXPECT_EQ(tracker.Update(*b.world, b.materials, b.At(0.0, -8.0, 0.0), 0.08f, 0.016f).liquid, 0);
    EXPECT_FALSE(tracker.State().crossed);
    const CameraWater in = tracker.Update(*b.world, b.materials, b.At(0.0, 12.0, 0.0), 0.08f, 0.016f);
    EXPECT_EQ(in.liquid, kWater);
    EXPECT_TRUE(in.crossed);
    EXPECT_NEAR(in.depth, 1.5f, 1.0e-4f);
    EXPECT_NEAR(in.bed, 3.5f, 1.0e-4f);
    EXPECT_EQ(in.eye, b.At(0.0, 12.0, 0.0));
    EXPECT_FLOAT_EQ(in.skyShare, 1.0f);
    EXPECT_FALSE(tracker.Update(*b.world, b.materials, b.At(0.0, 12.0, 0.0), 0.08f, 0.016f).crossed);
    EXPECT_EQ(tracker.Update(*b.world, b.materials, b.At(6.0, 12.0, 0.0), 0.08f, 0.016f).liquid, 0) << "in rock";

    // Lava is never looked through.
    b.world->FillBox(glm::ivec3(-40, kGround - 40, -40), glm::ivec3(40, kGround, 40), kLava);
    tracker.Reset();
    EXPECT_EQ(tracker.Update(*b.world, b.materials, b.At(0.0, 12.0, 0.0), 0.08f, 0.016f).liquid, 0);
}

TEST(CameraWater, CrossesTheSurfaceOnceAndStaysClearOfIt) {
    Basin b;
    CameraWaterTracker tracker;
    const double top = kGround * static_cast<double>(kVoxel);
    constexpr float kClear = 0.08f;
    int crossings = 0;
    const auto step = [&](double over) {
        const CameraWater& s = tracker.Update(*b.world, b.materials, glm::dvec3(0.3, top + over, 0.3), kClear, 0.016f);
        crossings += s.crossed ? 1 : 0;
        // One side for the whole frame: the eye stands on the side the state names, with room for the near plane.
        EXPECT_GE(std::abs(s.eye.y - top), static_cast<double>(kClear) - 1.0e-6) << over;
        EXPECT_EQ(s.liquid != 0, s.eye.y < top) << over;
        EXPECT_LE(std::abs(s.eye.y - (top + over)), static_cast<double>(kClear) + CameraWaterTracker::kHold + 1.0e-6) << over;
    };
    for (double over = 0.5; over > -0.5; over -= 0.004) step(over);
    EXPECT_EQ(crossings, 1);
    // Bobbing by a centimetre at the line changes nothing, from either side.
    for (int i = 0; i < 100; ++i) step(0.015 * std::sin(0.7 * i));
    EXPECT_EQ(crossings, 1);
    for (double over = -0.015; over < 0.5; over += 0.004) step(over);
    EXPECT_EQ(crossings, 2);
    for (int i = 0; i < 100; ++i) step(0.015 * std::sin(0.7 * i));
    EXPECT_EQ(crossings, 2);
}

TEST(CameraWater, AFloodedCaveHasNoSkyAndKeepsTheLevelOfTheOpenWater) {
    Basin b;
    // A thick roof of rock over half of the basin, 16 voxels under the level; the water under it stays.
    b.world->FillBox(glm::ivec3(-40, kGround - 16, -40), glm::ivec3(0, kGround + 30, 40), kRock);
    CameraWaterTracker tracker;
    tracker.Update(*b.world, b.materials, b.At(1.5, 24.0, 0.0), 0.08f, 0.016f);
    EXPECT_GT(tracker.State().skyShare, 0.4f);
    for (int i = 0; i < 200; ++i) tracker.Update(*b.world, b.materials, b.At(-3.0, 24.0, 0.0), 0.08f, 0.016f);
    EXPECT_EQ(tracker.State().liquid, kWater);
    EXPECT_NEAR(tracker.State().depth, 3.0f, 1.0e-4f) << "the level of the open water, not the ceiling";
    EXPECT_LT(tracker.State().skyShare, 0.05f);
    tracker.Reset();
    tracker.Update(*b.world, b.materials, b.At(-3.0, 24.0, 0.0), 0.08f, 0.016f);
    EXPECT_NEAR(tracker.State().depth, 1.0f, 1.0e-4f) << "nothing else is known";
}

TEST(CameraWater, ALightBehindRockFadesOut) {
    Basin b;
    CameraWaterTracker tracker;
    tracker.Update(*b.world, b.materials, b.At(-2.5, 20.0, -1.25), 0.08f, 0.016f);
    ASSERT_EQ(tracker.State().liquid, kWater);
    std::vector<float> shares;
    // In the open water, and behind the pillar (x and z in -1.5 .. -1.0 m).
    const std::vector<glm::dvec3> lights = {b.At(-2.5, 20.0, 2.0), b.At(1.0, 20.0, -1.25)};
    tracker.LightShares(*b.world, lights, 0.016f, shares);
    ASSERT_EQ(shares.size(), 2u);
    EXPECT_FLOAT_EQ(shares[0], 1.0f);
    EXPECT_FLOAT_EQ(shares[1], 0.0f);
    // The camera moves behind the pillar for the first light's mirror: the share follows, it does not jump.
    tracker.Update(*b.world, b.materials, b.At(-2.5, 20.0, 2.0), 0.08f, 0.016f);
    tracker.LightShares(*b.world, lights, 0.016f, shares);
    EXPECT_GT(shares[1], 0.0f);
    EXPECT_LT(shares[1], 0.5f);
    for (int i = 0; i < 120; ++i) tracker.LightShares(*b.world, lights, 0.016f, shares);
    EXPECT_GT(shares[1], 0.95f);
}
