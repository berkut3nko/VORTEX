module;

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>

export module vortex.net:puzzle_pilot;

import vortex.sim;
import :client;

export namespace vortex::net {

    /// @brief [pz-2] Plays a puzzle template's solution with player inputs only (`vortex_server --bot-puzzle`): to each
    /// step's spot in a straight line, the cast at its point once the mana is there, the wait.
    class PuzzlePilot {
    public:
        PuzzlePilot(uint32_t id, sim::PuzzleTemplate puzzle);
        sim::PlayerInput Next(const Client& client, const sim::Simulation& simulation);
        /// @brief Every step is played (its wait too).
        bool Done() const { return m_Step >= m_Puzzle.solution.size(); }
        size_t Step() const { return m_Step; }
        uint32_t Casts() const { return m_Casts; }

    private:
        uint32_t m_Id;
        sim::PuzzleTemplate m_Puzzle;
        sim::SpellTable m_Table;
        size_t m_Step = 0;
        uint32_t m_Tick = 0, m_CastTick = 0, m_WaitUntil = 0;
        uint32_t m_Casts = 0;
        bool m_Waiting = false;             ///< the step's act is done, its wait runs
        uint8_t m_LastButtons = 0;
        float m_Best = 1.0e9f;              ///< the nearest it came to the step's spot
        uint32_t m_BestTick = 0;
    };
}
