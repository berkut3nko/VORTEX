module;

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

export module vortex.net:server_parts;

import vortex.sim;

// The parts of a session server's state that need no peer, zone or transport (design/cleanup.md R8): the fight's state and
// Hollowkeep's event. Server::Impl holds each by value (`fight`, `castleEvent`); they are exported so that a test can
// make one alone. The peer table, the event log and the zone set hold the server's internal types and stay in the
// internal partition (internal/ServerImpl.cppm).
export namespace vortex::net::parts {

    /// [wp-7] The fight (fight.md; ServerFight.cpp): each slot's fighter, the round, Felling's crowns and towers, the
    /// roster flag and the session's end.
    struct FightState {
        std::array<sim::FighterState, 256> fighters{};      ///< by slot
        sim::Round round;
        std::array<uint32_t, 2> teamSpawnCount{};
        struct Crown {
            glm::ivec3 min{0}, max{0};
            uint32_t voxels = 0;
        };
        std::array<Crown, 2> crowns{};                       ///< Felling: each team's crown box
        std::vector<sim::WorldOp> towerOps;                  ///< Felling: both towers' boxes, built at the start, again when Live begins
        bool rosterChanged = false;                          ///< a Roster is sent at the end of StepFight (once per tick at most)
        /// A sandbox world server's shared areas (open-world.md "Shared areas"): a Roster to every joined player outside the
        /// castle event zone (whose members get the event's scoped Roster), sent after the event's step.
        bool areasChanged = false;
        std::array<bool, 2> felled{};
        bool sessionOver = false;                            ///< the Ended phase ran out
        bool endNow = false;                                 ///< ... with end_session: disconnect every peer after this tick's Flush
        sim::RoundPhase loggedPhase = sim::RoundPhase::Warmup;
    };

    /// [castle-8] Hollowkeep's event on a world server (castle-siege.md "Entry: walk in from the open world";
    /// ServerCastleWorld.cpp): the event zone, its template and rules, the reset in place and the counters.
    struct CastleWorld {
        sim::RegionTemplate tmpl;                  ///< the castle's template: mechanisms, props, lights (no operations)
        sim::FightRules rules;                     ///< the event's rules (Rules() in a CastleScope)
        uint32_t zoneId = 0;                       ///< the event zone (0: not loaded)
        bool built = false;                        ///< its mechanisms and props are made
        bool lightsMade = false;                   ///< the template's lights are sent (once: every client keeps them)
        bool refusedLogged = false;
        uint32_t madeTick = 0, lastNearTick = 0;
        uint32_t resetTick = 0;                    ///< the reset in place runs at this tick (0: none planned)
        /// The reset in place while it runs (castle-siege.md "Time limits and the reset"): from the reset tick to the
        /// castle's opening.
        struct Reset {
            bool running = false;
            uint32_t tick = 0;                     ///< the reset tick (the moves and the despawns)
            std::vector<glm::ivec3> chunks;        ///< the dome's edited chunks, made again in this order
            size_t next = 0;                       ///< the first of `chunks` not made again yet
            uint32_t moved = 0, despawned = 0, ticks = 0, maxChunks = 0, rescans = 0;
            uint64_t bytes = 0;
            std::set<uint8_t> clients;
            double ms = 0.0, maxTickMs = 0.0;
        } reset;
        struct Stats {
            uint32_t loads = 0, ends = 0, enters = 0, leaves = 0, guardRefused = 0, resets = 0;
            uint32_t yields = 0;   ///< ends that gave the slots to a player's new zone (YieldEventZone)
            uint32_t lastResetChunks = 0, lastResetBodies = 0, lastResetMoved = 0, lastResetClients = 0;
            uint32_t lastResetTicks = 0, lastResetMaxChunks = 0;
            double lastResetMaxTickMs = 0.0;
            uint64_t lastResetBytes = 0;
            double lastLoadMs = 0.0, lastResetMs = 0.0;
            uint32_t lastLoadTicks = 0;
        } stats;
    };

    /// [castle-6] One run of Hollowkeep's event, from Open to the reset: everything the reset in place sets back to its
    /// default (CastleEvent::ResetRun). A new field here is reset with the others.
    struct CastleEventRun {
        sim::CastleEventState state;
        std::map<uint32_t, int32_t> tickets;                 ///< an attacker side's tickets in Live
        std::array<bool, 256> wasDead{};
        std::array<uint8_t, 256> spawnChoice{};              ///< SpawnChoice of each slot for its next respawn (0 the default)
        sim::CastleEventView view;                           ///< the newest view (RoundUpdate's tail)
        sim::CastleEventView viewSent;                       ///< the view the last RoundUpdate carried (claim progress in 30-tick steps)
        uint32_t holdSide = 0;                               ///< the attacker side that holds the sanctum now (0 none or contested)
        uint8_t escaped = 0, winnerSide = 0;
        size_t sidesKept = 0;                                ///< slotSide's size at the last roster
        std::map<uint32_t, uint32_t> members;                ///< Live: each attacker side's members counted for its tickets
        std::array<std::array<bool, 256>, sim::kSiegeMarks> markTo{};   ///< a breach mark sent to a slot of its opener's side
        friend bool operator==(const CastleEventRun&, const CastleEventRun&) = default;
    };

    /// [castle-6] Hollowkeep's event (castle-siege.md "The event"; FightRules::castleEvent) and [castle-8] its world server
    /// part. What outlives a run: the plan, the slots' joins (side ids), the compass and its timings, the world part.
    struct CastleEvent {
        std::optional<sim::CastleEventPlan> plan;
        CastleEventRun run;
        std::array<uint32_t, 256> joins{};                   ///< leaves per slot: a player alone is side 2000 + slot + 256 x joins
        std::optional<sim::SiegeCompass> compass;            ///< [castle-7] the defenders' compass
        double compassMs = 0.0, compassMaxMs = 0.0;          ///< the compass's step time with bay tests since the last log
        uint32_t compassSteps = 0;
        uint8_t opCaster = 0;                                ///< slot + 1 of the cast that runs now (0: none), for the compass
        std::optional<CastleWorld> world;                    ///< [castle-8] the event on a world server
        /// [castle-8] A CastleScope is open: Rules() is the event's, the players are its members, `tmpl` is the castle's.
        bool scope = false;

        /// The reset in place's end (castle-siege.md "Time limits and the reset"): the run back to its defaults, new marks
        /// for the compass (its plan never changes: planning the fort again took 9 ms of the one-tick reset).
        void ResetRun() {
            run = CastleEventRun{};
            if (compass) {
                sim::SiegeCompassPlan kept = compass->Plan();
                compass.emplace(std::move(kept));
            }
        }
    };
}
