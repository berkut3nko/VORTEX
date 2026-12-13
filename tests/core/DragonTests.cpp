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
        EXPECT_EQ(first.stroke, late.stroke);
        EXPECT_EQ(first.glide, late.glide);
        EXPECT_EQ(first.turnAhead, late.turnAhead);
        EXPECT_EQ(first.turnBehind, late.turnBehind);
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
    int left = 0, right = 0, beating = 0;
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
        EXPECT_GE(p.stroke, 0.0f);
        EXPECT_LT(p.stroke, 1.0f);
        if (p.glide < 0.1f) ++beating;
    }
    // A figure eight turns both ways. Over these hills it climbs over the peak where the loops cross, so it beats
    // nearly all the way round (the glides: ItGlidesOnTheLongStraightPartsAndBeatsInTheTurns).
    EXPECT_GT(left, 20);
    EXPECT_GT(right, 20);
    EXPECT_GT(beating, 100);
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

namespace {
    /// The rig's angles in one list, to compare two rigs and to find jumps between frames.
    std::array<float, 18> Angles(const fx::DragonRig& r) {
        return {r.lift,      r.bodyPitch, r.armFlap,    r.armSweep,   r.armTwist,   r.handFlap,
                r.handSweep, r.handTwist, r.fold,       r.neckYaw,    r.neckPitch,  r.headYaw,
                r.headPitch, r.jaw,       r.tailYaw[0], r.tailYaw[1], r.tailPitch[0], r.tailPitch[1]};
    }

    /// A beating pose (no glide, no turn) at stroke phase `s`, as DragonRoute::At gives it.
    fx::DragonPose Beating(float s) {
        fx::DragonPose p;
        p.stroke = s;
        p.wing = fx::DragonStrokeHeight(s);
        p.speed = 24.0f;
        return p;
    }
}

TEST(Dragon, TheStrokeIsASlowDownStrokeAndAQuickerUpStroke) {
    EXPECT_GT(fx::kDragonDownstroke, 0.5f);
    EXPECT_LT(fx::kDragonDownstroke, 0.7f);
    EXPECT_FLOAT_EQ(fx::DragonStrokeHeight(0.0f), 1.0f);
    EXPECT_NEAR(fx::DragonStrokeHeight(fx::kDragonDownstroke), -1.0f, 1e-5f);
    EXPECT_NEAR(fx::DragonStrokeHeight(0.99999f), 1.0f, 1e-4f);   // smooth across the wrap
    float last = 2.0f;
    for (int i = 0; i <= 1000; ++i) {
        const float s = static_cast<float>(i) / 1000.0f;
        const float h = fx::DragonStrokeHeight(s);
        ASSERT_GE(h, -1.0f) << s;
        ASSERT_LE(h, 1.0f) << s;
        if (s <= fx::kDragonDownstroke) EXPECT_LE(h, last + 1e-6f) << "falls in the down stroke at " << s;
        else EXPECT_GE(h, last - 1e-6f) << "rises in the up stroke at " << s;
        last = h;
    }
    // Phases outside 0..1 wrap.
    EXPECT_NEAR(fx::DragonStrokeHeight(1.25f), fx::DragonStrokeHeight(0.25f), 1e-5f);
    EXPECT_NEAR(fx::DragonStrokeHeight(-0.25f), fx::DragonStrokeHeight(0.75f), 1e-5f);
}

TEST(Dragon, TheRigIsAPureFunctionOfThePoseAndTheTime) {
    // Two clients build the route apart and ask in a different order: the same joints at the same time.
    fx::DragonRoute route, other;
    ASSERT_TRUE(route.Build(Desc(), Hills));
    ASSERT_TRUE(other.Build(Desc(), Hills));
    for (double t : {86400.0 * 2.0 + 0.3, 999.9, 61.7, 4.4, 0.0}) (void)fx::DragonRigAt(other.At(t), t);
    for (double t : {0.0, 4.4, 61.7, 999.9, 86400.0 * 2.0 + 0.3}) {
        const fx::DragonRig a = fx::DragonRigAt(route.At(t), t);
        const fx::DragonRig b = fx::DragonRigAt(other.At(t), t);
        EXPECT_EQ(Angles(a), Angles(b)) << "time " << t;
        for (const float v : Angles(a)) EXPECT_TRUE(std::isfinite(v)) << "time " << t;
    }
}

