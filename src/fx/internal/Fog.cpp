module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

module vortex.fx;

namespace vortex::fx {

    namespace {
        constexpr float kGrowth = 0.6f;          // the radius grows by this share over the lifetime
        constexpr float kRadiusScale = 1.5f;     // a fresh puff's radius over its blast's
        constexpr float kFadeIn = 0.2f;          // s
        constexpr float kFadeOutStart = 0.5f;    // s
        constexpr float kFadeOutLength = 2.0f;   // s
        constexpr glm::vec3 kDust{0.42f, 0.38f, 0.33f};
        constexpr glm::vec3 kGlow{1.0f, 0.55f, 0.25f};
        // A ray through a fresh puff's centre crosses 2r of density sigma (1 - s^2 / r^2): depth sigma * 4r / 3. This
        // factor gives that depth 1 at full strength.
        constexpr float kCentreDepth = 0.75f;
        // The jittered view of the composite pass moves a pixel by less than one: the rectangle keeps a pixel more.
        constexpr float kRectMargin = 1.0f;
    }

    FogStyle FogStyleOf(FogStyleId id) {
        switch (id) {
        case FogStyleId::Default: return FogStyle{0.006f, 0.3f, 1.0f, 0.017f};
        case FogStyleId::Fen: return FogStyle{0.02f, 0.3f, 1.0f, 0.054f};
        case FogStyleId::Clear: break;
        }
        return FogStyle{0.0f, 0.3f, 1.0f, 0.0f};
    }

    std::optional<FogStyleId> ParseFogStyle(std::string_view name) {
        if (name == "default") return FogStyleId::Default;
        if (name == "fen") return FogStyleId::Fen;
        if (name == "clear") return FogStyleId::Clear;
        return std::nullopt;
    }

    std::string_view FogStyleName(FogStyleId id) {
        switch (id) {
        case FogStyleId::Default: return "default";
        case FogStyleId::Fen: return "fen";
        case FogStyleId::Clear: return "clear";
        }
        return "default";
    }

    float FogPuffs::RadiusAt(float blastRadius, float t) {
        return kRadiusScale * blastRadius * (1.0f + kGrowth * std::clamp(t, 0.0f, kLifetime) / kLifetime);
    }

    float FogPuffs::StrengthAt(float t) {
        if (!(t >= 0.0f)) return 0.0f;
        const float in = std::min(t / kFadeIn, 1.0f);
        const float out = std::clamp(1.0f - (t - kFadeOutStart) / kFadeOutLength, 0.0f, 1.0f);
        return in * out;
    }

    void FogPuffs::Add(const glm::dvec3& center, float blastRadius, double time) {
        if (!std::isfinite(center.x) || !std::isfinite(center.y) || !std::isfinite(center.z) || !std::isfinite(time)) return;
        if (!(blastRadius > 0.0f) || !std::isfinite(blastRadius)) return;
        uint32_t slot = kSlots;
        for (uint32_t i = 0; i < kSlots; ++i) {
            if (!m_Slots[i].live) {
                slot = i;
                break;
            }
        }
        if (slot == kSlots) {
            slot = 0;
            for (uint32_t i = 1; i < kSlots; ++i)
                if (m_Slots[i].born < m_Slots[slot].born) slot = i;
            ++m_Replaced;
        }
        m_Slots[slot] = Slot{center, blastRadius, time, true};
        ++m_Added;
        m_MaxAlive = std::max(m_MaxAlive, Alive());
    }

    void FogPuffs::Update(double time) {
        for (Slot& slot : m_Slots)
            if (slot.live && time - slot.born >= static_cast<double>(kLifetime)) slot.live = false;
        m_MaxAlive = std::max(m_MaxAlive, Alive());
    }

    void FogPuffs::Clear() {
        for (Slot& slot : m_Slots) slot.live = false;
    }

    uint32_t FogPuffs::Alive() const {
        uint32_t alive = 0;
        for (const Slot& slot : m_Slots) alive += slot.live ? 1u : 0u;
        return alive;
    }

    void FogPuffs::Build(const glm::dvec3& renderOrigin, const glm::mat4& viewProj, const glm::vec3& cameraRender, glm::vec2 renderSize,
                         double time, std::vector<GpuFogPuff>& out) const {
        out.clear();
        std::array<uint32_t, kSlots> order{};
        uint32_t count = 0;
        for (uint32_t i = 0; i < kSlots; ++i)
            if (m_Slots[i].live) order[count++] = i;
        std::stable_sort(order.begin(), order.begin() + count, [this](uint32_t a, uint32_t b) { return m_Slots[a].born < m_Slots[b].born; });

        const glm::vec4 wholeScreen(0.0f, 0.0f, renderSize.x, renderSize.y);
        for (uint32_t k = 0; k < count; ++k) {
            const Slot& slot = m_Slots[order[k]];
            const float t = static_cast<float>(time - slot.born);
            const float strength = StrengthAt(t);
            if (!(strength > 0.0f)) continue;
            const float r = RadiusAt(slot.blastRadius, t);
            const glm::vec3 c = glm::vec3(slot.center - renderOrigin);
            const float glow = t < kFadeIn ? 1.0f - t / kFadeIn : 0.0f;

            GpuFogPuff puff;
            puff.centerRadius = glm::vec4(c, r);
            puff.colorDensity = glm::vec4(kDust + kGlow * glow, strength * kCentreDepth / r);

            if (glm::length(cameraRender - c) < 1.05f * r) {
                puff.pixelRect = wholeScreen;
            } else {
                bool behindNear = false;
                glm::vec2 lo(1.0e30f), hi(-1.0e30f);
                // Outside one clip plane for all 8 corners: off screen. Bits: x < -w, x > w, y < -w, y > w.
                uint32_t allOutside = 0xFu;
                for (int corner = 0; corner < 8; ++corner) {
                    const glm::vec3 p = c + glm::vec3((corner & 1) ? r : -r, (corner & 2) ? r : -r, (corner & 4) ? r : -r);
                    const glm::vec4 clip = viewProj * glm::vec4(p, 1.0f);
                    if (!(clip.w > 1.0e-4f)) {
                        behindNear = true;
                        break;
                    }
                    uint32_t outside = 0;
                    if (clip.x < -clip.w) outside |= 1u;
                    if (clip.x > clip.w) outside |= 2u;
                    if (clip.y < -clip.w) outside |= 4u;
                    if (clip.y > clip.w) outside |= 8u;
                    allOutside &= outside;
                    const glm::vec2 pixel = (glm::vec2(clip.x, clip.y) / clip.w * 0.5f + 0.5f) * renderSize;
                    lo = glm::min(lo, pixel);
                    hi = glm::max(hi, pixel);
                }
                if (behindNear) {
                    // A corner at or behind the camera plane: either the whole puff is behind (culled) or it
                    // straddles the plane (the whole screen).
                    const glm::vec4 centreClip = viewProj * glm::vec4(c, 1.0f);
                    if (centreClip.w < -r) continue;
                    puff.pixelRect = wholeScreen;
                } else {
                    if (allOutside != 0) continue;
                    lo = glm::clamp(lo - kRectMargin, glm::vec2(0.0f), renderSize);
                    hi = glm::clamp(hi + kRectMargin, glm::vec2(0.0f), renderSize);
                    if (!(hi.x > lo.x) || !(hi.y > lo.y)) continue;
                    puff.pixelRect = glm::vec4(lo, hi);
                }
            }
            out.push_back(puff);
        }
    }
}
