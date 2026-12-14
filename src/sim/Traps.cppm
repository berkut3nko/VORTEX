module;

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

export module vortex.sim:traps;

import vortex.voxel;
import :zones;
import :doors;

// [trap-1] The traps' strikes (engine/docs/design/traps.md "Fairness in a session"): a swinging blade is a cyclic
// mechanism of the door set, so the tick of each pass under its pivot is known ahead. kTrapZoneLeadTicks before it, a
// Shove zone along the swing goes out (every peer's StepPlayer takes the push on its start tick: predicted, no
// correction); on that tick the feet in the zone take the blade's damage (the server's DealDamage, cause Trap; offline
// the player's own health). Integers only: the zone's shape and the feet in q. GPU-free.

export namespace vortex::sim {

    inline constexpr int16_t kBladeDamage = 20;          ///< one strike: never a kill from full health
    inline constexpr int16_t kBladeShoveCmS = 900;       ///< along the swing, falling to 0 at the zone's rim
    inline constexpr int16_t kBladeLiftCmS = 300;        ///< up, the same way
    inline constexpr uint32_t kTrapZoneLeadTicks = 30;   ///< ticks a strike's zone goes out ahead of its start
    inline constexpr double kTrapReachMetres = 40.0;     ///< a blade strikes while a player is this near its pivot

    /// @brief The tick blade `blade` (TrapKind::Blade) passes under its pivot on its swing `j` (j even toward maxPos):
    /// phaseTicks + periodTicks / 4 + j * periodTicks / 2.
    uint32_t BladeBottomTick(const BuildingDoor& blade, uint32_t j);
    /// @brief The swing whose bottom tick is `tick`, or -1 when none is.
    int64_t BladeSwingAt(const BuildingDoor& blade, uint32_t tick);
    /// @brief The Shove zone of swing `j` (zoneId 0): a capsule on the hazard line, pushing the way the blade moves,
    /// every team, one tick at BladeBottomTick.
    Zone BladeShoveZone(const BuildingDoor& blade, uint32_t j);
    /// @brief Feet (world metres) in q as StepPlayer's zones round them.
    glm::ivec3 FeetQ(const glm::vec3& feet, float voxelSize);

    struct TrapTarget {
        uint8_t player = 0;        ///< slot + 1 (offline 1)
        glm::vec3 feet{0.0f};
    };
    struct TrapHit {
        uint8_t player = 0;
        uint32_t key = 0;          ///< the blade's key in the plan
        int16_t amount = 0;
        glm::ivec3 push{0};        ///< the zone's line, a to b: the way the blade pushed (presentation)
    };
    struct TrapStepResult {
        uint32_t issued = 0;       ///< zones that went out in this step
        uint32_t strikes = 0;      ///< swings that reached their bottom tick in this step
        std::vector<TrapHit> hits;
    };

    /**
     * @brief The blades of a door set's plan and their strikes on the way (server and offline).
     * @details Step once a tick, before the players step: for each blade with a player within kTrapReachMetres, a swing
     * whose bottom tick is `tick + kTrapZoneLeadTicks` gets its Shove zone through `issue` (it takes a zone id and
     * inserts it; false: none); a zone issued earlier whose start tick is `tick` strikes the feet in its shape. Blades
     * in plan order, players in the given order.
     */
    class TrapSet {
    public:
        TrapSet() = default;
        explicit TrapSet(std::shared_ptr<const std::vector<BuildingDoor>> plan);

        TrapStepResult Step(uint32_t tick, std::span<const TrapTarget> players, float voxelSize, const std::function<bool(Zone&)>& issue);
        size_t Blades() const { return m_Blades.size(); }
        size_t Pending() const { return m_Pending.size(); }
        /// @brief Forgets the strikes on the way (their zones went with the simulation).
        void Forget() { m_Pending.clear(); }

    private:
        struct Pending {
            uint32_t key = 0;
            Zone zone;
        };
        std::shared_ptr<const std::vector<BuildingDoor>> m_Plan;
        std::vector<size_t> m_Blades;   ///< plan indices of the blades
        std::vector<Pending> m_Pending;
    };
}
