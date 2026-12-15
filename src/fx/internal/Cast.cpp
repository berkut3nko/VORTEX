module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

module vortex.fx;

namespace vortex::fx {

    namespace {
        constexpr float kTwoPi = 6.2831853f;
        constexpr float kRingStart = 0.35f;     // the ring is whole at this charge
        constexpr float kStrokeShare = 0.15f;   // each glyph stroke then takes this much of the charge
        constexpr int kRingPoints = 20;
        constexpr float kGlyphSpacing = 0.18f;  // between the dots of a glyph stroke, in rune radii

        uint32_t Mix(uint32_t x) {
            x ^= x >> 16;
            x *= 0x7feb352du;
            x ^= x >> 15;
            x *= 0x846ca68bu;
            x ^= x >> 16;
            return x;
        }

        float Unit(uint32_t& state) {
            state = Mix(state + 0x9e3779b9u);
            return static_cast<float>(state >> 8) * (1.0f / 16777216.0f);
        }

        struct Stroke {
            glm::vec2 a, b;
        };
        using Glyph = std::array<Stroke, kRuneStrokes - 1>;

        // One glyph per element, in rune radii (x right, y up): Metal a diamond (a knit plate), Thermal a flame
        // triangle, Pressure an arrow (a shove), Frost a snowflake.
        constexpr std::array<Glyph, 4> kGlyphs = {{
            {{{{0.0f, 0.62f}, {0.62f, 0.0f}}, {{0.62f, 0.0f}, {0.0f, -0.62f}}, {{0.0f, -0.62f}, {-0.62f, 0.0f}}, {{-0.62f, 0.0f}, {0.0f, 0.62f}}}},
            {{{{-0.55f, -0.4f}, {0.0f, 0.62f}}, {{0.0f, 0.62f}, {0.55f, -0.4f}}, {{0.55f, -0.4f}, {-0.55f, -0.4f}}, {{0.0f, -0.4f}, {0.0f, 0.2f}}}},
            {{{{-0.62f, 0.0f}, {0.62f, 0.0f}}, {{0.62f, 0.0f}, {0.25f, 0.35f}}, {{0.62f, 0.0f}, {0.25f, -0.35f}}, {{-0.45f, 0.4f}, {-0.45f, -0.4f}}}},
            {{{{0.0f, -0.65f}, {0.0f, 0.65f}}, {{-0.56f, -0.33f}, {0.56f, 0.33f}}, {{-0.56f, 0.33f}, {0.56f, -0.33f}}, {{-0.2f, 0.45f}, {0.2f, 0.45f}}}},
        }};

        /// The rune's plane: `u` right, `v` up, both at right angles to the facing.
        void Plane(const ChargeRuneDesc& d, glm::vec3& f, glm::vec3& u, glm::vec3& v) {
            f = glm::length(d.facing) > 1.0e-4f ? glm::normalize(d.facing) : glm::vec3(0.0f, 0.0f, -1.0f);
            glm::vec3 up = d.up;
            if (glm::length(glm::cross(f, up)) < 1.0e-3f) up = std::abs(f.y) < 0.9f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            u = glm::normalize(glm::cross(f, up));
            v = glm::cross(u, f);
        }

        ParticleDesc Dot(const glm::dvec3& at, const glm::vec3& colour, float size, float emissive, float lifetime) {
            ParticleDesc p;
            p.position = at;
            p.colorStart = glm::vec4(colour, 1.0f);
            p.colorEnd = p.colorStart;            // made again every frame: no fade inside its one frame
            p.sizeStart = size;
            p.sizeEnd = size;
            p.lifetime = lifetime;
            p.gravity = 0.0f;
            p.emissive = emissive;
            p.flags = ParticleFlag_Additive | ParticleFlag_Unlit;
            return p;
        }
    }

    float ChargeLevel(float heldSeconds) {
        if (!(heldSeconds > 0.0f)) return 0.0f;
        return std::min(1.0f, heldSeconds / kChargeSeconds);
    }

    float ChargeLookScale(bool charging) { return charging ? kChargeLookScale : 1.0f; }

    float ChillLookScale(uint8_t slowQ) { return static_cast<float>(16 - std::min<int>(slowQ, 16)) / 16.0f; }

    float RuneStrokeProgress(float charge, uint32_t stroke) {
        if (stroke >= kRuneStrokes || !(charge > 0.0f)) return 0.0f;
        if (stroke == 0) return std::min(1.0f, charge / kRingStart);
        const float start = kRingStart + kStrokeShare * static_cast<float>(stroke - 1);
        return std::clamp((charge - start) / kStrokeShare, 0.0f, 1.0f);
    }

