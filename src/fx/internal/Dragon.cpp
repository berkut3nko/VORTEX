module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

module vortex.fx;

namespace vortex::fx {

    namespace {
        constexpr float kPi = 3.14159265f;
        constexpr int kDense = 4096;   // the curve's samples before it is spaced evenly

        uint32_t Mix(uint32_t h) {
            h ^= h >> 16;
            h *= 0x7feb352du;
            h ^= h >> 15;
            h *= 0x846ca68bu;
            h ^= h >> 16;
            return h;
        }

        float Unit(uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

        float WrapAngle(float a) {
            while (a > kPi) a -= 2.0f * kPi;
            while (a < -kPi) a += 2.0f * kPi;
            return a;
        }

        float YawOf(glm::vec2 dir) { return std::atan2(-dir.x, -dir.y); }

        float Smooth(float a, float b, float x) {
            const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }
    }

    bool DragonRoute::Build(const DragonRouteDesc& desc, const DragonGround& ground) {
        *this = DragonRoute{};
        if (desc.ring < 10.0f || desc.speed < 1.0f || !ground) return false;
        m_Desc = desc;
        m_Desc.bob = std::clamp(desc.bob, 0.0f, std::max(desc.clearance, 0.0f) * 0.5f);
        m_Desc.climb = std::max(desc.climb, 0.02f);
        m_Desc.look = std::max(desc.look, 0.0f);

        // The curve in x, z. Two points farther apart than a ring: a figure eight (the lemniscate of Gerono) along the
        // line between them, each loop passing `ring` m beyond its point and `ring` m to each side of it. Else one circle.
        const glm::vec2 k = desc.keep, s = desc.summit;
        const float half = 0.5f * glm::length(s - k);
        const glm::vec2 c = 0.5f * (k + s);
        std::vector<glm::vec2> dense(kDense);
        if (half < desc.ring) {
            const float r = half + desc.ring;
            for (int i = 0; i < kDense; ++i) {
                const float t = 2.0f * kPi * static_cast<float>(i) / kDense;
                dense[i] = c + r * glm::vec2(std::cos(t), std::sin(t));
            }
        } else {
            const glm::vec2 u = (s - k) / (2.0f * half), v(-u.y, u.x);
            const float a = half + desc.ring;
            const float q = half / a;
            const float b = desc.ring / (q * std::sqrt(1.0f - q * q));
            for (int i = 0; i < kDense; ++i) {
                const float t = 2.0f * kPi * static_cast<float>(i) / kDense;
                dense[i] = c + u * (a * std::sin(t)) + v * (b * std::sin(t) * std::cos(t));
            }
        }
        // Spaced evenly along its length.
        std::vector<float> run(kDense + 1, 0.0f);
        for (int i = 0; i < kDense; ++i) run[i + 1] = run[i] + glm::length(dense[(i + 1) % kDense] - dense[i]);
        m_Length = run[kDense];
        const float ds = m_Length / kDragonSamples;
        std::vector<glm::vec2> flat(kDragonSamples);
        int j = 0;
        for (int i = 0; i < kDragonSamples; ++i) {
            const float want = ds * static_cast<float>(i);
            while (j < kDense - 1 && run[j + 1] < want) ++j;
            const float span = std::max(run[j + 1] - run[j], 1.0e-6f);
            flat[i] = glm::mix(dense[j], dense[(j + 1) % kDense], std::clamp((want - run[j]) / span, 0.0f, 1.0f));
        }

        // The ground the route keeps clear of: the highest of 17 samples within `look` m of each point.
        std::vector<float> under(kDragonSamples);
        for (int i = 0; i < kDragonSamples; ++i) {
            float high = ground(flat[i].x, flat[i].y);
            for (int d = 0; d < 8; ++d) {
                const float t = 2.0f * kPi * static_cast<float>(d) / 8.0f;
                const glm::vec2 dir(std::cos(t), std::sin(t));
                for (const float r : {0.5f * m_Desc.look, m_Desc.look}) {
                    if (r <= 0.0f) continue;
                    const glm::vec2 p = flat[i] + dir * r;
                    high = std::max(high, ground(p.x, p.y));
                }
            }
            under[i] = high;
        }
        // The lowest height that is over that ground everywhere and climbs or descends at most `climb`: the upper
        // envelope of cones round the floor, by two sweeps of two laps each way (the route is closed).
        std::vector<float> lift = under;
        const float drop = m_Desc.climb * ds;
        for (int n = 1; n < 2 * kDragonSamples; ++n) {
            const int i = n % kDragonSamples, p = (n - 1) % kDragonSamples;
            lift[i] = std::max(lift[i], lift[p] - drop);
        }
        for (int n = 2 * kDragonSamples - 2; n >= 0; --n) {
            const int i = n % kDragonSamples, p = (n + 1) % kDragonSamples;
            lift[i] = std::max(lift[i], lift[p] - drop);
        }

        m_Points.resize(kDragonSamples);
        m_MinY = 1.0e30f;
        m_MaxY = -1.0e30f;
        m_MinClearance = 1.0e30f;
        m_BoundsMin = glm::vec2(1.0e30f);
        m_BoundsMax = glm::vec2(-1.0e30f);
        for (int i = 0; i < kDragonSamples; ++i) {
            const float wave = std::sin(2.0f * kPi * 3.0f * static_cast<float>(i) / kDragonSamples);   // three swells a lap
            const float y = lift[i] + m_Desc.clearance + m_Desc.bob * wave;
            m_Points[i] = glm::vec3(flat[i].x, y, flat[i].y);
            m_MinY = std::min(m_MinY, y);
            m_MaxY = std::max(m_MaxY, y);
            m_MinClearance = std::min(m_MinClearance, y - under[i]);
            m_BoundsMin = glm::min(m_BoundsMin, flat[i]);
            m_BoundsMax = glm::max(m_BoundsMax, flat[i]);
        }
        const uint32_t h = Mix(desc.seed ^ 0xd7a90e11u);
        m_Phase = Unit(h);
        m_Reverse = (Mix(h) & 1u) != 0;
        return true;
    }

