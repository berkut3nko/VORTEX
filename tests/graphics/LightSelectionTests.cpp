// The shadowed point lights the lighting pass loops over (SelectShadowedLights): lights outside
// the view frustum are left out, the nearest stay up to the cap, in input order.

#include <gtest/gtest.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

import vortex.math;
import vortex.graphics;

using namespace vortex;
using vortex::graphics::Camera;
using vortex::graphics::kMaxWaterGlows;
using vortex::graphics::PointLight;
using vortex::graphics::SelectShadowedLights;

namespace {
    // The render origin is away from the world origin, as in the game.
    const glm::dvec3 kOrigin(1000.0, 0.0, -2000.0);
    const glm::dvec3 kCamera(1010.0, 5.0, -2010.0);

    /// The frustum of a camera at kCamera looking along -z, relative to kOrigin (as the renderer builds it).
    math::Frustum ViewFrustum() {
        const glm::vec3 eye(kCamera - kOrigin);
        const glm::mat4 view = glm::lookAt(eye, eye + glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::mat4 proj = math::PerspectiveReverseZ(glm::radians(70.0f), 16.0f / 9.0f, 0.05f);
        return math::Frustum::FromViewProjection(proj * view);
    }

    PointLight Light(const glm::dvec3& offset, float radius, bool effect = false) {
        PointLight light;
        light.position = kCamera + offset;
        light.radius = radius;
        light.effect = effect;
        return light;
    }

    std::vector<uint32_t> Select(const std::vector<PointLight>& lights, uint32_t cap) {
        std::vector<uint32_t> out;
        std::vector<float> scratch;
        SelectShadowedLights(lights, kOrigin, kCamera, ViewFrustum(), cap, out, scratch);
        return out;
    }
}

TEST(LightSelection, LightsBehindTheCameraAreLeftOutUnlessTheyReachTheView) {
    const std::vector<PointLight> lights = {
        Light({0.0, 0.0, -20.0}, 8.0f),    // in front
        Light({0.0, 0.0, 30.0}, 8.0f),     // behind, out of reach of the view
        Light({0.0, 0.0, 6.0}, 8.0f),      // behind, its sphere holds the camera
        Light({200.0, 0.0, 0.0}, 8.0f),    // far to the side
        Light({0.0, 0.0, -20.0}, 8.0f, true),   // an effect light: the composite pass draws it
    };
    EXPECT_EQ(Select(lights, 32), (std::vector<uint32_t>{0, 2}));
}

// goblin-mines.md "The visual style": a light with a reach is left out once the camera is that far from it.
TEST(LightSelection, ALightPastItsReachIsLeftOut) {
    std::vector<PointLight> lights = {Light({0.0, 0.0, -44.0}, 8.0f), Light({0.0, 0.0, -46.0}, 8.0f), Light({0.0, 0.0, -46.0}, 8.0f)};
    lights[0].reach = 45.0f;
    lights[1].reach = 45.0f;
    EXPECT_EQ(Select(lights, 32), (std::vector<uint32_t>{0, 2}));
}

TEST(LightSelection, ASphereThatTouchesTheFrustumFromOutsideStays) {
    // 10 m to the right of the right plane's line at 20 m ahead (half width 20 * tan(35 deg) * 16/9 = 24.9 m), radius 12.
    const std::vector<PointLight> lights = {Light({35.0, 0.0, -20.0}, 12.0f), Light({35.0, 0.0, -20.0}, 2.0f)};
    EXPECT_EQ(Select(lights, 32), (std::vector<uint32_t>{0}));
}

TEST(LightSelection, TheCapKeepsTheNearestInInputOrder) {
    std::vector<PointLight> lights;
    for (int i = 0; i < 40; ++i) lights.push_back(Light({0.0, 0.0, -100.0 + 2.0 * i}, 4.0f));   // index 39 is the nearest
    const std::vector<uint32_t> out = Select(lights, 8);
    std::vector<uint32_t> expected;
    for (uint32_t i = 32; i < 40; ++i) expected.push_back(i);
    EXPECT_EQ(out, expected);
}

TEST(LightSelection, NearestIsMeasuredToTheSphereAndTiesGoByIndex) {
    const std::vector<PointLight> lights = {
        Light({0.0, 0.0, -30.0}, 4.0f),    // 26 m to its sphere
        Light({0.0, 0.0, -40.0}, 20.0f),   // 20 m to its sphere
        Light({0.0, 0.0, -30.0}, 4.0f),    // ties with 0
    };
    EXPECT_EQ(Select(lights, 2), (std::vector<uint32_t>{0, 1}));
    EXPECT_EQ(Select(lights, 0), (std::vector<uint32_t>{}));
}

TEST(WaterGlows, TheNearestLampsInReachAndNoEffectLight) {
    std::vector<uint32_t> out;
    SelectWaterGlows(std::vector<PointLight>{
                         Light({0.0, 0.0, 12.0}, 8.0f),         // behind the camera: its glow still lights the water
                         Light({0.0, 0.0, -30.0}, 8.0f),        // its sphere ends 22 m away
                         Light({3.0, 0.0, 0.0}, 8.0f),
                         Light({1.0, 0.0, 0.0}, 8.0f, true),    // an effect light
                         Light({2.0, 0.0, 0.0}, 0.0f),          // no light
                     },
                     kCamera, 16.0f, out);
    EXPECT_EQ(out, (std::vector<uint32_t>{2, 0}));
}

TEST(WaterGlows, AtMostTheRecordsOfAFrame) {
    std::vector<PointLight> lights;
    for (int i = 0; i < 20; ++i) lights.push_back(Light({20.0 - i, 0.0, 0.0}, 8.0f));   // index 19 is the nearest
    std::vector<uint32_t> out;
    SelectWaterGlows(lights, kCamera, 16.0f, out);
    ASSERT_EQ(out.size(), static_cast<size_t>(kMaxWaterGlows));
    EXPECT_EQ(out.front(), 19u);
    EXPECT_EQ(out.back(), 12u);
}

TEST(WaterGlows, TheNearPlaneReachIsItsCornerDistance) {
    Camera camera;
    camera.fovY = glm::radians(90.0f);
    camera.nearPlane = 0.1f;
    EXPECT_NEAR(NearPlaneReach(camera, 1.0f), 0.1f * std::sqrt(3.0f), 1e-6f);
    EXPECT_GT(NearPlaneReach(camera, 16.0f / 9.0f), NearPlaneReach(camera, 1.0f));
}
