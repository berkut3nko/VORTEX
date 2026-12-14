module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

module vortex.sim;

import vortex.voxel;

// [trap-1] The traps' strikes (engine/docs/design/traps.md).
namespace vortex::sim {

    uint32_t BladeBottomTick(const BuildingDoor& blade, uint32_t j) {
        return static_cast<uint32_t>(blade.phaseTicks + blade.periodTicks / 4 + static_cast<uint64_t>(j) * blade.outTicks);
    }

    int64_t BladeSwingAt(const BuildingDoor& blade, uint32_t tick) {
        if (blade.trap != TrapKind::Blade || blade.outTicks == 0) return -1;
        const int64_t first = blade.phaseTicks + blade.periodTicks / 4;
        if (tick < first) return -1;
        const int64_t d = static_cast<int64_t>(tick) - first;
        return d % blade.outTicks == 0 ? d / blade.outTicks : -1;
    }

    Zone BladeShoveZone(const BuildingDoor& blade, uint32_t j) {
        Zone z;
        z.kind = ZoneKind::Shove;
        z.teamMask = 0xFF;
        z.shape.kind = voxel::kShapeCapsule;
        const bool towardMax = (j & 1U) == 0;
        z.shape.a = towardMax ? blade.hazardA : blade.hazardB;
        z.shape.b = towardMax ? blade.hazardB : blade.hazardA;
        z.shape.radiusQ = blade.hazardRadiusQ;
        z.startTick = BladeBottomTick(blade, j);
        z.duration = 1;
        z.strength[0] = kBladeShoveCmS;
        z.strength[1] = kBladeLiftCmS;
        return z;
    }

    glm::ivec3 FeetQ(const glm::vec3& feet, float voxelSize) {
        const double q = 16.0 / static_cast<double>(voxelSize);
        return {static_cast<int32_t>(std::llround(static_cast<double>(feet.x) * q)), static_cast<int32_t>(std::llround(static_cast<double>(feet.y) * q)),
                static_cast<int32_t>(std::llround(static_cast<double>(feet.z) * q))};
    }

    TrapSet::TrapSet(std::shared_ptr<const std::vector<BuildingDoor>> plan) : m_Plan(std::move(plan)) {
        if (!m_Plan) return;
        for (size_t i = 0; i < m_Plan->size(); ++i)
            if ((*m_Plan)[i].trap == TrapKind::Blade && (*m_Plan)[i].outTicks > 0) m_Blades.push_back(i);
    }

    TrapStepResult TrapSet::Step(uint32_t tick, std::span<const TrapTarget> players, float voxelSize, const std::function<bool(Zone&)>& issue) {
        TrapStepResult result;
        if (!m_Plan) return result;
        // The strikes of this tick: the feet in each zone that starts now.
        for (const Pending& p : m_Pending) {
            if (p.zone.startTick != tick) continue;
            ++result.strikes;
            for (const TrapTarget& t : players)
                if (ZoneShapeHolds(p.zone, FeetQ(t.feet, voxelSize))) result.hits.push_back({t.player, p.key, kBladeDamage, p.zone.shape.b - p.zone.shape.a});
        }
        std::erase_if(m_Pending, [tick](const Pending& p) { return p.zone.startTick <= tick; });
        // The zones of the swings kTrapZoneLeadTicks ahead, near a player only.
        if (players.empty()) return result;
        const uint32_t ahead = tick + kTrapZoneLeadTicks;
        constexpr double kReach2 = kTrapReachMetres * kTrapReachMetres;
        for (const size_t i : m_Blades) {
            const BuildingDoor& blade = (*m_Plan)[i];
            const int64_t j = BladeSwingAt(blade, ahead);
            if (j < 0) continue;
            bool near = false;
            for (const TrapTarget& t : players) {
                const glm::dvec3 d = glm::dvec3(t.feet) - blade.middle;
                near = near || glm::dot(d, d) <= kReach2;
            }
            if (!near) continue;
            Zone z = BladeShoveZone(blade, static_cast<uint32_t>(j));
            if (!issue(z)) continue;
            m_Pending.push_back({blade.key, z});
            ++result.issued;
        }
        return result;
    }
}