    float RuneRadius(float baseRadius, float charge, float seconds) {
        charge = std::clamp(charge, 0.0f, 1.0f);
        float r = baseRadius * (1.0f + (kRuneGrowth - 1.0f) * charge);
        if (charge >= 1.0f) r *= 1.0f + 0.06f * std::sin(seconds * kTwoPi * 3.0f);
        return r;
    }

    void MakeChargeRune(const ChargeRuneDesc& d, std::vector<ParticleDesc>& out) {
        out.clear();
        glm::vec3 f, u, v;
        Plane(d, f, u, v);
        const float charge = std::clamp(d.charge, 0.0f, 1.0f);
        const bool full = charge >= 1.0f;
        const float radius = RuneRadius(d.radius, charge, d.seconds);
        const float beat = full ? 0.5f + 0.5f * std::sin(d.seconds * kTwoPi * 3.0f) : 0.0f;
        const float glow = 0.8f + 0.6f * charge + 0.6f * beat;
        const glm::vec3 c = d.colour;
        const glm::vec3 hot = glm::mix(c, glm::vec3(1.0f), 0.35f);
        const auto at = [&](glm::vec2 p) { return d.centre + glm::dvec3((u * p.x + v * p.y) * radius); };
        const auto push = [&](const ParticleDesc& p) {
            if (out.size() < kMaxRuneParticles) out.push_back(p);
        };

        // The core: grows with the charge.
        ParticleDesc core = Dot(d.centre, c, radius * (0.25f + 0.5f * charge), 0.4f + 0.6f * charge + 0.5f * beat, d.lifetime);
        core.flags |= ParticleFlag_SoftDisc;
        push(core);
        glm::vec2 pen(0.0f);
        bool drawing = false;
        // The ring: drawn from the top, turning slowly.
        const float ring = RuneStrokeProgress(charge, 0);
        const float turn = d.seconds * 0.9f;
        for (int k = 0; k < kRingPoints; ++k) {
            const float share = static_cast<float>(k) / kRingPoints;
            if (share > ring) break;
            const float a = kTwoPi * 0.25f - share * kTwoPi + turn;
            const glm::vec2 p(std::cos(a), std::sin(a));
            push(Dot(at(p), c, radius * 0.12f, glow, d.lifetime));
            pen = p;
            drawing = ring < 1.0f;
        }
        // The glyph, stroke by stroke.
        const Glyph& glyph = kGlyphs[d.glyph & 3u];
        for (uint32_t s = 1; s < kRuneStrokes; ++s) {
            const float progress = RuneStrokeProgress(charge, s);
            if (progress <= 0.0f) break;
            const Stroke& st = glyph[s - 1];
            const float length = glm::length(st.b - st.a);
            const int n = std::max(2, static_cast<int>(std::ceil(length / kGlyphSpacing)));
            for (int k = 0; k < n; ++k) {
                const float t = static_cast<float>(k) / static_cast<float>(n - 1);
                if (t > progress) break;
                const glm::vec2 p = glm::mix(st.a, st.b, t);
                push(Dot(at(p), c, radius * 0.1f, glow, d.lifetime));
                pen = p;
            }
            drawing = progress < 1.0f;
        }
        // The pen: a bright point where the rune is being drawn.
        if (drawing && charge > 0.0f) push(Dot(at(pen), hot, radius * 0.28f, glow + 1.0f, d.lifetime));
    }

    void MakeRuneBurst(const ChargeRuneDesc& d, uint32_t seed, std::vector<ParticleDesc>& out) {
        out.clear();
        glm::vec3 f, u, v;
        Plane(d, f, u, v);
        const float charge = std::clamp(d.charge, 0.0f, 1.0f);
        const float radius = RuneRadius(d.radius, charge, 0.0f);
        const auto count = static_cast<uint32_t>(std::lround(static_cast<float>(kMaxRuneBurstParticles) * (0.25f + 0.75f * charge)));
        // Speeds follow the rune's size: a first-person rune near the eye bursts small.
        const float scale = std::clamp(radius / 0.3f, 0.35f, 1.5f);
        uint32_t state = Mix(seed ^ 0x68e31da4u);
        const glm::vec3 hot = glm::mix(d.colour, glm::vec3(1.0f), 0.3f);
        for (uint32_t i = 0; i < count; ++i) {
            const float a = (static_cast<float>(i) + 0.5f * Unit(state)) * (kTwoPi / static_cast<float>(count));
            const glm::vec3 out1 = u * std::cos(a) + v * std::sin(a);
            ParticleDesc p;
            p.position = d.centre + glm::dvec3(out1 * radius);
            p.velocity = (out1 * (1.5f + 1.5f * Unit(state)) + f * (2.0f + 2.5f * Unit(state))) * scale;
            p.colorStart = glm::vec4(hot, 1.0f);
            p.colorEnd = glm::vec4(d.colour, 0.0f);
            p.sizeStart = radius * 0.22f;
            p.sizeEnd = 0.0f;
            p.lifetime = 0.25f + 0.15f * Unit(state);
            p.gravity = 0.0f;
            p.drag = 3.0f;
            p.emissive = 3.0f + 1.5f * charge;
            p.flags = ParticleFlag_Additive | ParticleFlag_Unlit | ParticleFlag_SoftDisc;
            out.push_back(p);
        }
    }

