module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

module vortex.net;

import vortex.core;
import vortex.voxel;
import vortex.sim;
import :client;
import :puzzle_pilot;

namespace vortex::net {

    namespace {
        constexpr double kPilotEye = 1.62;
        /// The mana the client sees is a snapshot some ticks old: a margin over the price, and ticks between two presses,
        /// keep the server from refusing a cast for its mana (as the siege pilot).
        constexpr uint32_t kPilotManaMargin = 5 * 60, kPilotSpellWait = 45;
        constexpr float kSpotReach = 0.3f;
        constexpr uint32_t kSettle = 20;   ///< ticks it stands before a cast: the server sees the same spot
    }

    PuzzlePilot::PuzzlePilot(uint32_t id, sim::PuzzleTemplate puzzle)
        : m_Id(id), m_Puzzle(std::move(puzzle)), m_Table(sim::BuildSpellTable(voxel::kDefaultVoxelSize)) {}

    sim::PlayerInput PuzzlePilot::Next(const Client& client, const sim::Simulation& simulation) {
        ++m_Tick;
        sim::PlayerInput in;
        if (Done()) return in;
        const sim::PuzzleStep& step = m_Puzzle.solution[m_Step];
        if (m_Waiting) {
            if (m_Tick < m_WaitUntil) return in;
            m_Waiting = false;
            m_Best = 1.0e9f;
            m_BestTick = m_Tick;
            ++m_Step;
            return in;
        }
        const glm::vec3 feet = client.Player().position;
        const glm::vec2 off(static_cast<float>(step.stand.x) - feet.x, static_cast<float>(step.stand.z) - feet.z);
        const float left = glm::length(off);
        if (left > kSpotReach) {
            if (left < m_Best - 0.2f) {
                m_Best = left;
                m_BestTick = m_Tick;
            }
            in.yaw = sim::QuantizeYaw(std::atan2(-off.x, -off.y));
            // Slower near the spot, or a step past it starts a circle round it.
            in.moveZ = static_cast<int8_t>(left > 1.0f ? 127 : 64);
            if (step.run) in.buttons |= sim::PlayerButton_Run;
            if (m_Tick - m_BestTick > 60 && m_Tick % 40 == 0 && client.Player().OnGround()) in.buttons |= sim::PlayerButton_Jump;
            m_CastTick = std::max(m_CastTick, m_Tick + kSettle > kPilotSpellWait ? m_Tick + kSettle - kPilotSpellWait : 0u);
            m_LastButtons = in.buttons;
            return in;
        }
        if (!step.cast) {
            m_Waiting = true;
            m_WaitUntil = m_Tick + step.waitTicks;
            m_LastButtons = 0;
            return in;
        }
        const glm::dvec3 d = step.aim - (glm::dvec3(feet) + glm::dvec3(0.0, kPilotEye, 0.0));
        in.yaw = sim::QuantizeYaw(static_cast<float>(std::atan2(-d.x, -d.z)));
        in.pitch = sim::QuantizePitch(static_cast<float>(std::asin(std::clamp(d.y / glm::length(d), -1.0, 1.0))));
        const voxel::World& w = simulation.World();
        const uint32_t cost = sim::SpellManaCostOn(w, sim::WindowWalls(w), m_Table, step.spell, {});
        if ((m_LastButtons & sim::PlayerButton_Spell) == 0 && client.Magic().spellGap == 0 && m_Tick > m_CastTick + kPilotSpellWait &&
            client.Magic().mana >= cost + std::min<uint32_t>(kPilotManaMargin, cost)) {
            in.buttons |= sim::PlayerButton_Spell;
            in.spell = step.spell;
            m_CastTick = m_Tick;
            m_Waiting = true;
            m_WaitUntil = m_Tick + step.waitTicks;
            ++m_Casts;
            Log::Info("Puzzle: bot {}: {} step {}: spell {} from ({:.1f}, {:.1f}, {:.1f})", m_Id, m_Puzzle.name, m_Step + 1, step.spell, feet.x, feet.y,
                      feet.z);
        }
        m_LastButtons = in.buttons;
        return in;
    }
}
