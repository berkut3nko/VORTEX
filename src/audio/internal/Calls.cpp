module;

#include <algorithm>
#include <cstdint>
#include <vector>

module vortex.audio;

namespace vortex::audio {

    bool CastCalls::Cast(uint32_t caster, double now, float roll) {
        ++m_Casts;
        roll = std::clamp(roll, 0.0f, 0.99999994f);
        const auto it = std::find_if(m_Casters.begin(), m_Casters.end(), [caster](const Caster& c) { return c.key == caster; });
        if (it != m_Casters.end()) {
            if (now < it->quietUntil) return false;                                         // in the gap after a line
            const bool overdue = now - it->lastLine >= static_cast<double>(kAlwaysAfterSeconds);
            if (!overdue && roll >= kChance) return false;
        }
        // The roll's part under the chance (or all of it for a first or an overdue line) picks the gap.
        const float spread = (it == m_Casters.end() || roll >= kChance) ? roll : roll / kChance;
        const double gap = static_cast<double>(kMinGapSeconds + spread * (kMaxGapSeconds - kMinGapSeconds));
        Caster& c = it != m_Casters.end() ? *it : m_Casters.emplace_back();
        c.key = caster;
        c.lastLine = now;
        c.quietUntil = now + gap;
        ++m_Lines;
        return true;
    }
}
