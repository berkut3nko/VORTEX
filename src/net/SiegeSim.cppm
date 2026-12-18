module;

#include <glm/glm.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

export module vortex.net:siege;

import vortex.voxel;
import vortex.sim;
import :client;

// The siege simulation's pilots (docs/design/castle-siege.md "Siege simulation"): a route bot follows one attacker
// route of the plan with player inputs only (walk paths, blasts, overcharged Fireballs, Rising Spire stairs); a defend bot holds
// a defence point and casts at the attackers it sees. GPU-free.

export namespace vortex::net {

    /// @brief One step of an attacker route.
    struct SiegeStep {
        enum class Kind : uint8_t { Walk, Breach, Stairs } kind = Kind::Walk;
        std::string name;
        glm::vec3 at{0.0f};                       ///< Walk: the goal; Breach: the point behind the breach; Stairs: the top
        voxel::FortBox box;                       ///< Breach: what to open; Stairs: the bench's stair boxes' bounds
        glm::vec3 from{0.0f};                     ///< Stairs: the stair's outer end (its direction from `at`)
    };

    /// @brief An attacker route as steps (castle-siege.md "Attacker routes"), from the plan's route data.
    struct SiegeRoute {
        std::string name;
        std::vector<SiegeStep> steps;
        voxel::FortBox sanctum;                   ///< reached: the feet in it
        glm::vec3 start{0.0f};                    ///< where its bot spawns (world metres; y unused): its side's attacker point
        /// The doors to be (G1's leaves, the postern: FortPlan::closed less the portcullis grooves, whose mechanisms stand):
        /// shut for the walk, as the bench's `sealed` check has them.
        std::vector<voxel::FortBox> closed;
    };

    /// @brief The routes of `plan` a route bot can follow: R1 by the notches beside the portcullises, R2-R5 by their
    /// breaches and build steps, then G3's notch for a route that ends in a ward, and the sanctum.
    std::vector<SiegeRoute> MakeSiegeRoutes(const voxel::FortPlan& plan);

    /// @brief The counters a pilot logs at its checkpoints.
    struct SiegeCounters {
        uint32_t blasts = 0, fireballs = 0, stairs = 0, deaths = 0, replans = 0;
        uint32_t manaSpent = 0;
    };

    /**
     * @brief A route bot or a defend bot (castle-siege.md "Bots"). Next gives the controls of the next tick from the
     * client's predicted state and its world; a Spell edge may come with a gesture to send first (Client::SetSpellGesture).
     */
    class SiegePilot {
    public:
        /// @brief A route bot on `route`.
        SiegePilot(uint32_t id, SiegeRoute route);
        /// @brief A defend bot holding `at` (its name for the logs).
        /// `leave`: in an event (castle-siege.md "The event"), it stands still from Live on (the siege sim moves it out of
        /// the dome, for the Forfeit run).
        SiegePilot(uint32_t id, std::string defenceName, const glm::vec3& at, bool leave = false);

        sim::PlayerInput Next(Client& client, sim::Simulation& simulation, std::optional<sim::SpellGesture>& gesture);

        bool Defender() const { return m_Defend; }
        /// @brief A route bot: the feet reached the sanctum (the ticks of Next calls since its route began; 0 while not).
        uint32_t ReachedTick() const { return m_ReachedTick; }
        const std::string& RouteName() const { return m_Route.name; }
        const SiegeCounters& Counters() const { return m_Counters; }
        uint32_t Ticks() const { return m_Tick; }
        /// @brief The step it is on (its name; "sanctum" once there).
        std::string StepName() const;

    private:
        sim::PlayerInput Follow(Client& client, sim::Simulation& simulation, const glm::vec3& goal, float reach, bool& arrived, bool toNearest = false);
        sim::PlayerInput Breach(Client& client, sim::Simulation& simulation, const SiegeStep& step, std::optional<sim::SpellGesture>& gesture,
                                bool& done);
        sim::PlayerInput Stairs(Client& client, sim::Simulation& simulation, const SiegeStep& step, std::optional<sim::SpellGesture>& gesture,
                                bool& done);
        sim::PlayerInput Defend(Client& client, sim::Simulation& simulation);
        void Checkpoint(const Client& client, const std::string& what);
        std::vector<sim::WalkBlock> Blocks(sim::Simulation& simulation, bool props = true) const;

        uint32_t m_Id = 0;
        SiegeRoute m_Route;
        bool m_Defend = false, m_Leave = false;
        uint32_t m_StartTick = 0;              ///< the tick the route began (in an event: the first Live tick)
        std::string m_DefenceName;
        glm::vec3 m_DefendAt{0.0f};
        size_t m_Step = 0;
        uint32_t m_Tick = 0, m_StepTick = 0, m_ReachedTick = 0;
        SiegeCounters m_Counters;
        // The walk.
        sim::WalkPath m_Path;
        size_t m_PathIndex = 0;
        glm::vec3 m_PathGoal{0.0f};
        uint32_t m_PathTick = 0, m_ProgressTick = 0;
        float m_BestDistance = 1.0e9f;
        bool m_HasPath = false;
        uint8_t m_LastButtons = 0;
        // Pinned: where the feet were a second ago while the bot pressed to move, and for how many seconds in a row they
        // stayed there.
        glm::vec3 m_MoveFeet{0.0f};
        uint32_t m_MoveTick = 0, m_Pinned = 0;
        // A breach or a stair cast in flight.
        uint32_t m_CastTick = 0, m_CheckTick = 0, m_Casts = 0, m_ShotTick = 0, m_SlantTick = 0;
        std::optional<glm::vec3> m_StairsEnd;   ///< the top of the last stairs cast: climbed before the next cast
        std::optional<std::pair<glm::vec3, glm::vec2>> m_StairsFoot;   ///< a single flight's foot and heading, found round the top
        bool m_FootUnreached = false;           ///< no walk leads to the foot straight out from the top
        glm::vec3 m_BreachFrom{0.0f};
        uint32_t m_BreachStart = 0;
        bool m_Rework = false;                  ///< back at a breach the body did not pass: open at half of what is left
        std::vector<uint8_t> m_Reworks;         ///< per step: the times the bot came back to it
        uint32_t m_AdvanceTick = 0;             ///< a walk step: when it last came 0.5 m closer to its point
        float m_AdvanceBest = 1.0e9f;
        bool m_Dead = false;
    };
}
