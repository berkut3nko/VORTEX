module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

module vortex.fx;

namespace vortex::fx {

    namespace {
        constexpr float kTwoPi = 6.2831853f;

        /// A small integer hash (lowbias32): the bursts are the same for a seed on every machine.
        uint32_t Mix(uint32_t x) {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        /// 0..1 from the seed's next state.
        float Unit(uint32_t& state) {
            state = Mix(state + 0x9e3779b9u);
            return static_cast<float>(state >> 8) * (1.0f / 16777216.0f);
        }

        /// Two unit vectors at right angles to `n` (unit).
        void Basis(const glm::vec3& n, glm::vec3& u, glm::vec3& v) {
            const glm::vec3 a = std::abs(n.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            u = glm::normalize(glm::cross(a, n));
            v = glm::cross(n, u);
        }

        /// A direction within `halfAngle` of `n`, spread evenly over the cone's solid angle.
        glm::vec3 InCone(const glm::vec3& n, const glm::vec3& u, const glm::vec3& v, float halfAngle, uint32_t& state) {
            const float cosMax = std::cos(halfAngle);
            const float c = 1.0f - Unit(state) * (1.0f - cosMax);
            const float s = std::sqrt(std::max(0.0f, 1.0f - c * c));
            const float a = Unit(state) * kTwoPi;
            return n * c + (u * std::cos(a) + v * std::sin(a)) * s;
        }
    }

    // --- the damage vignette -------------------------------------------------------------------------------------

    float DamageVignette::Pulse(double seconds) const {
        const float t = static_cast<float>(seconds - m_At);
        if (t < 0.0f || m_Peak <= 0.0f) return 0.0f;
        if (t < kRiseSeconds) return m_Peak * t / kRiseSeconds;
        const float v = m_Peak * std::exp(-(t - kRiseSeconds) / kDecaySeconds);
        return v < 0.01f ? 0.0f : v;
    }

    void DamageVignette::Hurt(float amount, float maxHealth, double seconds, std::optional<glm::vec2> from) {
        if (!(amount > 0.0f)) return;
        const float share = maxHealth > 0.0f ? amount / (kFullHitShare * maxHealth) : 1.0f;
        const float peak = std::clamp(kMinPeak + (1.0f - kMinPeak) * share, kMinPeak, 1.0f);
        // A hit during a pulse adds half its own peak to what is left, never less than its own peak.
        const float now = Pulse(seconds);
        m_Peak = std::min(1.0f, std::max(peak, now + 0.5f * peak));
        m_At = seconds;
        m_HasFrom = from.has_value() && glm::length(*from) > 1.0e-4f;
        if (m_HasFrom) m_From = glm::normalize(*from);
        ++m_Pulses;
        m_PeakSoFar = std::max(m_PeakSoFar, m_Peak);
    }

    void DamageVignette::SetHealth(float health, float maxHealth, bool dead) {
        const float share = maxHealth > 0.0f ? std::clamp(health / maxHealth, 0.0f, 1.0f) : 1.0f;
        if (dead || share >= kLowHealthShare) {
            m_Floor = 0.0f;
            return;
        }
        // Faint at the threshold, kLowHealthFloor at no health.
        m_Floor = kLowHealthFloor * (0.4f + 0.6f * (1.0f - share / kLowHealthShare));
    }

    VignetteSample DamageVignette::Sample(double seconds, float yaw) const {
        VignetteSample s;
        const float pulse = Pulse(seconds);
        // The floor beats slowly (about 70 a minute) by a quarter of itself.
        const float beat = m_Floor > 0.0f ? m_Floor * (0.875f + 0.125f * std::sin(static_cast<float>(seconds) * 7.3f)) : 0.0f;
        s.strength = std::min(1.0f, std::max(pulse, beat));
        if (m_HasFrom && pulse > 0.0f) {
            // graphics::Camera: forward (-sin yaw, -cos yaw), right (cos yaw, -sin yaw) on x / z. Screen y grows down,
            // so a source in front lights the top edge.
            const glm::vec2 forward(-std::sin(yaw), -std::cos(yaw));
            const glm::vec2 right(std::cos(yaw), -std::sin(yaw));
            const glm::vec2 d(glm::dot(m_From, right), -glm::dot(m_From, forward));
            const float length = glm::length(d);
            if (length > 1.0e-4f) {
                s.direction = d / length;
                s.directionShare = kDirectionShare * (pulse / std::max(s.strength, 1.0e-4f));
            }
        }
        return s;
    }

    // --- the hit marker ------------------------------------------------------------------------------------------

    void HitMarker::Hit(double seconds) {
        ++m_Hits;
        // A kill still showing keeps its marker.
        if (m_Kill && seconds - m_At < kKillSeconds) return;
        m_At = seconds;
        m_Kill = false;
    }

    void HitMarker::Kill(double seconds) {
        ++m_Kills;
        m_At = seconds;
        m_Kill = true;
    }

    HitMarkerSample HitMarker::Sample(double seconds) const {
        HitMarkerSample s;
        const float life = m_Kill ? kKillSeconds : kHitSeconds;
        const float t = static_cast<float>(seconds - m_At);
        if (t < 0.0f || t >= life) return s;
        const float k = t / life;
        s.visible = true;
        s.kill = m_Kill;
        s.alpha = 1.0f - k * k;
        // A pop: 30 % larger at the start, settling in the first fifth.
        const float pop = 1.0f + 0.3f * std::max(0.0f, 1.0f - k * 5.0f);
        s.scale = (m_Kill ? kKillScale : 1.0f) * pop;
        return s;
    }

    // --- the dispersion burst ------------------------------------------------------------------------------------

    void MakeDispersion(const DispersionDesc& desc, uint32_t seed, std::vector<ParticleDesc>& out) {
        out.clear();
        glm::vec3 n = desc.normal;
        n = glm::length(n) > 1.0e-4f ? glm::normalize(n) : glm::vec3(0.0f, 1.0f, 0.0f);
        glm::vec3 u, v;
        Basis(n, u, v);
        const float strength = std::clamp(desc.strength, 0.25f, 1.0f);
        const float scale = std::clamp(desc.scale, 1.0f, kMaxDispersionScale);
        const auto count = static_cast<uint32_t>(std::lround(static_cast<float>(kMaxDispersionParticles) * strength * scale));
        uint32_t state = Mix(seed ^ 0x5bd1e995u);
        // Off the surface by 5 cm, so a particle that collides does not start inside the voxel it hit.
        const glm::dvec3 origin = desc.position + glm::dvec3(n * 0.05f);
        const glm::vec3 c = desc.colour;
        for (uint32_t i = 0; i < count; ++i) {
            ParticleDesc p;
            p.position = origin;
            const float r = Unit(state);
            switch (desc.style) {
                case DispersionStyle::Metal: {
                    // Sparks: white-hot cores in the element's tint, fast, gone at the first contact.
                    p.velocity = InCone(n, u, v, 1.05f, state) * (4.0f + 5.0f * r);
                    p.colorStart = glm::vec4(glm::mix(glm::vec3(1.0f, 0.85f, 0.55f), c, 0.3f), 1.0f);
                    p.colorEnd = glm::vec4(glm::mix(glm::vec3(0.9f, 0.3f, 0.05f), c, 0.3f), 0.0f);
                    p.sizeStart = 0.045f;
                    p.sizeEnd = 0.02f;
                    p.lifetime = 0.3f + 0.15f * Unit(state);
                    p.gravity = 1.0f;
                    p.drag = 0.6f;
                    p.emissive = 4.0f;
                    p.flags = ParticleFlag_Additive | ParticleFlag_Collide | ParticleFlag_DieOnCollide;
                    break;
                }
                case DispersionStyle::Thermal: {
                    // Embers: out over the surface, then rising and fading to a dark red.
                    p.velocity = InCone(n, u, v, 1.4f, state) * (1.5f + 2.5f * r);
                    p.colorStart = glm::vec4(glm::mix(glm::vec3(1.0f, 0.6f, 0.15f), c, 0.4f), 1.0f);
                    p.colorEnd = glm::vec4(0.5f, 0.08f, 0.02f, 0.0f);
                    p.sizeStart = 0.08f;
                    p.sizeEnd = 0.03f;
                    p.lifetime = 0.55f + 0.3f * Unit(state);
                    p.gravity = -0.35f;
                    p.drag = 1.8f;
                    p.emissive = 3.0f;
                    p.flags = ParticleFlag_Additive | ParticleFlag_SoftDisc;
                    break;
                }
                case DispersionStyle::Pressure: {
                    // A ring of dust along the surface, a little off it, slowed by the air.
                    const float a = (static_cast<float>(i) + 0.5f * Unit(state)) * (kTwoPi / static_cast<float>(count));
                    const glm::vec3 along = u * std::cos(a) + v * std::sin(a);
                    p.velocity = (along + n * (0.15f * Unit(state))) * (3.0f + 3.0f * r);
                    p.colorStart = glm::vec4(glm::mix(glm::vec3(0.75f, 0.75f, 0.72f), c, 0.35f), 0.55f);
                    p.colorEnd = glm::vec4(glm::mix(glm::vec3(0.75f, 0.75f, 0.72f), c, 0.35f), 0.0f);
                    p.sizeStart = 0.15f;
                    p.sizeEnd = 0.45f;
                    p.lifetime = 0.45f + 0.2f * Unit(state);
                    p.gravity = 0.0f;
                    p.drag = 3.5f;
                    p.flags = ParticleFlag_SoftDisc;
                    break;
                }
                case DispersionStyle::Frost: {
                    // Shards: crisp, pale, falling and bouncing once or twice.
                    p.velocity = InCone(n, u, v, 1.3f, state) * (2.0f + 3.0f * r);
                    p.colorStart = glm::vec4(glm::mix(glm::vec3(0.85f, 0.95f, 1.0f), c, 0.3f), 0.95f);
                    p.colorEnd = glm::vec4(glm::mix(glm::vec3(0.85f, 0.95f, 1.0f), c, 0.3f), 0.0f);
                    p.sizeStart = 0.06f;
                    p.sizeEnd = 0.04f;
                    p.lifetime = 0.5f + 0.25f * Unit(state);
                    p.gravity = 1.0f;
                    p.bounce = 0.3f;
                    p.emissive = 0.6f;
                    p.flags = ParticleFlag_Collide;
                    break;
                }
            }
            p.velocity *= scale;
            p.sizeStart *= scale;
            p.sizeEnd *= scale;
            out.push_back(p);
        }
    }

    uint32_t EmitDispersion(ParticleSystem& particles, const DispersionDesc& desc, uint32_t seed) {
        static thread_local std::vector<ParticleDesc> scratch;
        MakeDispersion(desc, seed, scratch);
        uint32_t taken = 0;
        for (const ParticleDesc& p : scratch) taken += particles.Emit(p) ? 1u : 0u;
        return taken;
    }
}
