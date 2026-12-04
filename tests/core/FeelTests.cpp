// Combat feel (fx-budget.md "Combat feel"): the damage vignette from the hit history, the hit marker's state, and the
// dispersion burst's count, sides and repeatability. No GPU.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

import vortex.fx;

using vortex::fx::DamageVignette;
using vortex::fx::DispersionDesc;
using vortex::fx::DispersionStyle;
using vortex::fx::HitMarker;
using vortex::fx::HitMarkerSample;
using vortex::fx::kMaxDispersionParticles;
using vortex::fx::MakeDispersion;
using vortex::fx::ParticleDesc;
using vortex::fx::ParticleSystem;
using vortex::fx::VignetteSample;

namespace {
    /// The highest pulse over the first `seconds` after a hit at 0, sampled every millisecond.
    float PeakOf(const DamageVignette& v, double seconds) {
        float best = 0.0f;
        for (double t = 0.0; t <= seconds; t += 0.001) best = std::max(best, v.Pulse(t));
        return best;
    }
}

TEST(DamageVignette, NothingBeforeTheFirstHit) {
    DamageVignette v;
    v.SetHealth(100.0f, 100.0f, false);
    EXPECT_EQ(v.Sample(5.0, 0.0f).strength, 0.0f);
    EXPECT_EQ(v.Pulses(), 0u);
}

TEST(DamageVignette, ALargerHitPulsesStrongerAndThePulseFadesOut) {
    DamageVignette small, large;
    small.Hurt(5.0f, 100.0f, 0.0);
    large.Hurt(40.0f, 100.0f, 0.0);
    const float a = PeakOf(small, 0.3), b = PeakOf(large, 0.3);
    EXPECT_GE(a, DamageVignette::kMinPeak - 0.01f);
    EXPECT_GT(b, a + 0.3f);
    EXPECT_LE(b, 1.0f);
    // Gone after 2 s at full health.
    EXPECT_EQ(large.Sample(2.0, 0.0f).strength, 0.0f);
    EXPECT_EQ(large.Pulses(), 1u);
}

TEST(DamageVignette, HitsInARowAddUpToAtMostOne) {
    DamageVignette v;
    v.Hurt(20.0f, 100.0f, 0.0);
    const float one = PeakOf(v, 0.1);
    v.Hurt(20.0f, 100.0f, 0.1);
    EXPECT_GT(v.Pulse(0.1 + DamageVignette::kRiseSeconds), one);
    for (int i = 0; i < 10; ++i) v.Hurt(60.0f, 100.0f, 0.2 + 0.01 * i);
    EXPECT_LE(v.Sample(0.35, 0.0f).strength, 1.0f);
    EXPECT_EQ(v.Pulses(), 12u);
}

TEST(DamageVignette, LowHealthKeepsAFaintEdgeAndDeathClearsIt) {
    DamageVignette v;
    v.SetHealth(60.0f, 100.0f, false);
    EXPECT_EQ(v.Sample(10.0, 0.0f).strength, 0.0f);
    v.SetHealth(30.0f, 100.0f, false);
    const float faint = v.Sample(10.0, 0.0f).strength;
    EXPECT_GT(faint, 0.05f);
    v.SetHealth(5.0f, 100.0f, false);
    const float lower = v.Sample(10.0, 0.0f).strength;
    EXPECT_GT(lower, faint);
    // Faint: never past the floor, well under a hit's pulse.
    EXPECT_LE(lower, DamageVignette::kLowHealthFloor + 1.0e-4f);
    v.SetHealth(0.0f, 100.0f, true);
    EXPECT_EQ(v.Sample(10.0, 0.0f).strength, 0.0f);
}

TEST(DamageVignette, TheDirectionTurnsWithTheCamera) {
    // The camera at yaw 0 looks down -z; a source at -z is in front (top edge), at +x on the right.
    DamageVignette front, right, none;
    front.Hurt(30.0f, 100.0f, 0.0, glm::vec2(0.0f, -1.0f));
    right.Hurt(30.0f, 100.0f, 0.0, glm::vec2(5.0f, 0.0f));
    none.Hurt(30.0f, 100.0f, 0.0);
    const VignetteSample f = front.Sample(0.1, 0.0f), r = right.Sample(0.1, 0.0f), n = none.Sample(0.1, 0.0f);
    EXPECT_LT(f.direction.y, -0.99f);
    EXPECT_GT(r.direction.x, 0.99f);
    EXPECT_GT(f.directionShare, 0.5f);
    EXPECT_EQ(n.directionShare, 0.0f);
    // Turned half round (yaw pi), the source in front is behind: the bottom edge.
    EXPECT_GT(front.Sample(0.1, 3.14159265f).direction.y, 0.99f);
}