    void BodyFlames::Emit(const BurningBodyDesc& d, float dt, std::vector<ParticleDesc>& out) {
        out.clear();
        const float strength = std::clamp(d.strength, 0.0f, 1.0f);
        if (!(dt > 0.0f) || strength <= 0.0f) return;
        static constexpr float kRates[3] = {kFlamesPerSecond, kEmbersPerSecond, kSmokePerSecond};
        uint32_t counts[3] = {0, 0, 0};
        uint32_t total = 0;
        for (int k = 0; k < 3; ++k) {
            // A long frame does not make a burst: the carry stays under one frame's cap.
            m_Carry[k] = std::min(m_Carry[k] + kRates[k] * strength * dt, static_cast<float>(kMaxPerFrame));
            const auto n = std::min(static_cast<uint32_t>(m_Carry[k]), kMaxPerFrame - total);
            m_Carry[k] -= static_cast<float>(n);
            counts[k] = n;
            total += n;
        }
        const float h = std::max(d.height, 0.1f), w = std::max(d.halfWidth, 0.01f);
        const auto onBody = [&](float lo, float hi) {
            const float a = Unit(m_State) * kTwoPi;
            const float r = w * (0.85f + 0.3f * Unit(m_State));   // on the skin: inside the body the figure would hide it
            const float y = h * (lo + (hi - lo) * Unit(m_State));
            return d.feet + glm::dvec3(std::cos(a) * r, y, std::sin(a) * r);
        };
        for (uint32_t i = 0; i < counts[0]; ++i) {   // flame tongues: yellow to red, rising and shrinking
            ParticleDesc p;
            p.position = onBody(0.08f, 0.85f);
            p.velocity = glm::vec3((Unit(m_State) - 0.5f) * 0.3f, 1.2f + 0.8f * Unit(m_State), (Unit(m_State) - 0.5f) * 0.3f);
            p.colorStart = glm::vec4(1.0f, 0.5f, 0.12f, 1.0f);
            p.colorEnd = glm::vec4(0.8f, 0.12f, 0.02f, 0.0f);
            p.sizeStart = 0.3f + 0.12f * Unit(m_State);
            p.sizeEnd = 0.06f;
            p.lifetime = 0.35f + 0.25f * Unit(m_State);
            p.gravity = 0.0f;
            p.drag = 1.0f;
            p.emissive = 2.5f;
            p.flags = ParticleFlag_Additive | ParticleFlag_SoftDisc;
            out.push_back(p);
        }
        for (uint32_t i = 0; i < counts[1]; ++i) {   // embers: small, quick, drifting up and out
            ParticleDesc p;
            p.position = onBody(0.2f, 0.95f);
            p.velocity = glm::vec3((Unit(m_State) - 0.5f) * 1.2f, 1.5f + 1.5f * Unit(m_State), (Unit(m_State) - 0.5f) * 1.2f);
            p.colorStart = glm::vec4(1.0f, 0.55f, 0.12f, 1.0f);
            p.colorEnd = glm::vec4(0.6f, 0.1f, 0.02f, 0.0f);
            p.sizeStart = 0.035f;
            p.sizeEnd = 0.015f;
            p.lifetime = 0.8f + 0.4f * Unit(m_State);
            p.gravity = -0.15f;
            p.drag = 0.8f;
            p.emissive = 4.0f;
            p.flags = ParticleFlag_Additive;
            out.push_back(p);
        }
        for (uint32_t i = 0; i < counts[2]; ++i) {   // smoke over the head
            ParticleDesc p;
            p.position = onBody(0.85f, 1.0f);
            p.velocity = glm::vec3((Unit(m_State) - 0.5f) * 0.3f, 0.7f + 0.4f * Unit(m_State), (Unit(m_State) - 0.5f) * 0.3f);
            p.colorStart = glm::vec4(0.16f, 0.15f, 0.14f, 0.45f);
            p.colorEnd = glm::vec4(0.2f, 0.19f, 0.18f, 0.0f);
            p.sizeStart = 0.25f;
            p.sizeEnd = 0.7f;
            p.lifetime = 1.2f + 0.4f * Unit(m_State);
            p.gravity = 0.0f;
            p.drag = 0.6f;
            p.flags = ParticleFlag_SoftDisc;
            out.push_back(p);
        }
    }
}
