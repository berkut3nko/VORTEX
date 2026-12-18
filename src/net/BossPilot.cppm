module;

#include <glm/glm.hpp>

#include <cstdint>

export module vortex.net:boss_pilot;

import vortex.sim;
import :client;

export namespace vortex::net {

    /// @brief Fights the summit tower's dragon with player inputs only (`vortex_server --boss-party`;
    /// summit-tower.md "The scripted party"): up the last stair from the gallery, held Fireballs while the dragon is near the floor, a step aside
    /// from every tell, an Updraft onto its corner island before the fire, then a Dash to the side island or another Updraft.
    class BossPilot {
    public:
        BossPilot(uint32_t id, const sim::BossArena& arena);
        sim::PlayerInput Next(const Client& client, const sim::Simulation& simulation);
        uint32_t Shots() const { return m_Shots; }
        uint32_t Moves() const { return m_Moves; }   ///< Updrafts and Dashes

    private:
        glm::vec3 At(float front, float side, float up = 0.0f) const;
        sim::PlayerInput Climb(const glm::vec3& feet) const;
        sim::PlayerInput Fire(const Client& client, const sim::Simulation& simulation, const glm::vec3& feet, uint32_t tick);
        sim::PlayerInput Shoot(const Client& client, const sim::Simulation& simulation, const glm::vec3& feet, uint32_t tick, sim::PlayerInput walk);
        bool Press(const Client& client, const sim::Simulation& simulation, sim::SpellId spell, uint32_t tick, sim::PlayerInput& in);

        uint32_t m_Id;
        sim::BossArena m_Arena;
        sim::SpellTable m_Table;
        glm::vec2 m_Front{1.0f, 0.0f};
        float m_Along, m_Across;          ///< the signs of its corner of the arena
        uint32_t m_Shots = 0, m_Moves = 0;
        uint32_t m_PressTick = 0;
        uint32_t m_LiftTick = 0;          ///< its newest Updraft
        uint32_t m_FireStart = 0;         ///< the Charge whose moves it makes
        bool m_Dashed = false;
        uint8_t m_LastButtons = 0;
    };
}