TEST(HitMarker, AHitShowsBrieflyAndAKillLongerAndLarger) {
    HitMarker m;
    EXPECT_FALSE(m.Sample(0.0).visible);
    m.Hit(1.0);
    const HitMarkerSample hit = m.Sample(1.1);
    EXPECT_TRUE(hit.visible);
    EXPECT_FALSE(hit.kill);
    EXPECT_FALSE(m.Sample(1.0 + HitMarker::kHitSeconds + 0.01).visible);
    m.Kill(2.0);
    const HitMarkerSample kill = m.Sample(2.1);
    EXPECT_TRUE(kill.kill);
    EXPECT_GT(kill.scale, hit.scale * 1.4f);
    EXPECT_TRUE(m.Sample(2.0 + HitMarker::kHitSeconds + 0.05).visible);
    EXPECT_FALSE(m.Sample(2.0 + HitMarker::kKillSeconds + 0.01).visible);
    EXPECT_EQ(m.Hits(), 1u);
    EXPECT_EQ(m.Kills(), 1u);
}

TEST(HitMarker, AHitDuringAKillKeepsTheKillsMarker) {
    HitMarker m;
    m.Kill(0.0);
    m.Hit(0.1);
    const HitMarkerSample s = m.Sample(0.35);
    EXPECT_TRUE(s.visible);
    EXPECT_TRUE(s.kill);
    // The marker fades: less opaque near its end.
    EXPECT_LT(m.Sample(0.45).alpha, m.Sample(0.05).alpha);
}

TEST(Dispersion, EveryStyleStaysUnderTheCapOnTheNormalsSide) {
    std::vector<ParticleDesc> out;
    const glm::vec3 normal = glm::normalize(glm::vec3(0.3f, 0.2f, -0.9f));
    for (uint8_t style = 0; style < 4; ++style) {
        DispersionDesc d;
        d.position = glm::dvec3(10.0, 5.0, -3.0);
        d.normal = normal * 4.0f;   // any length
        d.style = static_cast<DispersionStyle>(style);
        MakeDispersion(d, 7u, out);
        SCOPED_TRACE(static_cast<int>(style));
        ASSERT_FALSE(out.empty());
        EXPECT_LE(out.size(), kMaxDispersionParticles);
        for (const ParticleDesc& p : out) {
            const float along = glm::dot(glm::normalize(p.velocity), normal);
            EXPECT_GE(along, -1.0e-4f);
            if (d.style == DispersionStyle::Pressure) EXPECT_LT(along, 0.2f);   // a ring along the surface
            EXPECT_GT(glm::dot(glm::vec3(p.position - d.position), normal), 0.0f);   // off the surface
            EXPECT_GT(p.lifetime, 0.0f);
            EXPECT_LE(p.lifetime, 1.0f);
        }
    }
}

TEST(Dispersion, StrengthScalesTheCountAndASeedRepeatsTheBurst) {
    std::vector<ParticleDesc> a, b, weak;
    DispersionDesc d;
    d.style = DispersionStyle::Metal;
    MakeDispersion(d, 42u, a);
    MakeDispersion(d, 42u, b);
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); ++i) EXPECT_EQ(a[i].velocity, b[i].velocity);
    EXPECT_EQ(a.size(), kMaxDispersionParticles);
    d.strength = 0.25f;
    MakeDispersion(d, 42u, weak);
    EXPECT_EQ(weak.size(), kMaxDispersionParticles / 4);
    d.strength = 0.0f;   // clamped to the weakest burst, never none
    MakeDispersion(d, 42u, weak);
    EXPECT_EQ(weak.size(), kMaxDispersionParticles / 4);
}

TEST(Dispersion, AFullPoolTakesOnlyWhatFits) {
    ParticleSystem particles(10);
    DispersionDesc d;
    EXPECT_EQ(vortex::fx::EmitDispersion(particles, d, 1u), 10u);
    EXPECT_EQ(particles.AliveCount(), 10u);
}

TEST(Dispersion, ScaleAddsFasterLargerParticlesUpToItsCap) {
    std::vector<ParticleDesc> plain, scaled, over;
    DispersionDesc d;
    d.style = DispersionStyle::Thermal;
    MakeDispersion(d, 9u, plain);
    d.scale = vortex::fx::kMaxDispersionScale;
    MakeDispersion(d, 9u, scaled);
    EXPECT_EQ(scaled.size(), vortex::fx::kMaxScaledDispersionParticles);
    EXPECT_GT(scaled.size(), plain.size());
    EXPECT_GT(scaled.front().sizeStart, plain.front().sizeStart);
    EXPECT_GT(glm::length(scaled.front().velocity), glm::length(plain.front().velocity));
    d.scale = 4.0f;   // clamped
    MakeDispersion(d, 9u, over);
    EXPECT_EQ(over.size(), vortex::fx::kMaxScaledDispersionParticles);
}