TEST(Dragon, TheWingsSpreadAndPushDownThenFoldAndSweepBack) {
    float armTop = -9.0f, armBottom = 9.0f, armLowestAt = 0.0f, handLowestAt = 0.0f, handLowest = 9.0f;
    float sweepDown = 0.0f, sweepUp = 0.0f, twistDown = 0.0f, twistUp = 0.0f;
    int down = 0, up = 0;
    for (int i = 0; i < 400; ++i) {
        const float s = static_cast<float>(i) / 400.0f;
        const fx::DragonRig r = fx::DragonRigAt(Beating(s), 3.0);
        if (r.armFlap > armTop) armTop = r.armFlap;
        if (r.armFlap < armBottom) {
            armBottom = r.armFlap;
            armLowestAt = s;
        }
        if (r.handFlap < handLowest) {
            handLowest = r.handFlap;
            handLowestAt = s;
        }
        EXPECT_GE(r.fold, 0.0f);
        EXPECT_LE(r.fold, 1.0f);
        if (s < fx::kDragonDownstroke) {
            EXPECT_EQ(r.fold, 0.0f) << "spread through the down stroke at " << s;
            sweepDown += r.handSweep;
            twistDown += r.armTwist;
            ++down;
        } else {
            sweepUp += r.handSweep;
            twistUp += r.armTwist;
            ++up;
        }
    }
    // The arm beats about 40 degrees up and 30 down, its lowest at the end of the down stroke.
    EXPECT_GT(armTop, 0.6f);
    EXPECT_LT(armTop, 0.9f);
    EXPECT_LT(armBottom, -0.35f);
    EXPECT_GT(armBottom, -0.7f);
    EXPECT_NEAR(armLowestAt, fx::kDragonDownstroke, 0.02f);
    // The hand follows the arm: its lowest comes later.
    EXPECT_GT(handLowestAt, armLowestAt);
    // In the middle of the up stroke the hand is folded and swept well back; in the down stroke it is spread.
    const float midUp = 0.5f * (fx::kDragonDownstroke + 1.0f);
    const fx::DragonRig mid = fx::DragonRigAt(Beating(midUp), 3.0);
    EXPECT_GT(mid.fold, 0.95f);
    EXPECT_GT(mid.handSweep, 0.7f);
    EXPECT_GT(mid.armSweep, 0.2f);
    EXPECT_GT(sweepUp / up, 3.0f * std::max(sweepDown / down, 0.05f));
    // The leading edge turns down as the wing pushes down, up as it rises.
    EXPECT_LT(twistDown / down, -0.03f);
    EXPECT_GT(twistUp / up, 0.03f);
}

TEST(Dragon, TheBodyLiftsOnEachDownBeatAndSinksBetween) {
    float sum = 0.0f, high = -9.0f, low = 9.0f, highAt = 0.0f;
    constexpr int kN = 360;
    for (int i = 0; i < kN; ++i) {
        const float s = static_cast<float>(i) / kN;
        const float lift = fx::DragonRigAt(Beating(s), 3.0).lift;
        sum += lift;
        if (lift > high) {
            high = lift;
            highAt = s;
        }
        low = std::min(low, lift);
    }
    EXPECT_NEAR(sum / kN, 0.0f, 0.02f);   // it holds its height over a beat (the route gives the height)
    EXPECT_GT(high - low, 0.6f);          // a heavy animal: about a metre from the lowest to the highest
    EXPECT_LT(high - low, 1.2f);
    // Highest just after the bottom of the stroke (the push ends), so it rises through the down stroke.
    EXPECT_GT(highAt, fx::kDragonDownstroke);
    EXPECT_LT(highAt, fx::kDragonDownstroke + 0.2f);
    EXPECT_GT(fx::DragonRigAt(Beating(fx::kDragonDownstroke), 3.0).lift, fx::DragonRigAt(Beating(0.05f), 3.0).lift + 0.3f);
}

TEST(Dragon, AGlideHoldsTheWingsOutWithoutAStroke) {
    float flapLow = 9.0f, flapHigh = -9.0f;
    for (int i = 0; i < 100; ++i) {
        fx::DragonPose p = Beating(static_cast<float>(i) / 100.0f);
        p.glide = 1.0f;
        p.wing = 0.0f;
        const fx::DragonRig r = fx::DragonRigAt(p, 3.0);
        flapLow = std::min(flapLow, r.armFlap);
        flapHigh = std::max(flapHigh, r.armFlap);
        EXPECT_EQ(r.fold, 0.0f);
        EXPECT_EQ(r.lift, 0.0f);
        EXPECT_LT(std::abs(r.handSweep), 0.15f);
    }
    EXPECT_FLOAT_EQ(flapLow, flapHigh);   // no stroke at all
    EXPECT_GT(flapLow, 0.03f);            // a little dihedral
    EXPECT_LT(flapLow, 0.2f);
}

