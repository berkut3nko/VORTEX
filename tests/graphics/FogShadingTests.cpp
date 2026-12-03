// shaders/shared/fog.glsl compiled as C++: the very text composite_fog.frag and particles.vert run (fog.md stage 1).
// Each closed form is compared with a numeric integral of its density.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include "shared/vx_cpp.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

import vortex.fx;

namespace fogcpp {
    using namespace glm;
    using uint = unsigned int;
    struct FogKernel {
#include "shared/fog.glsl"
    };
}

namespace {
    using fogcpp::FogKernel;
    constexpr double kPi = 3.14159265358979323846;

    /// The mist density at height y (fog.glsl's VxFogMistDepth, before integration).
    double MistDensity(double y, double d0, double k, double base) {
        return d0 * std::exp(-k * std::max(y - base, 0.0));
    }

    /// Midpoint sum of the mist density along ro + t rd, t in [start, dist].
    double MistNumeric(glm::dvec3 ro, glm::dvec3 rd, double dist, double d0, double k, double base, double start, int steps) {
        const double a = std::max(start, 0.0), b = std::max(dist, a);
        const double dt = (b - a) / steps;
        double sum = 0.0;
        for (int i = 0; i < steps; ++i) sum += MistDensity(ro.y + rd.y * (a + (i + 0.5) * dt), d0, k, base) * dt;
        return sum;
    }

    /// Midpoint sum of sigma (1 - s^2 / r^2) inside the sphere along ro + t rd, t in [0, tMax].
    double PuffNumeric(glm::dvec3 ro, glm::dvec3 rd, double tMax, glm::dvec4 cr, double sigma, int steps) {
        const double dt = tMax / steps;
        double sum = 0.0;
        for (int i = 0; i < steps; ++i) {
            const glm::dvec3 p = ro + rd * ((i + 0.5) * dt);
            const double s2 = glm::dot(p - glm::dvec3(cr), p - glm::dvec3(cr));
            const double r2 = cr.w * cr.w;
            if (s2 < r2) sum += sigma * (1.0 - s2 / r2) * dt;
        }
        return sum;
    }

    void ExpectClose(double got, double want, const char* what) {
        EXPECT_NEAR(got, want, std::max(0.01 * std::abs(want), 1.0e-6)) << what;
    }
}

TEST(FogShading, PhaseIntegratesToOne) {
    FogKernel kernel;
    for (float g : {0.0f, 0.6f, -0.3f}) {
        // Midpoint sum over the sphere in (theta, phi): the phase depends on cos(theta) only.
        constexpr int kTheta = 512, kPhi = 1024;
        double sum = 0.0;
        for (int i = 0; i < kTheta; ++i) {
            const double theta = (i + 0.5) * kPi / kTheta;
            const double ring = kernel.VxFogPhase(static_cast<float>(std::cos(theta)), g) * std::sin(theta) * (kPi / kTheta);
            for (int j = 0; j < kPhi; ++j) sum += ring * (2.0 * kPi / kPhi);
        }
        EXPECT_NEAR(sum, 1.0, 0.01) << "g " << g;
    }
}

TEST(FogShading, MistBelowItsBaseIsBounded) {
    FogKernel kernel;
    const float depth = kernel.VxFogMistDepth(glm::vec3(0.0f, -20.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), 30.0f, 0.006f, 0.3f, 1.0f, 0.0f);
    EXPECT_FLOAT_EQ(depth, 30.0f * 0.006f);
    // A ray down a shaft below the base gets d0 per metre too, never more.
    const float down = kernel.VxFogMistDepth(glm::vec3(0.0f, -5.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 40.0f, 0.006f, 0.3f, 1.0f, 0.0f);
    EXPECT_NEAR(down, 40.0f * 0.006f, 1.0e-5f);
}

TEST(FogShading, MistMatchesNumericIntegral) {
    FogKernel kernel;
    constexpr double d0 = 0.006, k = 0.3, base = 1.0, start = 8.0, dist = 60.0;
    int rays = 0;
    for (double y : {-5.0, 0.5, 3.0, 12.0}) {
        for (double dy : {-0.6, -0.1, 0.05, 0.4}) {
            const glm::dvec3 rd = glm::normalize(glm::dvec3(1.0, dy, 0.3));
            const glm::dvec3 ro(2.0, y, -1.0);
            const double want = MistNumeric(ro, rd, dist, d0, k, base, start, 4096);
            const float got = kernel.VxFogMistDepth(glm::vec3(ro), glm::vec3(rd), static_cast<float>(dist), static_cast<float>(d0),
                                                    static_cast<float>(k), static_cast<float>(base), static_cast<float>(start));
            SCOPED_TRACE(testing::Message() << "y " << y << " rd.y " << rd.y);
            ExpectClose(got, want, "mist depth");
            ++rays;
        }
    }
    // Four more: the start beyond the end, a zero density, a horizontal ray above the base and one from the base.
    EXPECT_EQ(kernel.VxFogMistDepth(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f), 5.0f, 0.006f, 0.3f, 1.0f, 8.0f), 0.0f);
    EXPECT_EQ(kernel.VxFogMistDepth(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f), 50.0f, 0.0f, 0.3f, 1.0f, 8.0f), 0.0f);
    ExpectClose(kernel.VxFogMistDepth(glm::vec3(0.0f, 4.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f), 50.0f, 0.006f, 0.3f, 1.0f, 8.0f),
                MistNumeric(glm::dvec3(0.0, 4.0, 0.0), glm::dvec3(1.0, 0.0, 0.0), 50.0, d0, k, base, start, 4096), "horizontal above");
    ExpectClose(kernel.VxFogMistDepth(glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), 50.0f, 0.006f, 0.3f, 1.0f, 0.0f),
                MistNumeric(glm::dvec3(0.0, 1.0, 0.0), glm::dvec3(0.0, 1.0, 0.0), 50.0, d0, k, base, 0.0, 4096), "straight up");
    EXPECT_EQ(rays, 16);
}

