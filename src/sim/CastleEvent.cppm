module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <utility>
#include <vector>

export module vortex.sim:castle;

import vortex.voxel;

// Hollowkeep's event rules (docs/design/castle-siege.md "The event"): the dome, the hall claim with its contest and
// tie-break, the muster, the spawn points with their loss and regain, the respawn defaults and the attacker tickets.
// Server state only (and the offline tests); GPU-free. Positions are world metres; times are ticks.

export namespace vortex::sim {

    enum class CastlePhase : uint8_t { Open = 0, Muster = 1, Live = 2, Ended = 3 };
    const char* ToString(CastlePhase phase);

    /// @brief An axis-aligned room (world metres).
    struct CastleRoom {
        glm::vec3 min{0.0f}, max{0.0f};
        bool Holds(const glm::vec3& p) const {
            return glm::all(glm::greaterThanEqual(p, min)) && glm::all(glm::lessThanEqual(p, max));
        }
    };

    /// @brief A defenders' spawn point: where a defender stands up, and the room that is lost with it.
    struct CastlePoint {
        glm::vec3 at{0.0f};
        CastleRoom room;
    };

    /// @brief The event's places, from the plan (castle-siege.md "Entry", "Spawn points").
    struct CastleEventPlan {
        glm::vec2 domeCentre{0.0f};
        float domeRadius = 96.0f;
        CastleRoom hall;                       ///< the claim's room (D1's)
        CastleRoom curtain;                    ///< inside the outer curtain (the contest's area)
        std::vector<CastlePoint> defenders;    ///< D1-D4
        std::vector<glm::vec3> attackers;      ///< A1-A5
    };
    /// @brief The event's plan of a fort plan (world metres through FortFramePoint).
    CastleEventPlan MakeCastleEventPlan(const voxel::FortPlan& plan);

    struct CastleEventRules {
        uint32_t claimTicks = 300;             ///< 5 s in the hall, uncontested
        uint32_t tieBreakTicks = 1200;         ///< 20 s of contest: the side that came first claims
        uint32_t musterTicks = 2700;           ///< 45 s
        uint32_t idleMusterTicks = 36000;      ///< 10 min with no attacker: back to Open
        uint32_t pointTicks = 600;             ///< 10 s to lose or regain a defenders' point
        float enemyNearPoint = 20.0f;          ///< metres: a point with an enemy this near is no default
        float ownNearPoint = 30.0f;            ///< metres: an attacker point's own-side count
    };

    /// @brief A player as the event sees it each tick. `side` is the party's side (the slot + 1000 for a player alone).
    struct CastlePlayer {
        uint8_t slot = 0;
        uint32_t side = 0;
        bool alive = true;
        glm::vec3 feet{0.0f};
    };

    struct CastleEventState {
        CastlePhase phase = CastlePhase::Open;
        uint32_t phaseTick = 0;
        uint32_t defenders = 0;                ///< the defending side; 0 before the claim
        uint32_t claimSide = 0;                ///< the side the claim counts for
        uint32_t claimTicks = 0, contestTicks = 0;
        std::map<uint32_t, uint32_t> entryTick;   ///< a side's first tick in the dome
        std::map<uint8_t, uint32_t> slotSide;     ///< kept for the event: a player who comes back keeps its side
        std::vector<bool> pointLost;
        std::vector<uint32_t> pointTurning;    ///< ticks the point's room has been held the other way
        uint32_t lastAttackerTick = 0;
    };

    /// @brief What one tick changed.
    struct CastleStep {
        bool claimed = false;                  ///< the claim fell this tick (the Great Winch is thrown)
        bool tieBreak = false;                 ///< it fell by the tie-break
        std::vector<uint8_t> moveOut;          ///< slots inside the curtain to move to an attacker point (tie-break only)
        bool live = false;                     ///< Muster ended: Live begins
        bool reopened = false;                 ///< Muster gave up waiting: Open again
        std::vector<uint32_t> pointsChanged;   ///< defenders' points lost or regained this tick
    };

    bool InDome(const CastleEventPlan& plan, const glm::vec3& feet);

    /// @brief One tick of the event's rules (Open, Muster and the points; Live's end is the round's).
    CastleStep StepCastleEvent(CastleEventState& state, const CastleEventPlan& plan, std::span<const CastlePlayer> players, uint32_t tick,
                               const CastleEventRules& rules = {});