namespace {
    /// A seed whose route flies the eight the other way round from seed 7's: at the place where seed 7's route starts,
    /// it banks the other way.
    uint32_t OtherWayRound() {
        fx::DragonRoute a;
        a.Build(Desc(7), Hills);
        for (double s = 0.0; s < a.LapSeconds(); s += 1.0) {
            const fx::DragonPose start = a.At(s);
            if (std::abs(start.bank) < 0.3f) continue;
            for (uint32_t seed = 8; seed < 72; ++seed) {
                fx::DragonRoute b;
                b.Build(Desc(seed), Hills);
                for (double t = 0.0; t < b.LapSeconds(); t += 0.05)
                    if (glm::length(b.At(t).position - start.position) < 1.0f && b.At(t).bank * start.bank < 0.0f) return seed;
            }
            return 0;
        }
        return 0;
    }
}

TEST(Dragon, ItGlidesOnTheLongStraightPartsAndBeatsInTheTurns) {
    fx::DragonRoute route;
    ASSERT_TRUE(route.Build(Desc(), [](float x, float z) { return 100.0f + 2.0f * std::sin(x * 0.03f) * std::cos(z * 0.02f); }));
    const double lap = route.LapSeconds();
    int glideRuns = 0;
    double runStart = -1.0, shortest = 1.0e9;
    bool wasGliding = route.At(0.0).glide > 0.5f;
    for (double t = 0.0; t < 2.0 * lap; t += 0.1) {
        const fx::DragonPose p = route.At(t);
        const fx::DragonPose turn = route.At(t + fx::kDragonTrailSeconds);   // its turnBehind is the turn at t
        const float now = std::abs(turn.turnBehind);
        if (p.glide > 0.5f) EXPECT_LT(now, 0.12f) << "a glide only where it flies straight, time " << t;
        if (now > 0.2f) EXPECT_EQ(p.glide, 0.0f) << "beats in a turn, time " << t;
        if (p.glide > 0.5f) EXPECT_LT(std::abs(p.wing), 0.5f);
        const bool gliding = p.glide > 0.5f;
        if (gliding && !wasGliding) runStart = t;
        if (!gliding && wasGliding && runStart >= 0.0) {
            ++glideRuns;
            shortest = std::min(shortest, t - runStart);
        }
        wasGliding = gliding;
    }
    // A figure eight crosses itself twice a lap: two glides a lap, each a few seconds long.
    EXPECT_GE(glideRuns, 3);
    EXPECT_GE(shortest, 3.0);
    EXPECT_GT(route.GlideFraction(), 0.1f);
    EXPECT_LT(route.GlideFraction(), 0.4f);
    // The glide comes and goes smoothly (about a second each way).
    for (double t = 0.0; t < lap; t += 1.0 / 60.0) EXPECT_LT(std::abs(route.At(t + 1.0 / 60.0).glide - route.At(t).glide), 0.05f) << t;
    // Over the hills it beats where it climbs hard (in the direction it flies), straight or not, either way round.
    for (const uint32_t seed : {7u, OtherWayRound()}) {
        fx::DragonRoute hills;
        ASSERT_TRUE(hills.Build(Desc(seed), Hills));
        for (double t = 0.0; t < hills.LapSeconds(); t += 0.1) {
            const float climb = (hills.At(t + 0.5).position.y - hills.At(t - 0.5).position.y) / 1.0f;
            if (climb > 4.5f) EXPECT_LT(hills.At(t).glide, 0.1f) << "seed " << seed << " climbs " << climb << " m/s at time " << t;
        }
    }
}

