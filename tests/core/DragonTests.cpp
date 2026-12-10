// fx:dragon (ambient.md "The dragon", [amb-6]): the ambient dragon's route round Hollowkeep and the summit.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

import vortex.fx;

using namespace vortex;

namespace {
    // Hollowkeep's keep and the summit on the first map (the summit tower's site): 316 m apart.
    constexpr glm::vec2 kKeep(-188.0f, -156.0f);
    constexpr glm::vec2 kSummit(-238.0f, 156.0f);

    /// Rolling ground at 100 m, a 70 m peak where the loops cross and a ridge near the summit.
    float Hills(float x, float z) {
        const glm::vec2 mid = 0.5f * (kKeep + kSummit);
        const float peak = 70.0f * std::exp(-((x - mid.x) * (x - mid.x) + (z - mid.y) * (z - mid.y)) / (2.0f * 25.0f * 25.0f));
        const float ridge = 40.0f * std::exp(-(z - 230.0f) * (z - 230.0f) / (2.0f * 15.0f * 15.0f));
        return 100.0f + 8.0f * std::sin(x * 0.05f) * std::cos(z * 0.04f) + peak + ridge;
    }

    fx::DragonRouteDesc Desc(uint32_t seed = 7) {
        fx::DragonRouteDesc d;
        d.keep = kKeep;
        d.summit = kSummit;
        d.seed = seed;
        return d;
    }

    float SectorCoverage(const fx::DragonRoute& route, glm::vec2 centre, float within) {
        std::array<bool, 8> hit{};
        for (const glm::vec3& p : route.Points()) {
            const glm::vec2 d = glm::vec2(p.x, p.z) - centre;
            if (glm::length(d) > within) continue;
            const float a = std::atan2(d.y, d.x) + 3.14159265f;   // 0 .. 2 pi
            hit[std::min(static_cast<size_t>(a / (2.0f * 3.14159265f) * 8.0f), size_t{7})] = true;
        }
        return static_cast<float>(std::count(hit.begin(), hit.end(), true)) / 8.0f;
    }
}

TEST(Dragon, TheRouteIsTheSameOnEveryClientAndRepeatsEachLap) {
    fx::DragonRoute a, b;
    ASSERT_TRUE(a.Build(Desc(), Hills));
    ASSERT_TRUE(b.Build(Desc(), Hills));
    // Two clients that built the route apart and ask at different moments see the same pose at the same time.
    for (double t : {0.0, 13.25, 77.5, 1234.567, 86400.0 * 3.0 + 0.05}) {
        const fx::DragonPose late = b.At(t);
        const fx::DragonPose first = a.At(t);
        EXPECT_EQ(first.position, late.position) << "time " << t;
        EXPECT_EQ(first.yaw, late.yaw);
        EXPECT_EQ(first.bank, late.bank);
        EXPECT_EQ(first.wing, late.wing);
    }
    // A lap later it is in the same place.
    const double lap = a.LapSeconds();
    EXPECT_GT(lap, 30.0);
    EXPECT_LT(lap, 120.0);
    for (double t : {3.0, 40.0, 500.0})
        EXPECT_LT(glm::length(a.At(t).position - a.At(t + lap).position), 0.05f) << "time " << t;
    // Another seed starts elsewhere on the route.
    fx::DragonRoute other;
    ASSERT_TRUE(other.Build(Desc(8), Hills));
    EXPECT_GT(glm::length(other.At(0.0).position - a.At(0.0).position), 1.0f);
}

TEST(Dragon, TheRouteCirclesTheKeepAndTheSummitInsideItsBounds) {
    fx::DragonRoute route;
    const fx::DragonRouteDesc desc = Desc();
    ASSERT_TRUE(route.Build(desc, Hills));
    ASSERT_EQ(route.Points().size(), static_cast<size_t>(fx::kDragonSamples));
    const glm::vec2 mid = 0.5f * (kKeep + kSummit);
    const float half = 0.5f * glm::length(kSummit - kKeep);
    float nearKeep = 1.0e30f, nearSummit = 1.0e30f;
    for (double t = 0.0; t < 2.0 * route.LapSeconds(); t += 0.1) {
        const glm::vec3 p = route.At(t).position;
        const glm::vec2 xz(p.x, p.z);
        ASSERT_LE(glm::length(xz - mid), half + desc.ring + 1.0f) << "time " << t;
        ASSERT_GE(xz.x, route.BoundsMin().x - 0.01f);
        ASSERT_LE(xz.x, route.BoundsMax().x + 0.01f);
        ASSERT_GE(xz.y, route.BoundsMin().y - 0.01f);
        ASSERT_LE(xz.y, route.BoundsMax().y + 0.01f);
        nearKeep = std::min(nearKeep, glm::length(xz - kKeep));
        nearSummit = std::min(nearSummit, glm::length(xz - kSummit));
    }
    // It never flies over the keep or the tower, and it goes round each: points on every side within 2.5 rings.
    EXPECT_GE(nearKeep, 0.6f * desc.ring);
    EXPECT_GE(nearSummit, 0.6f * desc.ring);
    EXPECT_EQ(SectorCoverage(route, kKeep, 2.5f * desc.ring), 1.0f);
    EXPECT_EQ(SectorCoverage(route, kSummit, 2.5f * desc.ring), 1.0f);
}

