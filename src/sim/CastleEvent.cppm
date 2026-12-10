module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

export module vortex.sim:castle;

import vortex.voxel;
import :combat;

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
        uint32_t abandonTicks = 1200;          ///< 20 s in Live with no living defender inside the curtain: abandoned
        uint32_t abandonedHoldTicks = 600;     ///< the hold that wins while the castle is abandoned (10 s)
        uint32_t leaveTicks = 300;             ///< a leave within 5 s of damage from another side is a death (cause Leave)
        uint32_t forfeitTicks = 1800;          ///< 30 s in Live with no defender in the dome: Forfeit (win condition 5)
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
        uint32_t contest = 0;                  ///< Open: living players of other sides inside the curtain this tick
        bool waiting = false;                  ///< Muster: no attacker side in the dome this tick
        uint32_t emptyTicks = 0;               ///< Live: ticks with no living defender inside the curtain
        bool abandoned = false;                ///< Live: emptyTicks reached abandonTicks (until a defender comes back)
        uint32_t noDefenderTicks = 0;          ///< Live: ticks with no defender (alive or dead) in the dome
        std::map<uint8_t, bool> inDome;        ///< each slot's membership on the last tick (the leave rule)
        std::map<uint32_t, uint8_t> sideTag;   ///< a side's wire tag (1-255), given in order of first sight
        friend bool operator==(const CastleEventState&, const CastleEventState&) = default;
    };

    /// @brief What one tick changed.
    struct CastleStep {
        bool claimed = false;                  ///< the claim fell this tick (the Great Winch is thrown)
        bool tieBreak = false;                 ///< it fell by the tie-break
        std::vector<uint8_t> moveOut;          ///< slots inside the curtain to move to an attacker point (tie-break only)
        bool live = false;                     ///< Muster ended: Live begins
        bool reopened = false;                 ///< Muster gave up waiting: Open again
        std::vector<uint32_t> pointsChanged;   ///< defenders' points lost or regained this tick
        std::vector<uint8_t> left;             ///< slots that crossed the dome outward this tick (Muster and Live)
        bool abandonedChanged = false;         ///< the castle became abandoned, or a defender came back
        bool forfeit = false;                  ///< Live: no defender in the dome for forfeitTicks (the round ends Forfeit)
    };

    bool InDome(const CastleEventPlan& plan, const glm::vec3& feet);
    /// @brief A player's side for the event: the side kept for its slot, else `fallback` (its party's side now).
    uint32_t CastleSideOf(const CastleEventState& state, uint8_t slot, uint32_t fallback);
    /// @brief The wire tag of `side` (1-255; 0 for side 0): given once, in order of first sight, kept for the event.
    uint8_t CastleSideTag(CastleEventState& state, uint32_t side);
    /// @brief The held castle box (castle-siege.md "Phases"): in Open every cast whose point is inside the curtain is held,
    /// in Muster the casts of every side but the defenders'. Live and Ended hold nothing.
    bool CastleCastHeld(const CastleEventState& state, const CastleEventPlan& plan, uint32_t side, const glm::vec3& at);
    /// @brief The hold that wins now: rules.abandonedHoldTicks while the castle is abandoned, else `holdTicks`.
    uint32_t CastleHoldTicks(const CastleEventState& state, uint32_t holdTicks, const CastleEventRules& rules = {});
    /// @brief The attacker sides with a living player in the sanctum (`inSanctum` tells it per player, in the order of
    /// `players`); one side holds, two or more contest.
    std::vector<uint32_t> CastleSidesIn(const CastleEventState& state, std::span<const CastlePlayer> players, const std::vector<bool>& inSanctum);
    /// @brief Forfeit's winner (castle-siege.md "Win conditions" 5): of the attacker sides with a player in the event, the
    /// one with the most credited kills (`kills` by side), then the one that entered the dome first, then the lowest side;
    /// 0 when no attacker side is left (the event ends with no winner).
    uint32_t CastleForfeitWinner(const CastleEventState& state, std::span<const CastlePlayer> players, const std::map<uint32_t, uint32_t>& kills);
    /// @brief A respawn delay (castle-siege.md "Uneven fights"): clamp(180 x own count / largest enemy side, 120, 600) ticks.
    uint32_t CastleRespawnTicks(uint32_t ownCount, uint32_t largestEnemyCount);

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

    // --- the event on the wire and on the HUD ([castle-6]) ---------------------------------------------------------------

    /// @brief One attacker side's tickets as the players see them.
    struct CastleSideTickets {
        uint8_t side = 0;                      ///< the side's tag
        uint16_t tickets = 0;
        friend bool operator==(const CastleSideTickets&, const CastleSideTickets&) = default;
    };
    inline constexpr size_t kMaxCastleSides = 16;

    /// @brief The event as every member sees it (net::RoundUpdate's tail since protocol 27). Side values are tags
    /// (CastleSideTag); the dome is in whole metres.
    struct CastleEventView {
        uint8_t flags = 0;                     ///< kEvent, kWaiting, kAbandoned
        uint8_t defenders = 0;                 ///< the defending side's tag (0 before the claim)
        uint8_t claimSide = 0;                 ///< Open: the side the claim counts for (0 none)
        uint16_t claimTicks = 0;               ///< Open: the claim's progress
        uint16_t claimNeed = 0;                ///< Open: the progress that claims
        uint8_t contest = 0;                   ///< Open: living players of other sides inside the curtain
        uint8_t pointsLost = 0;                ///< bit k: the defenders' point k is lost
        uint8_t escaped = 0;                   ///< Ended by Held: living defenders outside the curtain
        uint8_t winnerSide = 0;                ///< Ended by Held: the attacker side that held
        uint32_t resetTick = 0;                ///< [castle-8]: the tick the castle resets (0 none)
        int16_t domeX = 0, domeZ = 0;          ///< the dome's centre, world metres
        uint8_t domeRadius = 0;                ///< metres
        std::vector<CastleSideTickets> tickets;   ///< Live: each attacker side's tickets (at most kMaxCastleSides)
        static constexpr uint8_t kEvent = 1, kWaiting = 2, kAbandoned = 4, kFlags = 7;
        bool Active() const { return (flags & kEvent) != 0; }
        friend bool operator==(const CastleEventView&, const CastleEventView&) = default;
    };
    /// @brief The view of the server's state; `tickets` are the attacker sides' tickets by side id (Live).
    CastleEventView MakeCastleEventView(CastleEventState& state, const CastleEventPlan& plan, const std::map<uint32_t, int32_t>& tickets,
                                        const CastleEventRules& rules = {});
    /// @brief Whether `feet` (world metres) stand in the view's dome (x and z only).
    bool InDome(const CastleEventView& view, const glm::vec3& feet);

    /// @brief What the HUD reads for the event (the game's FightHud; the same text on every server mode).
    struct CastleHudInput {
        const CastleEventView& view;
        RoundPhase phase = RoundPhase::Warmup;
        uint32_t phaseEndTick = 0;
        uint8_t winner = 0;
        RoundEnd end = RoundEnd::None;
        uint8_t ownSide = 0;                   ///< the own side's tag (the roster's); 0 = not in the event
        uint32_t serverTick = 0;
        float tickSeconds = 1.0f / 60.0f;
        bool dead = false;
        bool noSpawn = false;                  ///< dead with no spawn point to stand up at
    };
    struct CastleHudText {
        std::string banner;                    ///< top centre: the phase with its timer, the claim, the tickets
        std::string role;                      ///< under it: YOU DEFEND, YOU ATTACK or the open line
        std::string crossing;                  ///< at the dome crossing, 3 s: HOLLOWKEEP - <PHASE> and the role
        std::string notice;                    ///< a line under the role: abandoned, the reset, a dead defender's wait
        std::string result;                    ///< Ended: who won and how
    };
    CastleHudText MakeCastleHudText(const CastleHudInput& in);
    /// @brief What a player near the castle is told (castle-siege.md "The guide"; presentation only, from the view the
    /// client has): where the event starts, how, and why magic is off. The owner's playtest of 2026-12-09: players at a
    /// shut gate with no magic did not know how to start the event.
    struct CastleGuideInput {
        const CastleEventView& view;
        RoundPhase phase = RoundPhase::Warmup;
        uint32_t phaseEndTick = 0;
        uint32_t serverTick = 0;
        float tickSeconds = 1.0f / 60.0f;
        uint8_t ownSide = 0;                   ///< the own side's tag; 0 = not in the event yet
        glm::vec3 feet{0.0f};
        CastleRoom hall;                       ///< CastleEventPlan::hall (the client plans the castle as the server does)
        CastleRoom curtain;                    ///< CastleEventPlan::curtain: where casts are held
    };
    struct CastleGuide {
        bool pin = false;                      ///< a world marker at `pinAt`, on the HUD and the map
        glm::vec3 pinAt{0.0f};                 ///< world metres: the hall's floor middle
        std::string pinText;                   ///< the marker's words (the HUD adds the distance)
        std::vector<std::string> hints;        ///< lines while in the dome: what the event is, how it starts, the magic
        std::string prompt;                    ///< standing in the hall: the claim's words and time
    };
    CastleGuide MakeCastleGuide(const CastleGuideInput& in);
    /// @brief The refused cast's reason at the castle (CastRejection::Held): why magic is off and when it comes back.
    std::string CastleHeldReason(const CastleGuideInput& in);
    /// @brief The map's landmark name for the hall (at most 16 characters).
    inline constexpr const char* kCastleHallLandmark = "EVENT START";

    /// @brief The offline game's crossing line (an offline game has no event).
    inline constexpr const char* kCastleOfflineLine = "THE SIEGE NEEDS THE SERVER - PLAYING OFFLINE";

    // --- the siege compass ([castle-7], castle-siege.md "Siege compass (defenders)") --------------------------------

    /// @brief A mark's kind; wire values (SiegeMark).
    enum class SiegeMarkKind : uint8_t { Clear = 0, Breach = 1, Spawn = 2, Ward = 3, Gate = 4, Plug = 5, Digging = 6, PointLost = 7 };
    inline constexpr uint8_t kMaxSiegeMarkKind = 7;
    inline constexpr uint32_t kSiegeMarks = 32;
    /// [castle-5] The bell's marks: Ward marks with places from kBellPlace (the plan's wards are 0-4), at most kBellMarks,
    /// for kBellTicks after a ring; the bell rings again kBellCooldownTicks after a ring.
    inline constexpr uint8_t kBellPlace = 64, kBellMarks = 8;
    inline constexpr uint32_t kBellTicks = 480, kBellCooldownTicks = 3600;
    const char* ToString(SiegeMarkKind kind);

    /// @brief One mark as the defenders see it: where (world metres), what, how many.
    struct SiegeMarkView {
        SiegeMarkKind kind = SiegeMarkKind::Clear;
        uint8_t place = 0;                     ///< the index in the plan's list of that kind
        uint8_t count = 0;
        glm::vec2 at{0.0f};                    ///< world x, z
        bool fresh = false;                    ///< bright: new within 10 s
        bool sticky = false;                   ///< stays until its cause ends (a breach, the plug, a lost point)
        uint8_t opener = 0;                    ///< a breach: slot + 1 of the caster whose operation opened it (0 unknown)
        friend bool operator==(const SiegeMarkView&, const SiegeMarkView&) = default;
    };

    /// @brief A 4 m piece of a wall run (castle-siege.md "Siege compass"): the through-line test reads its lines across the
    /// wall's thickness, from the floor on its inner side to 1.75 m over it.
    struct WallBay {
        glm::vec2 a{0.0f};                     ///< world x, z of the bay's start on the wall's middle line
        glm::vec2 along{1.0f, 0.0f};           ///< unit vector along the run
        glm::vec2 out{0.0f, 1.0f};             ///< unit vector to the attackers' side
        float length = 4.0f;
        float inner = 1.5f, outer = 3.5f;      ///< the lines run from -inner to +outer metres along `out`
        float top = 0.0f;                      ///< the wall walk over the bay (world metres): the floor search starts here
        CastleRoom box;                        ///< the bay's bounds (an operation that meets it marks it for a test)
    };
    inline constexpr uint32_t kBreachLines = 112;   ///< 1 m x 1.75 m of lines at 0.125 m: a breach

    /// @brief The places the compass watches (from the plan).
    struct SiegeCompassPlan {
        std::vector<CastleRoom> breaches;      ///< the weak spots and the gates' jambs: open when half their colliders are gone
        std::vector<CastleRoom> gates;         ///< G1, G2, G3, the postern: an operation that meets one is an attack on it
        std::vector<CastleRoom> wards;         ///< the barbican, the outer ward, the core, the keep, the tunnel
        std::vector<WallBay> bays;             ///< the wall runs in 4 m bays; a breach mark's place is breaches.size() + bay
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
        /// @brief An operation of player `player` (slot + 1; 0 none) changed voxels in [lo, hi] (world metres) at `tick`.
        void OnOperation(const glm::vec3& lo, const glm::vec3& hi, uint32_t tick, uint8_t player = 0);
        /// @brief A gate's mechanism was touched at `at` (world metres): a hit that took its voxels, or an attacker's use of
        /// it or of its lever. A gate whose box, grown by 2 m, holds `at` is marked for 10 s.
        void OnGateTouch(const glm::vec3& at, uint32_t tick);
        /// @brief [castle-5] The bell was rung at `tick` (castle-siege.md "Other interactions"): for kBellTicks every living
        /// attacker inside the curtain (a ward but the barbican) is a Ward mark of its own (place kBellPlace + k, count 1, at
        /// its feet, at most kBellMarks), moved every 30 ticks.
        void OnBell(uint32_t tick);
        bool Ringing(uint32_t tick) const { return tick < m_BellUntil; }
        /// @brief An attacker stood up at attacker point `point` (its feet `at`).
        void OnAttackerSpawn(uint32_t point, const glm::vec3& at, uint32_t tick);
        /// @brief A defenders' point was lost or regained.
        void OnPoint(uint32_t point, const glm::vec3& at, bool lost, uint32_t tick);
        /// @brief One tick: breaches and the plug read from `world` where an operation touched them, the wards counted
        /// every 30 ticks from the living attackers' feet, lifetimes run out. Returns the mark slots that changed.
        std::vector<uint32_t> Step(const voxel::World& world, const voxel::MaterialLibrary& materials, std::span<const glm::vec3> attackers,
                                   uint32_t tick);
        const std::array<SiegeMarkView, kSiegeMarks>& Marks() const { return m_Marks; }
        const SiegeCompassPlan& Plan() const { return m_Plan; }
        /// @brief The through-line test's work so far: bays tested and voxels read (the server logs the cost).
        uint64_t BayTests() const { return m_BayTests; }
        uint64_t BayVoxels() const { return m_BayVoxels; }
        /// @brief Marks made so far, by kind (a refresh of a live mark is not a new one): the siege sim's marks line.
        const std::array<uint32_t, kMaxSiegeMarkKind + 1>& Made() const { return m_Made; }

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
        std::vector<uint8_t> m_BreachOpener;
        uint32_t m_PlugStart = 0;
        bool m_PlugDirty = true, m_PlugOpen = false;
        std::vector<bool> m_BreachOpen;
        std::vector<uint8_t> m_BayDirty, m_BayOpener;
        std::vector<bool> m_BayOpen;
        std::vector<float> m_BayFloor;         ///< the floor found at the first test (NaN: not yet)
        uint64_t m_BayTests = 0, m_BayVoxels = 0;
        std::array<uint32_t, kMaxSiegeMarkKind + 1> m_Made{};
        uint32_t m_BellUntil = 0;
    };
    /// @brief The through-line test of one bay over `floor`: the lines across the wall that are free of colliders all the
    /// way through (at most 32 x 14 at 0.125 m); `voxelsRead` counts the reads.
    uint32_t BayLinesThrough(const voxel::World& world, const voxel::MaterialLibrary& materials, const WallBay& bay, float floor,
                             uint64_t* voxelsRead = nullptr);
}
