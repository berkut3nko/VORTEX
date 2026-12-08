// The places where objects moved lately (graphics::MotionVolumes, docs/design/perf.md "Lighting history"): a moved box
// stays marked for kFrames frames, at most kMaxSpheres spheres cover every moved box, and only the lights a sphere
// meets are paired with it. GPU-free.
#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

import vortex.graphics;

using vortex::graphics::GpuLight;
using vortex::graphics::MergeSpheres;
using vortex::graphics::MotionSphere;
using vortex::graphics::MotionVolumes;
using vortex::graphics::PairMotionWithLights;

namespace {
    bool Holds(std::span<const MotionSphere> spheres, const glm::dvec3& lo, const glm::dvec3& hi) {
        const glm::dvec3 c = 0.5 * (lo + hi);
        const double r = 0.5 * glm::length(hi - lo);
        for (const MotionSphere& s : spheres)
            if (glm::length(c - s.centre) + r <= static_cast<double>(s.radius) * (1.0 + 1.0e-6) + 1.0e-9) return true;
        return false;
    }
}

TEST(Motion, AMovedBoxStaysMarkedForKFramesThenLeaves) {
    MotionVolumes motion;
    motion.BeginFrame(glm::dvec3(0.0));
    motion.AddMoved({1.0, 0.0, 1.0}, {2.0, 2.0, 2.0});
    ASSERT_EQ(motion.Spheres().size(), 1u);
    EXPECT_TRUE(Holds(motion.Spheres(), {1.0, 0.0, 1.0}, {2.0, 2.0, 2.0}));
    for (uint32_t f = 1; f < MotionVolumes::kFrames; ++f) {
        motion.BeginFrame(glm::dvec3(0.0));   // it stands still: nothing new moves
        EXPECT_EQ(motion.Spheres().size(), 1u) << f;
    }
    motion.BeginFrame(glm::dvec3(0.0));
    EXPECT_TRUE(motion.Spheres().empty());
}

TEST(Motion, ManyMovedBoxesFitInTheCapAndEveryBoxIsHeld) {
    MotionVolumes motion;
    std::vector<std::pair<glm::dvec3, glm::dvec3>> boxes;
    for (uint32_t f = 0; f < MotionVolumes::kFrames; ++f) {
        motion.BeginFrame(glm::dvec3(0.0));
        for (int i = 0; i < 12; ++i) {   // 12 walkers at 3.6 m/s at 60 fps: 0.06 m further per frame
            const glm::dvec3 lo(3.0 * i + 0.06 * f, 0.0, 2.0 * (i % 3));
            const glm::dvec3 hi = lo + glm::dvec3(0.6, 1.8, 0.6);
            motion.AddMoved(lo, hi);
            boxes.emplace_back(lo, hi);
        }
    }
    const std::span<const MotionSphere> spheres = motion.Spheres();
    EXPECT_LE(spheres.size(), MotionVolumes::kMaxSpheres);
    for (const auto& [lo, hi] : boxes) EXPECT_TRUE(Holds(spheres, lo, hi));
}

TEST(Motion, MergedSphereHoldsBoth) {
    const MotionSphere a{{0.0, 0.0, 0.0}, 1.0f}, b{{4.0, 0.0, 0.0}, 0.5f};
    const MotionSphere m = MergeSpheres(a, b);
    EXPECT_NEAR(m.radius, 2.75f, 1.0e-5f);
    EXPECT_NEAR(m.centre.x, 1.75, 1.0e-9);
    const MotionSphere inner{{0.2, 0.0, 0.0}, 0.3f};
    EXPECT_EQ(MergeSpheres(a, inner).radius, a.radius);
}

TEST(Motion, OnlyTheLightsASphereMeetsArePaired) {
    std::vector<glm::vec4> spheres = {glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), glm::vec4(50.0f, 1.0f, 0.0f, 1.0f)};
    std::vector<GpuLight> lights(3);
    lights[0].positionRadius = glm::vec4(5.0f, 2.0f, 0.0f, 6.0f);    // meets sphere 0 (5 m < 6 + 1)
    lights[1].positionRadius = glm::vec4(20.0f, 2.0f, 0.0f, 6.0f);   // meets none
    lights[2].positionRadius = glm::vec4(46.0f, 2.0f, 0.0f, 4.0f);   // meets sphere 1
    std::vector<int32_t> pairs;
    EXPECT_EQ(PairMotionWithLights(spheres, lights, pairs), 2u);
    ASSERT_EQ(pairs.size(), 2u);
    EXPECT_EQ(pairs[0], 0 | (0 << 8));
    EXPECT_EQ(pairs[1], 2 | (1 << 8));
}

TEST(Motion, PairsBeyondTheCapAreCountedButDropped) {
    std::vector<glm::vec4> spheres(4, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
    std::vector<GpuLight> lights(10);
    for (GpuLight& l : lights) l.positionRadius = glm::vec4(1.0f, 0.0f, 0.0f, 5.0f);
    std::vector<int32_t> pairs;
    EXPECT_EQ(PairMotionWithLights(spheres, lights, pairs), 40u);
    EXPECT_EQ(pairs.size(), vortex::graphics::kMaxMotionPairs);
}

TEST(Motion, FarMoversAreDroppedRatherThanMergedIntoAGiantSphere) {
    // 16 near movers fill the frame; far movers spread over 200 m would merge into a giant sphere: they are dropped,
    // and a nearer mover replaces the farthest kept one.
    MotionVolumes motion;
    motion.BeginFrame(glm::dvec3(0.0));
    for (int i = 0; i < 16; ++i) motion.AddMoved({10.0 * i, 0.0, 5.0}, {10.0 * i + 0.5, 1.8, 5.5});
    motion.AddMoved({500.0, 0.0, 500.0}, {500.5, 1.8, 500.5});   // farther than all: dropped
    motion.AddMoved({-20.0, 0.0, 0.0}, {-19.5, 1.8, 0.5});       // nearer than the farthest (x = 150): replaces it
    const std::span<const MotionSphere> spheres = motion.Spheres();
    EXPECT_EQ(spheres.size(), MotionVolumes::kMaxSpheres);
    for (const MotionSphere& s : spheres) EXPECT_LE(s.radius, MotionVolumes::kMaxMergedRadius);
    EXPECT_TRUE(Holds(spheres, {-20.0, 0.0, 0.0}, {-19.5, 1.8, 0.5}));
    EXPECT_FALSE(Holds(spheres, {500.0, 0.0, 500.0}, {500.5, 1.8, 500.5}));
    EXPECT_FALSE(Holds(spheres, {150.0, 0.0, 5.0}, {150.5, 1.8, 5.5}));
    EXPECT_EQ(motion.Dropped(), 2u);
}
