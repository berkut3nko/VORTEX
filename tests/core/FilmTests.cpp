// Film mode's drawn camera (fx::FilmCamera): a critically damped smoothing of position, yaw and pitch that converges
// on the raw camera and never passes it; the free camera's leash (fx::FilmLeash). No GPU.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>

import vortex.fx;

using vortex::fx::DampedAxis;
using vortex::fx::FilmCamera;
using vortex::fx::FilmLeash;
using vortex::fx::FilmPose;
using vortex::fx::kFilmSmoothSeconds;
using vortex::fx::kFilmSnapMetres;

namespace {
    constexpr double kFrame = 1.0 / 60.0;
}

TEST(FilmCamera, StartsOnTheFirstTarget) {
    FilmCamera film;
    EXPECT_FALSE(film.Started());
    const FilmPose p = film.Update(FilmPose{glm::dvec3(3.0, 4.0, 5.0), 0.5f, -0.2f}, kFrame);
    EXPECT_TRUE(film.Started());
    EXPECT_EQ(p.position, glm::dvec3(3.0, 4.0, 5.0));
    EXPECT_EQ(p.yaw, 0.5f);
    EXPECT_EQ(p.pitch, -0.2f);
}

TEST(FilmCamera, AStepConvergesWithNoOvershoot) {
    // A step of 2 m and of 0.6 rad yaw and pitch: every frame moves toward the target, never past it, and the
    // pose is on the target (within 1 mm, 1 mrad) after 5 smoothing times.
    FilmCamera film;
    film.Update(FilmPose{glm::dvec3(0.0), 0.0f, 0.0f}, kFrame);
    const FilmPose target{glm::dvec3(2.0, -1.0, 0.5), 0.6f, -0.6f};
    FilmPose last = film.Pose();
    const int frames = static_cast<int>(std::ceil(5.0 * kFilmSmoothSeconds / kFrame));
    for (int i = 0; i < frames; ++i) {
        const FilmPose p = film.Update(target, kFrame);
        EXPECT_LE(p.position.x, target.position.x);
        EXPECT_GE(p.position.y, target.position.y);
        EXPECT_LE(p.position.z, target.position.z);
        EXPECT_LE(p.yaw, target.yaw);
        EXPECT_GE(p.pitch, target.pitch);
        // Monotone: no frame moves back.
        EXPECT_GE(p.position.x, last.position.x);
        EXPECT_GE(p.yaw, last.yaw);
        EXPECT_LE(p.pitch, last.pitch);
        last = p;
    }
    EXPECT_NEAR(last.position.x, 2.0, 1e-3);
    EXPECT_NEAR(last.position.y, -1.0, 1e-3);
    EXPECT_NEAR(last.position.z, 0.5, 1e-3);
    EXPECT_NEAR(last.yaw, 0.6f, 1e-3f);
    EXPECT_NEAR(last.pitch, -0.6f, 1e-3f);
    // Half way after about 0.84 smoothing times (critical damping: (1 + wt) e^(-wt) = 0.5 at wt = 1.68).
    FilmCamera half;
    half.Update(FilmPose{glm::dvec3(0.0), 0.0f, 0.0f}, kFrame);
    const FilmPose h = half.Update(FilmPose{glm::dvec3(1.0, 0.0, 0.0), 0.0f, 0.0f}, 0.84 * kFilmSmoothSeconds);
    EXPECT_NEAR(h.position.x, 0.5, 0.01);
}

TEST(FilmCamera, AMovingTargetThatStopsIsNeverPassed) {
    // A pan at 3 rad/s for 0.5 s that stops dead (a mouse let go): the view settles on the stop and never swings past it.
    FilmCamera film;
    film.Update(FilmPose{glm::dvec3(0.0), 0.0f, 0.0f}, kFrame);
    float yaw = 0.0f;
    for (int i = 0; i < 30; ++i) {
        yaw += static_cast<float>(3.0 * kFrame);
        const FilmPose p = film.Update(FilmPose{glm::dvec3(0.0, 0.0, yaw), yaw, 0.0f}, kFrame);
        EXPECT_LE(p.yaw, yaw);
        EXPECT_LE(p.position.z, static_cast<double>(yaw));
    }
    for (int i = 0; i < 120; ++i) {
        const FilmPose p = film.Update(FilmPose{glm::dvec3(0.0, 0.0, yaw), yaw, 0.0f}, kFrame);
        EXPECT_LE(p.yaw, yaw);
        EXPECT_LE(p.position.z, static_cast<double>(yaw));
    }
    EXPECT_NEAR(film.Pose().yaw, yaw, 1e-3f);
}

TEST(FilmCamera, ALargeStepIsStableAndAZeroStepChangesNothing) {
    DampedAxis axis;
    axis.Reset(10.0);
    axis.Step(0.0, kFilmSmoothSeconds, 0.0);
    EXPECT_EQ(axis.value, 10.0);
    axis.Step(0.0, kFilmSmoothSeconds, 100.0);   // a long hitch: on the target, not past it
    EXPECT_GE(axis.value, 0.0);
    EXPECT_NEAR(axis.value, 0.0, 1e-9);
    EXPECT_TRUE(std::isfinite(axis.velocity));
}

TEST(FilmCamera, TheYawTakesTheShortWayRoundAndATeleportSnaps) {
    FilmCamera film;
    film.Update(FilmPose{glm::dvec3(0.0), 3.1f, 0.0f}, kFrame);
    // The raw yaw wrapped from 3.1 to -3.1 (0.08 rad the short way): the view turns 0.08 rad, not 6.2.
    const FilmPose p = film.Update(FilmPose{glm::dvec3(0.0), -3.1f, 0.0f}, 1.0);
    EXPECT_NEAR(std::remainder(static_cast<double>(p.yaw) - (-3.1), 2.0 * 3.14159265358979), 0.0, 1e-3);
    EXPECT_GT(p.yaw, 3.1f);
    // A respawn far away is not smoothed.
    const glm::dvec3 far(kFilmSnapMetres * 3.0, 0.0, 0.0);
    EXPECT_EQ(film.Update(FilmPose{far, 0.0f, 0.0f}, kFrame).position, far);
    film.Reset();
    EXPECT_EQ(film.Update(FilmPose{glm::dvec3(1.0), 0.1f, 0.2f}, kFrame).position, glm::dvec3(1.0));
}

TEST(FilmLeash, KeepsThePointInsideTheBoxLessTheMargin) {
    const glm::dvec3 lo(-10.0, -48.0, 0.0), hi(10.0, 128.0, 40.0);
    EXPECT_EQ(FilmLeash(glm::dvec3(1.0, 2.0, 3.0), lo, hi, 4.0), glm::dvec3(1.0, 2.0, 4.0));
    EXPECT_EQ(FilmLeash(glm::dvec3(-50.0, 500.0, 90.0), lo, hi, 4.0), glm::dvec3(-6.0, 124.0, 36.0));
    // A box smaller than twice the margin: its centre.
    EXPECT_EQ(FilmLeash(glm::dvec3(9.0), glm::dvec3(0.0), glm::dvec3(4.0), 4.0), glm::dvec3(2.0));
}