    glm::vec3 DragonRoute::PointAt(double metres) const {
        const double lap = static_cast<double>(m_Length);
        double m = std::fmod(metres, lap);
        if (m < 0.0) m += lap;
        const double at = m / lap * kDragonSamples;
        const int i = std::min(static_cast<int>(at), kDragonSamples - 1);
        const float f = static_cast<float>(at - i);
        return glm::mix(m_Points[i], m_Points[(i + 1) % kDragonSamples], f);
    }

    DragonPose DragonRoute::At(double time) const {
        DragonPose pose;
        if (!Valid()) return pose;
        const double lap = static_cast<double>(LapSeconds());
        double lapTime = std::fmod(time / lap + static_cast<double>(m_Phase), 1.0);
        if (lapTime < 0.0) lapTime += 1.0;
        const double sign = m_Reverse ? -1.0 : 1.0;
        const double here = (m_Reverse ? 1.0 - lapTime : lapTime) * static_cast<double>(m_Length);
        // Directions over 0.75 s of flight each way: a smooth heading on the evenly spaced points.
        const double h = static_cast<double>(m_Desc.speed) * 0.75;
        const glm::vec3 at = PointAt(here);
        const glm::vec3 ahead = PointAt(here + sign * h), behind = PointAt(here - sign * h);
        const glm::vec3 far = PointAt(here + sign * 2.0 * h), back = PointAt(here - sign * 2.0 * h);
        const glm::vec3 vel = (ahead - behind) * (m_Desc.speed / static_cast<float>(2.0 * h));
        const float flat = std::max(glm::length(glm::vec2(vel.x, vel.z)), 1.0e-3f);
        pose.position = at;
        pose.speed = m_Desc.speed;
        pose.yaw = YawOf(glm::vec2(vel.x, vel.z));
        pose.pitch = std::atan2(vel.y, flat);
        // The bank of a coordinated turn: tan(bank) = v * turn rate / g, at most 40 degrees.
        const float turn = WrapAngle(YawOf(glm::vec2(far.x - at.x, far.z - at.z)) - YawOf(glm::vec2(at.x - back.x, at.z - back.z)));
        const float rate = turn / (2.0f * static_cast<float>(h) / m_Desc.speed);
        pose.bank = std::clamp(std::atan(m_Desc.speed * rate / 9.81f), -0.7f, 0.7f);
        // Beats for 5 s of each 14 s, then a glide; a climb of more than 1-2.5 m/s always beats.
        const uint32_t h2 = Mix(m_Desc.seed ^ 0x51ed270bu);
        const double cycleAt = std::fmod(time + static_cast<double>(Unit(h2)) * kDragonGlideCycle, static_cast<double>(kDragonGlideCycle));
        const float x = static_cast<float>(cycleAt < 0.0 ? cycleAt + kDragonGlideCycle : cycleAt);
        float glide = Smooth(5.0f, 5.6f, x) * (1.0f - Smooth(13.4f, 14.0f, x));
        glide *= 1.0f - Smooth(1.0f, 2.5f, vel.y);
        pose.glide = glide;
        const double beat = std::fmod(time / static_cast<double>(kDragonBeatSeconds), 1.0);
        pose.wing = std::sin(2.0f * kPi * static_cast<float>(beat)) * (1.0f - glide);
        return pose;
    }
}