TEST(Dragon, TheRouteStaysAboveTheGroundAndClimbsGently) {
    fx::DragonRoute route;
    const fx::DragonRouteDesc desc = Desc();
    ASSERT_TRUE(route.Build(desc, Hills));
    const float least = desc.clearance - desc.bob;
    EXPECT_GE(route.MinClearance(), least - 0.01f);
    float lowest = 1.0e30f;
    glm::vec3 last = route.At(0.0).position;
    for (double t = 0.05; t < route.LapSeconds(); t += 0.05) {
        const glm::vec3 p = route.At(t).position;
        // Over the ground under it and within `look` m beside it (between two route points the height is mixed).
        float high = Hills(p.x, p.z);
        for (int d = 0; d < 8; ++d) {
            const float a = 0.785398f * static_cast<float>(d);
            high = std::max(high, Hills(p.x + std::cos(a) * desc.look * 0.75f, p.z + std::sin(a) * desc.look * 0.75f));
        }
        lowest = std::min(lowest, p.y - high);
        // At most `climb` plus the swells' slope (6 m, three a lap) per metre flown.
        const float flown = glm::length(glm::vec2(p.x - last.x, p.z - last.z));
        if (flown > 0.5f) EXPECT_LE(std::abs(p.y - last.y) / flown, desc.climb + 0.12f) << "time " << t;
        last = p;
    }
    EXPECT_GE(lowest, least - 3.0f);   // the samples between the build's 17 points of each place
    // Over the 170 m peak where the loops cross: at least the clearance less the swell.
    const glm::vec2 mid = 0.5f * (kKeep + kSummit);
    const glm::vec3* cross = &route.Points()[0];
    for (const glm::vec3& p : route.Points())
        if (glm::length(glm::vec2(p.x, p.z) - mid) < glm::length(glm::vec2(cross->x, cross->z) - mid)) cross = &p;
    EXPECT_GE(cross->y, 170.0f + least);
    EXPECT_GT(route.MinY(), 100.0f + least);
    EXPECT_GE(route.MaxY(), route.MinY());
}

TEST(Dragon, ThePoseFliesAlongTheRouteBanksIntoItsTurnsAndBeatsOrGlides) {
    fx::DragonRoute route;
    ASSERT_TRUE(route.Build(Desc(), Hills));
    const float speed = route.Desc().speed;
    int left = 0, right = 0, gliding = 0, beating = 0;
    for (double t = 0.0; t < route.LapSeconds(); t += 0.25) {
        const fx::DragonPose p = route.At(t);
        const glm::vec3 next = route.At(t + 0.1).position;
        const glm::vec2 moved = glm::vec2(next.x - p.position.x, next.z - p.position.z);
        EXPECT_NEAR(glm::length(moved) / 0.1f, speed, speed * 0.1f) << "time " << t;
        // It faces where it flies (yaw 0 faces -z).
        const glm::vec2 facing(-std::sin(p.yaw), -std::cos(p.yaw));
        EXPECT_GT(glm::dot(facing, glm::normalize(moved)), 0.95f) << "time " << t;
        EXPECT_LE(std::abs(p.bank), 0.7f + 1e-5f);
        EXPECT_GE(p.wing, -1.0f);
        EXPECT_LE(p.wing, 1.0f);
        EXPECT_GE(p.glide, 0.0f);
        EXPECT_LE(p.glide, 1.0f);
        if (p.bank > 0.15f) ++left;
        if (p.bank < -0.15f) ++right;
        if (p.glide > 0.9f) ++gliding;
        if (p.glide < 0.1f) ++beating;
    }
    // A figure eight turns both ways.
    EXPECT_GT(left, 20);
    EXPECT_GT(right, 20);
    EXPECT_GT(gliding, 10);
    EXPECT_GT(beating, 10);
}

TEST(Dragon, OnePointGivesACircleAndABadDescGivesNoRoute) {
    fx::DragonRouteDesc one = Desc();
    one.summit = one.keep;
    fx::DragonRoute circle;
    ASSERT_TRUE(circle.Build(one, Hills));
    for (const glm::vec3& p : circle.Points()) EXPECT_NEAR(glm::length(glm::vec2(p.x, p.z) - kKeep), one.ring, 0.5f);
    EXPECT_NEAR(circle.Length(), 2.0f * 3.14159265f * one.ring, 1.0f);

    fx::DragonRouteDesc bad = Desc();
    bad.ring = 2.0f;
    fx::DragonRoute none;
    EXPECT_FALSE(none.Build(bad, Hills));
    EXPECT_FALSE(none.Valid());
    EXPECT_EQ(none.At(10.0).position, glm::vec3(0.0f));
    EXPECT_FALSE(none.Build(Desc(), fx::DragonGround{}));
}