    /// @brief A dead defender's default point: the free point nearest to `deathAt` with no attacker within
    /// enemyNearPoint; -1 when none is free.
    int32_t DefaultDefenderPoint(const CastleEventState& state, const CastleEventPlan& plan, std::span<const CastlePlayer> players,
                                 const glm::vec3& deathAt, const CastleEventRules& rules = {});
    /// @brief A dead attacker's default point: the one with the fewest living players of its own side within ownNearPoint
    /// (then the farthest from the living defenders, then the lowest index), never one with a living player of another side
    /// within enemyNearPoint (unless every point has one).
    int32_t DefaultAttackerPoint(const CastleEventState& state, const CastleEventPlan& plan, std::span<const CastlePlayer> players, uint32_t side,
                                 const CastleEventRules& rules = {});

    /// @brief An attacker side's tickets (castle-siege.md "Uneven fights"): 4 D + 2 S.
    int32_t CastleTickets(uint32_t defenders, uint32_t sideSize);

    // --- the siege compass ([castle-7], castle-siege.md "Siege compass (defenders)") --------------------------------

    /// @brief A mark's kind; wire values (SiegeMark).
    enum class SiegeMarkKind : uint8_t { Clear = 0, Breach = 1, Spawn = 2, Ward = 3, Gate = 4, Plug = 5, Digging = 6, PointLost = 7 };
    inline constexpr uint8_t kMaxSiegeMarkKind = 7;
    inline constexpr uint32_t kSiegeMarks = 32;
    const char* ToString(SiegeMarkKind kind);

    /// @brief One mark as the defenders see it: where (world metres), what, how many.
    struct SiegeMarkView {
        SiegeMarkKind kind = SiegeMarkKind::Clear;
        uint8_t place = 0;                     ///< the index in the plan's list of that kind
        uint8_t count = 0;
        glm::vec2 at{0.0f};                    ///< world x, z
        bool fresh = false;                    ///< bright: new within 10 s
        bool sticky = false;                   ///< stays until its cause ends (a breach, the plug, a lost point)
        friend bool operator==(const SiegeMarkView&, const SiegeMarkView&) = default;
    };

    /// @brief The places the compass watches (from the plan).
    struct SiegeCompassPlan {
        std::vector<CastleRoom> breaches;      ///< the weak spots and the gates' jambs: open when half their colliders are gone
        std::vector<CastleRoom> gates;         ///< G1, G2, G3, the postern: an operation that meets one is an attack on it
        std::vector<CastleRoom> wards;         ///< the barbican, the outer ward, the core, the keep, the tunnel
        CastleRoom plug;                       ///< the tunnel's tuff plug
        CastleRoom mine;                       ///< the mine's tuff band
    };
    SiegeCompassPlan MakeSiegeCompassPlan(const voxel::FortPlan& plan);

    /**
     * @brief The defenders' compass (server only): it hears the operations, the respawns and the points, reads the voxels
     * of the places it watches and the attackers' feet, and keeps at most kSiegeMarks marks with their lifetimes.
     */
    class SiegeCompass {
    public:
        explicit SiegeCompass(SiegeCompassPlan plan) : m_Plan(std::move(plan)) {}
        /// @brief An operation changed voxels in [lo, hi] (world metres) at `tick`.
        void OnOperation(const glm::vec3& lo, const glm::vec3& hi, uint32_t tick);
        /// @brief An attacker stood up at attacker point `point` (its feet `at`).
        void OnAttackerSpawn(uint32_t point, const glm::vec3& at, uint32_t tick);
        /// @brief A defenders' point was lost or regained.
        void OnPoint(uint32_t point, const glm::vec3& at, bool lost, uint32_t tick);
        /// @brief One tick: breaches and the plug read from `world` where an operation touched them, the wards counted
        /// every 30 ticks from the living attackers' feet, lifetimes run out. Returns the mark slots that changed.
        std::vector<uint32_t> Step(const voxel::World& world, const voxel::MaterialLibrary& materials, std::span<const glm::vec3> attackers,
                                   uint32_t tick);
        const std::array<SiegeMarkView, kSiegeMarks>& Marks() const { return m_Marks; }

    private:
        struct Slot {
            uint64_t key = 0;                  ///< kind << 32 | place
            uint32_t until = 0;                ///< 0 sticky
            uint32_t since = 0;
        };
        uint32_t Put(SiegeMarkKind kind, uint8_t place, uint8_t count, glm::vec2 at, uint32_t until, bool sticky, uint32_t tick);
        void Drop(uint64_t key);
        SiegeCompassPlan m_Plan;
        std::array<SiegeMarkView, kSiegeMarks> m_Marks{};
        std::array<Slot, kSiegeMarks> m_Slots{};
        std::vector<uint32_t> m_Changed;
        std::vector<uint32_t> m_BreachStart, m_BreachDirty;
        uint32_t m_PlugStart = 0;
        bool m_PlugDirty = true, m_PlugOpen = false;
        std::vector<bool> m_BreachOpen;
    };
}