TEST(FogShading, PuffMatchesNumericIntegral) {
    FogKernel kernel;
    const glm::dvec4 cr(0.0, 0.0, 10.0, 2.0);
    const double sigma = 0.4;
    const glm::vec4 crf(cr);
    struct Ray {
        glm::dvec3 ro;
        glm::dvec3 rd;
        double tMax;
        const char* what;
    };
    const Ray rays[] = {
        {{0.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 100.0, "through the centre"},
        {{1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 100.0, "1 m off the centre"},
        {{0.0, 1.9, 0.0}, {0.0, 0.0, 1.0}, 100.0, "1.9 m off the centre"},
        {{0.3, -0.5, 9.0}, glm::normalize(glm::dvec3(0.2, 0.1, 1.0)), 100.0, "from inside"},
        {{0.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 10.5, "ends inside"},
        {{0.0, 0.5, 0.0}, glm::normalize(glm::dvec3(0.05, 0.0, 1.0)), 9.0, "ends inside, off the centre"},
    };
    for (const Ray& ray : rays) {
        const double want = PuffNumeric(ray.ro, ray.rd, ray.tMax, cr, sigma, 1024 * 16);
        const float got = kernel.VxFogPuffDepth(glm::vec3(ray.ro), glm::vec3(ray.rd), static_cast<float>(ray.tMax), crf, static_cast<float>(sigma));
        ExpectClose(got, want, ray.what);
    }
    // The centre chord: sigma * 4r / 3.
    EXPECT_NEAR(kernel.VxFogPuffDepth(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f), 100.0f, crf, 0.4f), 0.4 * 4.0 * 2.0 / 3.0, 1.0e-5);
    // Missing, behind the ray and cut before the sphere: nothing.
    EXPECT_EQ(kernel.VxFogPuffDepth(glm::vec3(3.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), 100.0f, crf, 0.4f), 0.0f);
    EXPECT_EQ(kernel.VxFogPuffDepth(glm::vec3(0.0f, 0.0f, 20.0f), glm::vec3(0.0f, 0.0f, 1.0f), 100.0f, crf, 0.4f), 0.0f);
    EXPECT_EQ(kernel.VxFogPuffDepth(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f), 7.0f, crf, 0.4f), 0.0f);
    // Far from the camera the closed form keeps its precision.
    ExpectClose(kernel.VxFogPuffDepth(glm::vec3(0.0f, 0.5f, -400.0f), glm::vec3(0.0f, 0.0f, 1.0f), 1000.0f, crf, 0.4f),
                PuffNumeric(glm::dvec3(0.0, 0.5, 9.0 - 2.0), glm::dvec3(0.0, 0.0, 1.0), 6.0, cr, sigma, 16384), "from 410 m");
}

TEST(FogShading, OverlappingPuffsKeepTheCap) {
    FogKernel kernel;
    // Eight identical puffs of a 1.2 m blast at 0.5 s (full strength), as fx::FogPuffs builds them.
    const float t = 0.5f;
    const float r = vortex::fx::FogPuffs::RadiusAt(1.2f, t);
    const float sigma = vortex::fx::FogPuffs::StrengthAt(t) * 0.75f / r;
    const glm::vec4 cr(0.0f, 0.0f, 10.0f, r);
    float sum = 0.0f;
    for (int i = 0; i < FogKernel::VX_MAX_FOG_PUFFS; ++i) sum += kernel.VxFogPuffDepth(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f), 100.0f, cr, sigma);
    EXPECT_NEAR(sum / FogKernel::VX_MAX_FOG_PUFFS, 1.0f, 1.0e-4f);   // one fresh puff's centre depth is 1
    const float depth = std::min(sum, FogKernel::VX_FOG_PUFF_MAX_DEPTH);
    EXPECT_GE(std::exp(-depth), 0.35f - 1.0e-6f);
    EXPECT_EQ(static_cast<uint32_t>(FogKernel::VX_MAX_FOG_PUFFS), vortex::fx::FogPuffs::kSlots);
}