TEST(Dragon, TheNeckLeadsIntoATurnAndTheTailFollowsIt) {
    // Both directions round the eight: seed 7 and a seed that flies it the other way.
    const uint32_t reversed = OtherWayRound();
    ASSERT_NE(reversed, 0u) << "no seed flies the eight the other way";
    for (const uint32_t seed : {7u, reversed}) {
        SCOPED_TRACE(seed);
        fx::DragonRoute route;
        ASSERT_TRUE(route.Build(Desc(seed), Hills));
        const double lap = route.LapSeconds();
        int leads = 0, follows = 0, entering = 0, leaving = 0, banked = 0;
        for (double t = 0.0; t < lap; t += 0.2) {
            const fx::DragonPose p = route.At(t);
            // The turn values name the real turn: in a steady turn the turn now has the sign of the bank (positive left).
            const float turnNow = route.At(t + fx::kDragonTrailSeconds).turnBehind;
            if (std::abs(p.bank) > 0.3f && std::abs(turnNow) > 0.1f) {
                EXPECT_GT(turnNow * p.bank, 0.0f) << "the turn's sign at time " << t;
                ++banked;
            }
            // turnAhead now is the turn that turnBehind names lead + trail later.
            EXPECT_NEAR(p.turnAhead, route.At(t + fx::kDragonLeadSeconds + fx::kDragonTrailSeconds).turnBehind, 0.01f) << t;
            const fx::DragonRig r = fx::DragonRigAt(p, t);
            if (std::abs(p.turnAhead) > 0.15f) {
                EXPECT_GT(r.neckYaw * p.turnAhead, 0.0f) << "the neck turns into the turn ahead, time " << t;
                EXPECT_GT(r.headYaw * p.turnAhead, 0.0f) << "the head looks into it, time " << t;
                ++leads;
            }
            // The turn ahead differs from the turn now as it enters a turn and as it leaves one.
            if (std::abs(p.turnAhead) > std::abs(turnNow) + 0.04f) ++entering;
            if (std::abs(p.turnAhead) < std::abs(turnNow) - 0.04f) ++leaving;
            if (std::abs(p.turnBehind) > 0.15f) {
                EXPECT_LT(r.tailYaw[0] * p.turnBehind, 0.0f) << "the tail's root bends to the inside behind, time " << t;
                EXPECT_LT(r.tailYaw[1] * p.turnBehind, 0.0f) << "and its end further, time " << t;
                ++follows;
            }
            EXPECT_LE(std::abs(r.neckYaw), 0.45f);
            EXPECT_LE(std::abs(r.headYaw), 0.45f);
            EXPECT_LE(std::abs(r.tailYaw[0]), 0.45f);
            EXPECT_LE(std::abs(r.tailYaw[1]), 0.55f);
        }
        EXPECT_GT(leads, 50);
        EXPECT_GT(follows, 50);
        EXPECT_GT(entering, 4);
        EXPECT_GT(leaving, 4);
        EXPECT_GT(banked, 50);
    }
    // The tail's end swings later than its root: a wave down it.
    float bestLag = 0.0f, best = -1.0e9f;
    for (int lagSteps = 0; lagSteps < 40; ++lagSteps) {
        float corr = 0.0f;
        for (int i = 0; i < 600; ++i) {
            const double t = 100.0 + i / 30.0;
            corr += fx::DragonRigAt(fx::DragonPose{}, t).tailYaw[0] * fx::DragonRigAt(fx::DragonPose{}, t + lagSteps / 30.0).tailYaw[1];
        }
        if (corr > best) {
            best = corr;
            bestLag = static_cast<float>(lagSteps) / 30.0f;
        }
    }
    EXPECT_GT(bestLag, 0.3f);
}

TEST(Dragon, TheJawOpensWideNowAndThen) {
    int open = 0, shut = 0;
    float headLift = 0.0f;
    for (double t = 0.0; t < 3.0 * fx::kDragonRoarSeconds; t += 0.05) {
        const fx::DragonRig r = fx::DragonRigAt(fx::DragonPose{}, t);
        EXPECT_GE(r.jaw, 0.0f);
        EXPECT_LE(r.jaw, 1.0f);
        if (r.jaw > 0.9f) {
            ++open;
            headLift = std::max(headLift, r.headPitch - fx::DragonRigAt(fx::DragonPose{}, t + 0.5 * fx::kDragonRoarSeconds).headPitch);
        }
        if (r.jaw == 0.0f) ++shut;
    }
    EXPECT_GT(open, 3 * 10);      // about 1 s wide open in each period
    EXPECT_LT(open, 3 * 40);
    EXPECT_GT(shut, open * 4);    // mostly shut (hanging a little open)
    EXPECT_GT(headLift, 0.08f);   // the head lifts as it roars
}

TEST(Dragon, TheRigMovesSmoothlyFrameToFrame) {
    fx::DragonRoute route;
    ASSERT_TRUE(route.Build(Desc(), Hills));
    constexpr double kFrame = 1.0 / 60.0;
    // Over a lap and a bit (glides, turns, the lap's seam, the roar) no joint jumps between two frames.
    fx::DragonRig last = fx::DragonRigAt(route.At(0.0), 0.0);
    for (double t = kFrame; t < route.LapSeconds() + 5.0; t += kFrame) {
        const fx::DragonRig r = fx::DragonRigAt(route.At(t), t);
        const std::array<float, 18> a = Angles(last), b = Angles(r);
        for (size_t i = 0; i < a.size(); ++i) ASSERT_LT(std::abs(b[i] - a[i]), 0.08f) << "joint " << i << " at time " << t;
        last = r;
    }
}
