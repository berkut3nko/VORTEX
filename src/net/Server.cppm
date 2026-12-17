module;

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <string>
#include <vector>

export module vortex.net:server;

import vortex.voxel;
import vortex.sim;
import :transport;
import :messages;
import :session;
import :entities;
import :sync;

export namespace vortex::net {

    /// @brief How a Server is built: the session, the simulation sizes, and the per-tick budgets.
    struct ServerSettings {
        SessionConfig session;
        /// [pz-3] The quest file: progress by player name (puzzles.md "Quests and progress"); empty: in memory only.
        std::string questFile;
        /// Job threads and physics sizes; the world (voxel size, window, height range, memory
        /// only) comes from the session and sim::ServerConfig is applied on top.
        sim::SimulationConfig simulation;
        /// The event budget (docs/design/networking.md "Transport": est. 24 kB/s, burst 16 kB):
        /// credit per tick and its cap. A queued cast waits while the credit is spent. Terrain
        /// operations charge it; entity events (stage 6) do not (ServerStats::entityEventBytes).
        uint32_t eventBytesPerTick = 400;
        /// The siege simulation's sides (castle-siege.md "The tool"): the team of each slot in a fight; a slot past the end,
        /// or 0, takes sim::PickTeam's.
        std::vector<sim::TeamId> slotTeams;
        /// The siege simulation's spawn of each slot (world x, z; the feet on the ground under it), at the join and at every
        /// respawn; a slot past the end takes its team's.
        std::vector<glm::vec2> slotSpawns;
        uint32_t eventBurstBytes = 16384;
        /// The entity event budget (review of stage 6), apart from the cast queue's (casts never wait
        /// for it: entity events follow from Jolt, shred.md R5): credit per tick and its cap. Every
        /// entity event charges it; while it is spent a cast makes no new server body (its pieces are
        /// client rubble, sim::PieceSlot::OverByteBudget: a terrain piece with no model on the wire, an
        /// object piece a fragment) and a damaged replicated object is let go as client rubble
        /// (EntityDespawn{ToRubble}, 6 bytes; a client keeps its copy as it was) instead of an
        /// ObjectModel with its whole model. Rests, wakes, despawns and placed objects are always sent (they are small or bounded
        /// by their own limits). 200 B a tick = 12 kB/s, half the terrain budget.
        uint32_t entityEventBytesPerTick = 200;
        uint32_t entityEventBurstBytes = 16384;
        /// The cast work budget per tick (sim::CastWork units, shred.md R5).
        uint64_t castWorkPerTick = sim::kCastWorkPerTick;
        /// A cast that has waited this many ticks runs whatever the budgets say (logged, counted).
        uint32_t maxCastWaitTicks = 6;
        /// Largest EventBatch the server makes (more events go into the next batch; one event
        /// larger than this is a batch of its own). A batch also holds at most kMaxMaskVoxels of
        /// masks (what a client decodes).
        uint32_t maxBatchBytes = 16384;
        /// Live events are not held by bytes in flight (stage 7a: a joiner starts at its join point,
        /// there is no join log to pace; plan amendment 2). A test may still hold a peer's next batch
        /// while this much is in flight to it (ITransport::ReliableBytesInFlight). 0 = never.
        uint32_t maxEventBytesInFlight = 0;
        /// A peer with more than this in flight (reliable bytes it has not taken) is disconnected
        /// (ServerStats::peersTooSlow): the memory bound of a client that stopped reading.
        size_t maxPeerBacklogBytes = size_t{8} << 20;
        /// Bulk (ChunkData, the entity baseline, model answers; stage 7a): the delay-based window
        /// (BulkPacer), an optional hard cap in bytes per second per peer (0 = none; tests, admins),
        /// and the distance (metres, horizontal) within which a peer's chunks go before its baseline.
        BulkPacerSettings bulkPacer;
        /// Stage 8 (O2): the bulk window's ceiling for a peer in server terrain mode (its whole window comes
        /// as bulk: 16 MiB on the playground); 0 = the same ceiling as everyone's. A larger window only
        /// fills when the peer's round trip stays near its base (the pacer's delay rule still holds).
        size_t terrainBulkCeilingBytes = 0;
        double maxBulkBytesPerSecond = 0.0;
        float bulkNearMetres = 32.0f;
        /// The join's baseline is sent nearest the spawn first; after the entities that come within
        /// this many metres of it (3D, the model's extent included) a BaselineNear opens the joiner's
        /// start gate (review of stage 7a: the far ones no longer hold the player).
        float baselineNearMetres = 32.0f;
        /// A peer's request answers (ChunkRequest coordinates, ModelRequest NetIds) queued at most;
        /// beyond, the peer is disconnected as for a broken sync message (review of stage 7a: a
        /// repeated request cannot grow the queue without bound). Repeats of a queued one are free.
        uint32_t maxQueuedAnswers = 1u << 17;
        /// Tests: count every ChunkRequest coordinate as received, per coordinate
        /// (Server::ChunkRequestCounts). Off by default: the map would grow with every coordinate any
        /// peer ever asked for (recheck of stage 7a, 4).
        bool countChunkRequests = false;
        /// A connected peer that has not sent a valid Hello after this many ticks is disconnected.
        uint32_t helloTimeoutTicks = 600;
        /// A refused peer is disconnected once its refusal has left the transport, or after this many ticks.
        uint32_t closeGraceTicks = 120;
        /// CastRecords kept (the most recent; running totals are in ServerStats).
        uint32_t castRecordLimit = 4096;
        /// Movement and cast tuning of every player; sent in Welcome (clients predict with it).
        sim::PlayerTuning player;
        /// Inputs a player may be ahead of the server (docs/design/networking.md "Time and ticks": the
        /// queue holds 16 per player; inputs further ahead are dropped - also the speed-hack bound).
        uint32_t inputQueueTicks = 16;
        /// A missing input repeats the last movement for this many ticks, then the player stands.
        uint32_t repeatInputTicks = 6;
        /// Players' crates (sim::PlayerButton_Crate, the game's E key; networking stage 6): a crate
        /// edge drops the playground's crate `crateDistance` metres along the look from the eye, at
        /// most one per player every `crateCooldownTicks`; a player's crate beyond
        /// `maxCratesPerPlayer` removes its oldest (EntityDespawn{Destroyed}). A crate is refused while
        /// sim::ReplicationConfig::maxAwakePieces replicated bodies are awake (the snapshot budget), and
        /// a player's crates go when the player leaves (EntityDespawn{Destroyed}).
        uint32_t crateCooldownTicks = 30;
        uint32_t maxCratesPerPlayer = 8;
        float crateDistance = 3.0f;
        /// Snapshots (stage 6): at most this many bytes; the awake bodies that fit after the players
        /// go by a priority that grows with every snapshot a body was left out of and shrinks with its
        /// distance from the client's player (1 + distance / bodyPriorityMetres).
        size_t snapshotBytes = kSnapshotBudgetBytes;
        float bodyPriorityMetres = 16.0f;
        /// The checks (stage 7b): a HashCheck per joined peer every `hashCheckTicks` (once its first
        /// window ack went out) with the chunks `hashCheck` picks, and an EntityCheck every
        /// `entityCheckTicks` (once its baseline ended), half a period after its HashCheck; both
        /// staggered by slot and sent right after the peer's events (0 turns one off: tests).
        uint32_t hashCheckTicks = 120;
        uint32_t entityCheckTicks = 120;
        HashCheckSettings hashCheck;
        /// [mag-2] Live or pending zones in the region and per player (magic.md "Caps"): a spell over them is refused
        /// TooManyZones when it runs.
        /// [world-2b2] With zone_window: over this many bytes in the edit store, casts and spells are refused (Outside;
        /// open-world.md "The edit store").
        uint64_t editStoreCapBytes = 512ull << 20;
        /// [castle-8] With `castle_event`: the reset in place runs this long after the event's Ended phase (castle-siege.md
        /// "Time limits and the reset": 60 s), and the event's Live phase lasts `castleRoundTicks` (0: the 600 s of the design).
        uint32_t castleResetTicks = 3600;
        uint32_t castleRoundTicks = 0;
        uint32_t maxZones = 32;
        uint32_t maxZonesPerPlayer = 4;
    };

    /// @brief What server terrain mode cost one peer (stage 7b M-b; vortex_server's `Terrain:` lines):
    /// the bytes of its first terrain-mode update (the join, or the reset of a switch) and of each later
    /// window step - the TerrainAck and the ChunkData queued by it, counted as they are sent (a chunk
    /// dropped at dequeue counts nothing).
    struct TerrainPeerCost {
        bool terrainMode = false;
        uint32_t firstSeq = 0;            ///< the WindowUpdate it started with
        uint64_t joinAckBytes = 0, joinDataBytes = 0;
        uint32_t joinChunks = 0, joinUniform = 0;
        uint32_t steps = 0;
        uint64_t stepBytes = 0, maxStepBytes = 0;   ///< ack + data of the later updates: sum, and the largest one
        uint32_t queuedChunks = 0;        ///< chunks still queued for it
        uint32_t queuedOutsideWindow = 0; ///< ... of them outside its window (0 since the review of stage 7b: pruned)
        /// The TerrainAcks of the later updates alone (events channel), by the step's direction: along x
        /// only, along z only, both (review of stage 7b: protocol 10 codes the entering slab only).
        std::array<uint32_t, 3> ackSteps{};
        std::array<uint64_t, 3> ackStepBytes{}, maxAckStepBytes{};
        uint32_t maxQueuedChunks = 0;     ///< the most queued for it after a window update
    };

    /// @brief One cast as the server ran it (for logs, tests and the stage-8 delay histogram).
    struct CastRecord {
        uint8_t player = 0;               ///< 0 = a server-side cast (QueueCast); else slot + 1 of the player who cast it
        uint32_t queuedTick = 0;
        uint32_t tick = 0;                ///< The tick it ran on.
        voxel::SphereQ sphere;
        uint16_t power = 0;
        uint32_t firstOpSeq = 0;          ///< Its carve.
        uint32_t opCount = 0;
        uint32_t eventBytes = 0;
        sim::CastWork work;
        bool overdue = false;             ///< Ran past the budgets after maxCastWaitTicks.
        /// Wall time of sim::Blast (shred.md R5: logged to see a miscalibration). Never read by
        /// the schedule: a replayed server must put every cast on the same tick.
        double seconds = 0.0;
        uint32_t islands = 0;             ///< Detach operations (pieces of every kind).
        uint32_t crumbs = 0;              ///< Islands in its ClearMask.
        uint32_t inBoxIslands = 0;        ///< Detach of islands inside the island box.
        uint32_t facePieces = 0;          ///< Detach of face-flood islands.
        uint32_t neckPieces = 0;          ///< Detach of parts the load check released.
        uint32_t neckCrumbs = 0;
        uint32_t searchErrors = 0;        ///< islandBoxUnloaded + attachedByUnloaded + neckUnloaded: must be 0.
    };

    struct ServerStats {
        double preloadSeconds = 0.0;      ///< LoadBlocking of the whole window at start.
        /// Wall clock of whole Ticks (receive to snapshots; logged only, review of stage 7b): the sum, the
        /// largest, and how many took longer than one tick (1/60 s). In a tool whose bots share the
        /// process and its cores, an upper bound.
        double tickSeconds = 0.0, maxTickSeconds = 0.0;
        uint32_t ticksTimed = 0, ticksOverBudget = 0;
        /// Ticks by wall clock in 0.25 ms buckets, the last one for 50 ms and more (TickPercentile).
        std::array<uint32_t, 201> tickHistogram{};
        /// @brief The tick time (seconds) under which `fraction` of the timed ticks stayed (bucket bound).
        double TickPercentile(double fraction) const {
            const double want = fraction * static_cast<double>(ticksTimed);
            double seen = 0.0;
            for (size_t i = 0; i < tickHistogram.size(); ++i) {
                seen += static_cast<double>(tickHistogram[i]);
                if (seen >= want && tickHistogram[i] > 0) return static_cast<double>(i + 1) * 0.00025;
            }
            return maxTickSeconds;
        }
        /// The phases of a Tick in their order (design/cleanup.md P0; logged only): wall clock summed over every
        /// timed tick, summed over the ticks that took longer than 1/60 s, and the largest single reading.
        static constexpr size_t kTickPhases = 12;
        static constexpr std::array<const char*, kTickPhases> kTickPhaseNames = {
            "receive", "zones", "streaming", "players", "casts", "fight", "holds", "physics", "bodies", "flush", "snapshots", "hashes"};
        std::array<double, kTickPhases> phaseSeconds{}, phaseSlowSeconds{}, phaseMaxSeconds{};
        uint32_t slowTicksLogged = 0;     ///< `Ticks: slow tick ...` lines written (at most 20 a run).
        uint32_t templateOps = 0;         ///< Operations 1..k of the template.
        uint32_t castsQueued = 0, castsRun = 0, castsRejected = 0, castsOverdue = 0;
        /// Ticks a cast waited in the queue: [0..6] and 7 or more.
        std::array<uint32_t, 8> castDelay{};
        uint32_t maxCastDelay = 0;
        uint32_t ticksWaitedForWork = 0;  ///< Ticks that ended with a cast waiting for the work budget.
        uint32_t ticksWaitedForBytes = 0; ///< ... for the event byte budget.
        uint64_t castWork = 0, maxCastWork = 0;
        uint64_t events = 0, eventBytes = 0;
        uint64_t skippedEvents = 0;       ///< [world-2b] opSeqs sent to a client as a SkipEvent (events of other sim zones)
        /// Bytes of entity events (stage 6), part of eventBytes; not charged to the cast queue's event
        /// credit (they follow from physics: a replayed server must schedule casts by counts only).
        uint64_t entityEventBytes = 0;
        uint32_t oversizeEvents = 0;      ///< Events larger than the burst (sent anyway, logged).
        uint32_t searchErrors = 0;        ///< Sum of CastRecord::searchErrors.
        uint32_t incompleteOps = 0;       ///< Operations the server's own world could not apply in full: an error.
        uint32_t opsRefusedNotLoaded = 0; ///< Operations refused whole: a chunk they touch was not loaded in the zone (not sent).
        uint32_t searchesNotLoaded = 0;   ///< Island searches that met a chunk not loaded in the zone (nothing freed; not an error).
        uint32_t clientsJoined = 0, clientsRefused = 0;
        uint32_t clientsDisconnected = 0; ///< Joined clients that left (or were dropped when the session failed).
        uint32_t peersTimedOut = 0;       ///< Peers that sent no Hello in time, or never took their refusal.
        uint64_t sentBytes = 0;           ///< Event batches and status messages.
        uint32_t sendsHeld = 0;           ///< Times a peer's next batch waited for its bytes in flight to drop (maxEventBytesInFlight).
        uint32_t maxBacklogEvents = 0;    ///< Most events made but not yet handed to one peer's transport.

        // Chunk sync (stage 7a).
        uint32_t windowUpdates = 0, windowAcks = 0;
        uint64_t ackedModified = 0;       ///< entering chunks the acks marked modified (queued as ChunkData)
        uint64_t chunkData = 0, chunkDataBytes = 0;
        uint32_t chunksDropped = 0;       ///< queued chunks that had left the peer's window at dequeue
        uint32_t chunksDeferred = 0;      ///< [world-2b2] dequeued chunks its sim zone still loaded: queued again once loaded
        uint32_t chunkRequests = 0, modelRequests = 0;   ///< coordinates / NetIds asked for
        uint32_t requestsIgnored = 0;     ///< ... outside the windows, or of NetIds that are gone
        uint32_t baselineEntities = 0;    ///< BaselineEntity messages (joins and model answers)
        uint64_t baselineBytes = 0;
        uint32_t baselineDropped = 0;     ///< baseline NetIds despawned before their dequeue
        uint64_t bulkBytes = 0;           ///< every bulk message
        uint64_t bulkHeld = 0;            ///< ticks a peer's bulk waited for its window (or the cap)
        uint32_t bulkOversize = 0;        ///< bulk messages over 16 KiB (one may overshoot the window)
        uint32_t peersTooSlow = 0;        ///< disconnected: over maxPeerBacklogBytes in flight
        uint32_t malformedRequests = 0;   ///< sync messages that did not decode or broke the window order: disconnected
        size_t minBulkWindow = 0, maxBulkWindow = 0;
        size_t maxBulkMessage = 0;        ///< the largest bulk message (one larger than the window goes alone)
        uint32_t bulkAlone = 0;           ///< bulk messages handed over past the window because no bulk was in flight
        /// Bulk messages handed over while the peer's bytes in flight (its live events) were already at
        /// or over the window: never (recheck of stage 7a, 1: the events alone filling the window hold
        /// the bulk, whatever the bulk in flight).
        uint32_t bulkOverWindow = 0;
        uint32_t modelRequestRepeats = 0; ///< ModelRequest NetIds already queued for that peer (ignored)
        uint32_t baselineNear = 0;        ///< BaselineNear markers sent

        // Checks (stage 7b).
        uint32_t hashChecksSent = 0;
        std::array<uint64_t, 3> hashCheckEntries{};   ///< by net::HashCheckKind: recent, modified, pristine
        uint32_t repairsRequested = 0;    ///< ChunkRequest coordinates with reason Repair (the clients' mismatches)
        uint32_t repairsSent = 0;         ///< ChunkData answers of such requests
        uint32_t entityChecksSent = 0;
        uint32_t entityListRequests = 0;  ///< EntityListRequests taken (one list per peer at a time)
        uint32_t entityListsMerged = 0;   ///< ... that came while that peer's list was still owed
        uint32_t entityListsSent = 0;
        /// Lists that waited for their peer's last list to be entityCheckTicks / 2 old (review of stage
        /// 7b: one list per peer per half check period, whatever a client asks). Each delayed list counts
        /// once, however many ticks it waited (recheck of stage 7b).
        uint32_t entityListsDelayed = 0;
        uint64_t entityListBytes = 0;
        double checkSeconds = 0.0, maxCheckSeconds = 0.0;   ///< wall clock of building the checks (logged only)
        // Server terrain mode (stage 7b M-b).
        uint32_t terrainModePeers = 0;    ///< peers that asked for it (kTerrainMode)
        uint32_t terrainAcks = 0;
        uint64_t terrainAckBytes = 0;
        uint64_t terrainUniform = 0;      ///< entering chunks the acks coded uniform (no data)
        uint64_t terrainData = 0;         ///< ... coded data the server holds Dense (code 1)
        uint64_t terrainHidden = 0;       ///< ... coded data the server holds Packed (code 3)
        uint32_t terrainChunkData = 0;    ///< ChunkData sent to terrain-mode peers
        uint64_t terrainChunkBytes = 0;
        double terrainAckSeconds = 0.0, maxTerrainAckSeconds = 0.0;   ///< wall clock of building the acks (logged only)
        /// ... of the acks of window steps alone (not a join or a reset, which describe the whole box).
        double maxTerrainStepAckSeconds = 0.0;
        uint32_t terrainStepAcks = 0;
        double terrainStepAckSeconds = 0.0;
        /// Wall clock of sorting the peers' bulk queues (the forced sorts of window updates, which the
        /// ack time includes, and the re-sorts when a player crosses a chunk border; logged only).
        double queueSortSeconds = 0.0, maxQueueSortSeconds = 0.0;
        /// Queued chunks taken out because they left their peer's window (review of stage 7b: a window
        /// update prunes the queue instead of leaving them to the dequeue).
        uint64_t queuePruned = 0;
        /// Wall clock of the bulk encodes (EncodeChunkAt, baseline entities) per tick: sum and the
        /// largest tick (logged only; review of stage 7a).
        double encodeSeconds = 0.0, maxEncodeSecondsPerTick = 0.0;
        /// Wall clock of the casts (logged only, never read by the schedule).
        double castSeconds = 0.0, maxCastSeconds = 0.0;
        double maxCastMsPer10k = 0.0;     ///< The highest ms per 10 000 work units of one cast (of at least 1000 units).
        /// Running totals over every cast (CastRecords keep only the most recent).
        uint64_t islands = 0, crumbs = 0, inBoxIslands = 0, facePieces = 0, neckPieces = 0;

        // Players (stage 4).
        uint64_t inputPackets = 0;        ///< InputBatch messages received
        uint64_t malformedInputs = 0;     ///< state-channel messages from a joined client that did not decode (ignored)
        uint64_t inputsQueued = 0;        ///< inputs for a tick not simulated yet
        uint64_t inputsLate = 0;          ///< inputs for a tick already simulated: they only refreshed the last input
        uint64_t inputsDuplicate = 0;     ///< inputs the server already had (every packet repeats the unacknowledged ones)
        uint64_t inputsTooEarly = 0;      ///< inputs inputQueueTicks or more ahead: dropped
        uint64_t inputsBeforeJoin = 0;    ///< inputs for a tick before the player joined (no client makes them): ignored
        uint64_t ticksRepeated = 0;       ///< player ticks without an input: the last movement repeated
        uint64_t ticksStood = 0;          ///< ... and after repeatInputTicks of them: no movement
        uint64_t heldTicks = 0;           ///< player ticks the gate held (terrain without a collider)
        uint32_t castsFromInputs = 0;     ///< cast edges the cooldown accepted, captured and queued (stage 5: the ray waits for the dequeue)
        uint32_t castsFromLateInputs = 0; ///< ... of them, found in a late input (judged and captured at the input's tick)
        uint32_t castsOnCooldown = 0;     ///< cast edges the cooldown at their input's tick refused (CastRejection::Cooldown)
        uint32_t castsMissed = 0;         ///< captured casts whose ray, cast at dequeue, met no terrain within castRange
        uint32_t castsAtBodies = 0;       ///< ... whose ray met a replicated body before the terrain (the cast is centred there)
        /// Jump edges found in a late input: carried to the next tick the server simulates (the
        /// client jumped at the input's tick, so this is a correction of the jump's timing, not a
        /// missing jump; review of stage 4).
        uint32_t jumpsFromLateInputs = 0;
        uint64_t snapshots = 0, snapshotBytes = 0;
        // [wp-7] The fight (docs/design/fight.md "Rules"; the `Fight:` line).
        uint32_t kills = 0;               ///< credited kills
        uint32_t deaths = 0;
        uint32_t damageEvents = 0;        ///< DealDamage calls that took health
        uint32_t damageTotal = 0;         ///< health taken in all
        uint32_t castsRefusedDead = 0;    ///< cast edges of a dead player (CastRejection::Dead)
        uint32_t castsRefusedNoCharge = 0;///< cast edges without a charge (CastRejection::NoCharge)
        uint32_t respawns = 0;            ///< lives started (the round's start counts every player)
        // [chr-3] the goblins (characters.md "Goblins"; the `Goblins:` line).
        uint32_t goblinKills = 0;         ///< goblins killed by players
        uint32_t goblinHits = 0;          ///< goblin swings that took a player's health
        uint32_t goblinDamage = 0;        ///< health the players took from goblins
        uint32_t goblinDamageTaken = 0;   ///< health the goblins took from players
        uint32_t trapHits = 0;            ///< [trap-1] trap strikes that took a player's health
        uint32_t trapDamage = 0;          ///< health the players took from traps
        uint32_t gangHits = 0;            ///< [foe-3] the gang's hits that took a player's health
        uint32_t gangDamage = 0;          ///< health the players took from the gang
        uint32_t gangDamageTaken = 0;     ///< health the gang took from players
        uint32_t gangKills = 0;           ///< gang members slain
        uint32_t gangFires = 0;           ///< [foe-7] fire pots that laid burning pitch
        uint32_t gangPitch = 0;           ///< its voxels
        uint32_t gangCraters = 0;         ///< kegs whose carve the cast queue took
        uint32_t foeThrowMessages = 0, foeThrowBytes = 0;
        uint64_t goblinMessages = 0, goblinBytes = 0;   ///< GoblinStates sent
        // [world-4] parties (open-world.md "Parties").
        uint32_t partyInvites = 0;        ///< PartyInvite messages taken (sent on or refused)
        uint32_t partyJoins = 0;          ///< accepted invites
        uint32_t partyDamageBlocked = 0;  ///< damage events between members of one party that took no health (friendly_fire 0)
        uint32_t friendlyHits = 0;        ///< damage events that took friendly fire's share, more than 0 (a team mate or a party member)
        uint32_t rostersSent = 0;         ///< Roster broadcasts (at most one per tick: StepFight sends a changed roster)
        /// [castle-7] Siege compass marks made, by sim::SiegeMarkKind (a refresh of a live mark is not a new one).
        std::array<uint32_t, 8> siegeMarks{};
        uint32_t lightsPutOut = 0;        ///< [castle-5] fragile lights an operation put out
        uint32_t bellRings = 0;           ///< [castle-5] the bell rung by a defender
        uint32_t cauldronPours = 0;       ///< [castle-5] cauldrons tipped full (each a Pitchfall of no player)
        // [mag-2] Spells (docs/design/magic.md; the `Magic: server:` and `Zones:` lines).
        uint32_t spellCasts = 0;          ///< spells run (CastSpell passed)
        uint32_t spellsRefused = 0;       ///< Spell edges refused at capture or at the run (every CastRejection)
        uint32_t refusedMovesCharged = 0; ///< Dash and Meteor Leap runs refused after their move started: charged their mana anyway
        uint32_t spellOps = 0;            ///< terrain operations of spells: at the cast, and scheduled ones (bands, blows, expiries, site checks)
        uint64_t spellBytes = 0;          ///< event bytes of spells: their CastFx, operations, object events and zone events
        uint32_t spreadOps = 0;           ///< [spread-S2] fire's terrain operations (steps, landings, site checks)
        uint64_t spreadBytes = 0;         ///< [spread-S2] their event bytes (never on the cast queue's credit)
        uint32_t zonesEmitted = 0;        ///< ZoneStart events
        uint32_t zonesCancelled = 0;      ///< ZoneCancel events
        uint32_t runeBursts = 0;          ///< Rune Trap runes burst under an enemy

        uint32_t gestures = 0, gesturesDropped = 0; ///< [mag-8] SpellGesture messages kept / dropped (too old, too early, too many)

        // Replicated objects (stage 6).
        uint32_t objectSpawns = 0;        ///< EntitySpawn of objects with a NetId (template objects, crates, object pieces)
        uint32_t detachBodies = 0;        ///< Detach operations with a NetId (terrain pieces that are server bodies)
        uint32_t fragmentSpawns = 0;      ///< EntitySpawn with netId 0 (object fragments: client rubble)
        uint32_t objectModels = 0;        ///< ObjectModel events (a damaged object survived)
        uint32_t rests = 0;               ///< EntityRest events
        uint32_t wakes = 0;               ///< EntityWake events
        std::array<uint32_t, 4> despawns{};   ///< EntityDespawn by scene::DespawnReason (index 1..3)
        /// Damaged replicated objects let go as client rubble (ToRubble) because the entity byte budget
        /// was spent (no ObjectModel sent).
        uint32_t modelsToRubble = 0;
        uint32_t crates = 0;              ///< crates from players and SpawnCrate
        // [mech-1] Mechanisms and holding (the `Mechanisms: server:` and `Hold: server:` lines).
        uint32_t mechanisms = 0;          ///< mechanisms built at the start
        uint32_t uses = 0, usesRefused = 0;   ///< Use edges at a mechanism or nothing; those answered other than None
        uint32_t useLeadMin = 0, useLeadMax = 0;
        uint32_t mechanismMoves = 0;      ///< MechanismMove events
        uint32_t ropes = 0;               ///< [mech-2] ropes built at the start
        uint32_t ropeCuts = 0;            ///< [mech-2] RopeCut events
        uint32_t tethersMade = 0;         ///< [mech-5] rope tool: tethers attached
        uint32_t tethersTied = 0;         ///< [mech-5] ... tied to the terrain (a load rope each)
        uint32_t tethersEnded = 0;        ///< [mech-5] ... let go, or gone (holder or body gone, stretched too far)
        uint32_t ropeToolMisses = 0;      ///< [mech-5] rope edges with no body in the look
        uint32_t crushes = 0;             ///< [mech-5] players crushed (a landing gate or a falling load)
        uint32_t mechanismCrushed = 0;    ///< bodies a closing mechanism crushed
        uint32_t mechanismModelsOverBudget = 0;   ///< mechanism models sent while the entity budget was spent
        uint32_t mechanismHitsSkipped = 0;        ///< casts at a mechanism dropped at the entity budget's floor
        uint32_t pickups = 0, drops = 0, throws = 0, holdsRefused = 0, echoEdges = 0;
        std::array<uint32_t, 7> releases{};   ///< EntityRelease by sim::HoldEnd (index 1..6)
        uint32_t cratesRefused = 0;       ///< crate edges in the cooldown or at the awake cap, or a crate that would leave the play bounds
        uint64_t bodySamples = 0;         ///< bodies sent in snapshots
        uint64_t bodiesLeftOut = 0;       ///< awake bodies a snapshot had no room for (summed over snapshots)
        uint32_t maxSnapshotBodies = 0;
        uint32_t maxAwakeBodies = 0;      ///< most replicated objects awake at the end of a tick
        size_t maxSnapshotBytes = 0;

        // Stage 8: join and leave ticks (wall clock, logged only) and the colliders behind them.
        uint32_t spawnColliders = 0;      ///< colliders of the spawn built at Start (a permanent collider focus)
        double spawnColliderSeconds = 0.0;
        uint64_t flushBoxCooks = 0;       ///< colliders cooked on the tick's thread by the player steps' FlushBox
        uint32_t helloTicks = 0, firstWindowTicks = 0, leaveTicks = 0;   ///< ticks that took a Hello / a peer's first WindowUpdate / a leave
        double maxHelloTickSeconds = 0.0, maxFirstWindowTickSeconds = 0.0, maxLeaveTickSeconds = 0.0;
        uint32_t maxHelloTickCooks = 0;   ///< the most colliders FlushBox cooked in a tick that took a Hello
        /// Snapshot sizes in 64 B buckets (the last: 4 KiB and more) and cast cost in ms per 10 000 work
        /// units in 0.1 ms buckets (the last: 10 ms and more).
        std::array<uint32_t, 65> snapshotHistogram{};
        std::array<uint32_t, 101> castCostHistogram{};
        /// Event bytes by kind (index = MessageType value of the event: 1-6 WorldOpKind, 32-36 entity events).
        std::array<uint64_t, 48> eventBytesByKind{};
        std::array<uint32_t, 48> eventsByKind{};
        std::array<uint32_t, 48> maxEventBytesByKind{};
        size_t maxBulkInFlight = 0;       ///< the most bulk bytes in flight to one peer at a tick's end

        /// @brief The value under which `fraction` of a histogram's samples lie (upper bucket bound
        /// in bucket units: multiply by the bucket width).
        template <size_t N>
        static uint32_t HistogramPercentile(const std::array<uint32_t, N>& h, double fraction) {
            uint64_t total = 0;
            for (uint32_t v : h) total += v;
            if (total == 0) return 0;
            const double want = fraction * static_cast<double>(total);
            double seen = 0.0;
            for (size_t i = 0; i < N; ++i) {
                seen += static_cast<double>(h[i]);
                if (seen >= want && h[i] > 0) return static_cast<uint32_t>(i + 1);
            }
            return static_cast<uint32_t>(N);
        }
    };

    /**
     * @brief The session server (docs/design/networking.md stages 3-7a): one sim::Simulation with a
     * fixed window (play bounds + 3 chunks, the region's height range), the template's operations
     * as opSeq 1..k, an event stream with a byte budget, a cast queue with a work budget, joiners
     * synced by chunk data (stage 7a: the modified map, WindowUpdate / WindowAck, ChunkData and the
     * entity baseline on paced bulk, encoded at dequeue), and one player per joined client moved by
     * its inputs. GPU-free.
     * @details Tick order (one call of Tick): receive (inputs into each player's queue; a cast
     * edge in a late input is judged and captured at the input's tick) -> streaming (colliders
     * around the players) -> sim::StepPlayer per player in slot order (its input for this tick, or
     * the last movement repeated; a cast edge the cooldown accepts is captured as {eye, look,
     * input tick, loadout} and queued) -> queued casts within the work and event budgets (a
     * player's ray is cast into the world when its cast runs) -> body guard,
     * physics, pose sync -> lifetimes -> each joined client's batches, then its bulk while its bytes
     * in flight are under its bulk window -> a snapshot per client on even ticks. Operations and casts given between ticks (ApplyOp, QueueCast) are applied / queued at
     * once and go out with the next tick. Once Failed, the session is over: peers are
     * disconnected, Tick only turns new peers away, ApplyOp and QueueCast refuse.
     */
    struct ZoneCopies {
        uint32_t chunks = 0, copies = 0, differ = 0;
    };

    /// @brief [pz-2] One puzzle site of a server: a template's name, the site's key and the world voxel of its floor's middle.
    struct PuzzleSiteDesc {
        std::string name;
        uint32_t key = 0;
        glm::ivec3 origin{0};
    };

    class Server {
    public:
        Server(ServerSettings settings, ITransport& transport);
        ~Server();
        Server(const Server&) = delete;
        Server& operator=(const Server&) = delete;

        /// @brief Builds the world, loads the whole window, applies the template (operations 1..k,
        /// lights as EntitySpawn, objects as server bodies) and the probe hashes. false on an
        /// invalid region or a failed simulation (logged).
        bool Start();
        /// @brief One tick.
        void Tick();
        /// @brief Wall-clock driving: adds `seconds` and runs due ticks, at most `maxTicks` per call (a
        /// hitch is caught up over later calls), then keeps at most `maxBacklogTicks` ticks of time not
        /// run yet: the rest is dropped (the default drops none). Returns the ticks run. A caller that
        /// calls it once per rendered frame (practice) passes a bound: else, below 30 fps, the server
        /// falls behind real time and later runs fast until it has paid the backlog (review of [wp-7]).
        uint32_t Advance(double seconds, uint32_t maxTicks = 2, uint32_t maxBacklogTicks = 0xffffffffu);

        /// @brief A server-side operation (template, script, admin): applied now, sent with the next
        /// tick; its opSeq. 0 when the session has failed, or fails because the server's own world
        /// could not apply it in full (it is then never sent).
        uint32_t ApplyOp(const sim::WorldOp& op);
        /// @brief Queues a cast for the next tick's cast phase. false (counted) when it does not
        /// fit the region (sim::CastFitsRegion: centre in the play bounds, carve inside the rows,
        /// radius at most sim::kMaxCastRadiusQ) or the session has failed.
        bool QueueCast(const voxel::SphereQ& sphere, uint16_t power);
        bool QueueCast(const sim::BlastDesc& desc);
        size_t QueuedCasts() const;

        /// @brief Admin / drill (stage 6): drops the playground's crate with its model origin at
        /// `origin` (world metres) as a replicated body. Its NetId, or 0 when it would leave the play
        /// bounds or the window's rows, or the session has failed.
        uint32_t SpawnCrate(const glm::dvec3& origin);
        /// @brief Admin / tests (stage 6): any voxel object (world palette) with its model origin at
        /// `origin`, a replicated placed object (Dynamic). Its NetId, or 0 as SpawnCrate.
        uint32_t SpawnObject(std::shared_ptr<voxel::VoxelModel> model, const glm::dvec3& origin);
        /// @brief Admin / drill: destroys every replicated object whose body overlaps the box (world
        /// metres; EntityDespawn{Destroyed}); how many.
        uint32_t ClearBodies(const glm::dvec3& min, const glm::dvec3& max);
        /// @brief The replicated objects now (the entity check: CompareEntities with a client's): the spawn's sim zone's,
        /// or those of the sim zone that holds the player of `slot` ([world-2b]).
        std::vector<EntityInfo> Entities() const;
        std::vector<EntityInfo> Entities(uint8_t slot) const;
        /// @brief [world-2b] The sim zones now, the id of the one that holds the player of `slot` (0: no such player), and
        /// that zone's simulation (the spawn's without such a player).
        /// [castle-8] ZoneCount does not count the castle event zone (EventZoneId).
        size_t ZoneCount() const;
        uint32_t ZoneMoves() const;       ///< [world-2b] players moved between sim zones so far
        /// @brief [world-2b] Every chunk of the modified map compared over the sim zones that hold it and the edit store:
        /// chunks, copies compared, chunks whose copies differ (0 always).
        ZoneCopies CompareZoneCopies() const;
        /// @brief [world-2b2] The hash of `box` as a sim zone that loads it now would have it (the edit store's chunks, the
        /// generator's for the rest): what an edit left behind by every zone comes back as.
        voxel::WorldHashResult StoredHash(const SyncBox& box) const;
        uint32_t ZoneOfSlot(uint8_t slot) const;
        sim::Simulation& SimulationOf(uint8_t slot);
        /// @brief Replicated objects awake now (not rested since they last moved).
        size_t AwakeBodies() const;

        /// @brief Players in the session (one per joined client), and the state of the one in `slot`.
        size_t PlayerCount() const;
        std::optional<sim::PlayerState> GetPlayer(uint8_t slot) const;
        /// @brief Admin: puts the player of `slot` at `feet`, standing still (the owner is corrected by
        /// the next snapshot). false without such a player or for a non-finite position.
        bool TeleportPlayer(uint8_t slot, const glm::vec3& feet);
        /// @brief [wp-7] The fight (docs/design/fight.md): the round, one player's fight state, and whether the
        /// round's Ended phase ran out (with `end_session` every peer was then disconnected).
        const sim::Round& RoundState() const;
        const sim::FighterState& Fighter(uint8_t slot) const;
        bool SessionOver() const;
        /// @brief The `Fight: kills K, deaths D, ...` line (fight.md "Rules"; G22 reads it).
        std::string FightLine() const;
        /// @brief [chr-3] `Goblins: N living of M, kills K, ...` (characters.md "Goblins"); empty without goblins.
        std::string GoblinLine() const;
        /// @brief [chr-3] The server's goblins (tests).
        const sim::GoblinSet& Goblins() const;
        /// @brief [chr-3] Tests: goblins at `homes` round `middle` in place of a land region's dungeon (any region).
        void PlaceGoblins(std::span<const voxel::GoblinHome> homes, const glm::vec3& middle);
        /// @brief [foe-3] `Gang: N members, L living, ...` (enemies.md "[foe-3] and [foe-4]: the roving gang of smugglers"); empty without a gang.
        std::string GangLine() const;
        std::string BossLine() const;
        /// @brief [foe-3] The server's gang and its state (tests).
        const sim::GoblinSet& Gang() const;
        const sim::GangState& GangState() const;
        /// @brief [foe-3] Tests: the gang's camp at `camp` (on known ground) in place of the session key `gang`.
        void PlaceGang(const glm::vec3& camp);
        /// @brief The dragon's fight (summit-tower.md "The fight"): its state, its arena, and for tests another arena and other
        /// numbers in place of the session key `boss`.
        const sim::Boss& Dragon() const;
        /// @brief `slot` died in the dragon's fight: its next life begins in the gallery.
        bool WakesInTheGallery(uint8_t slot) const;
        const sim::BossArena& DragonArena() const;
        void PlaceDragon(const sim::BossArena& arena, const sim::BossRules& rules = {});
        /// @brief [foe-5] Tests: `slot` deals `amount` to the goblin or smuggler with the id `foe`.
        void StrikeFoe(uint8_t slot, uint16_t foe, int16_t amount);
        /// @brief [foe-4] The gang's way round its trail (`gangs = 1`).
        const sim::GangRover& GangRover() const;
        /// @brief [foe-7] Where the gang is now: its place on the trail, or its camp. None without a gang.
        std::optional<glm::vec3> GangAt() const;
        /// @brief [foe-4] Tests: the gang roves `route` from the first stop's rest at tick 0, in place of the land map's trail.
        void PlaceGangRoute(const voxel::SmugglerRoute& route, const sim::GangRouteRules& rules = {});
        /// @brief Building doors (mechanisms.md "Building doors"). Tests: these doors in place of a land world's plan (any
        /// region); every sim zone builds them near its players from the next step on.
        void SetBuildingDoors(std::vector<sim::BuildingDoor> doors);
        /// @brief `Doors: P planned, built B, taken away D, broken L (R restored), live N in Z zones, ...`; empty without a plan.
        std::string DoorLine() const;
        /// @brief [trap-1] "Trap: ..." (traps.md "Cost on the UHD 620"), empty without a door plan.
        std::string TrapLine() const;
        /// @brief [pz-2] The puzzle sites of this server (puzzles.md "Where state lives"), in place of those it had: each sim
        /// zone builds the ones near its players. Tests and `vortex_server --bot-puzzle`. The puzzles of the land's structures
        /// stay ([pz-5]): a key from sim::kShrinePuzzleKey on is theirs.
        void SetPuzzles(std::span<const PuzzleSiteDesc> sites);
        /// @brief Why SetPuzzles would refuse `site` beside the sites it has now; empty: it takes it.
        std::string PuzzlePlaceProblem(const PuzzleSiteDesc& site) const;
        /// @brief The puzzle sites it has now: the land's, then SetPuzzles'.
        std::span<const sim::PuzzlePlacement> Puzzles() const;
        /// @brief A sim zone holds the devices of site `key` now.
        bool PuzzleBuilt(uint32_t key) const;
        /// @brief The sim zone of the player in `slot` holds the devices of site `key` now.
        bool PuzzleHeldFor(uint8_t slot, uint32_t key) const;
        /// @brief Every seal of site `key` is open.
        bool PuzzleSolved(uint32_t key) const;
        /// @brief "Puzzle: server: ..." (docs/verify.md), empty without sites.
        std::string PuzzleLine() const;
        /// @brief The puzzle devices the sim zone of the player in `slot` holds now (0 without such a player).
        size_t PuzzleDevicesLive(uint8_t slot) const;
        /// @brief [pz-3] The quests this server gives (a land world with sim zones: sim::MakeQuestPlan, then one per puzzle site).
        const sim::QuestPlan& Quests() const;
        /// @brief [pz-3] Tests: this chain in place of the map's.
        void SetQuests(sim::QuestPlan plan);
        /// @brief [pz-3] The progress of the player in `slot`.
        std::vector<sim::QuestState> QuestsOf(uint8_t slot) const;
        /// @brief [pz-3] "Quest: server: ..." (docs/verify.md), empty without quests.
        std::string QuestLine() const;
        /// @brief The building doors the sim zone of the player in `slot` holds now (0 without such a player).
        size_t BuildingDoorsLive(uint8_t slot) const;
        /// @brief [mag-2] The `Magic: server: casts N, refused R, ops O, bytes B, scheduled S, sites C` and the `Zones:
        /// emitted Z, late 0, cancelled C` lines (the server's zones are never late).
        std::string MagicLine() const;
        /// [spread-S2] The `Spread:` line of each sim zone's fire (sim::FormatSpreadLine; one line per zone), then
        /// `Spread: server: ops N, bytes B`.
        std::string SpreadLine() const;
        std::string ZonesLine() const;
        /// @brief [mag-2] The caster state (form cooldowns, elements) of the player in `slot`.
        sim::CasterState Caster(uint8_t slot) const;

        uint32_t TickNumber() const;      ///< The tick that runs next.
        uint32_t LastOpSeq() const;       ///< 0 before the first event.
        size_t ClientCount() const;       ///< Joined clients.
        /// @brief Called when a joined client leaves (its slot), before anything of its player is
        /// removed: the server's opSeq is still the last one that client could have applied (its
        /// crates' despawns follow; tools/session-check.sh compares hashes at that opSeq).
        void SetOnClientLeft(std::function<void(uint8_t slot)> callback);
        bool Failed() const;              ///< A store slot failed, an operation was incomplete or the island search met an unloaded chunk: the session has ended.

        sim::Simulation& Simulation();
        const sim::RegionDesc& Region() const;
        const sim::RegionTemplate& Template() const;
        const std::vector<ProbeHash>& Probes() const;
        uint64_t BuildHashValue() const;
        voxel::WorldHashResult Hash() const;
        /// [world-2a] The hash of `box` (chunks; all of it in the window, or the result is not Complete()).
        voxel::WorldHashResult HashOver(const SyncBox& box) const;
        /// [world-2a] The `World:` line of a moving server window (open-world.md "The world mode"); empty otherwise.
        std::string WorldLine() const;
        /// @brief [castle-8] With `castle_event`: the event zone (0: not loaded), the resets in place so far and the
        /// `Castle: world ...` line (empty without the event).
        uint32_t EventZoneId() const;
        uint32_t CastleResets() const;
        /// @brief [castle-8] Admin and tests: the reset in place now (castle-siege.md "Time limits and the reset"). False
        /// without a built event zone.
        bool ResetCastleNow();
        /// @brief [castle-8] Tests: start the reset in place at this tick as the end of a round does; the server's ticks
        /// continue it (castle-siege.md "Time limits and the reset"). False without a built event zone or while one runs.
        bool StartCastleReset();
        /// @brief [castle-8] The reset in place runs (between its moves and the castle's opening).
        bool CastleResetRunning() const;
        std::string CastleWorldLine() const;
        /// [world-5] Idle regeneration (open-world.md "Idle regeneration"): the `Regen:` line (empty when it is off) and
        /// the cells reset so far.
        std::string RegenLine() const;
        uint32_t RegenCellsReset() const;
        /// @brief WorldHash over a box of chunks (a window-sized client's sync box).
        voxel::WorldHashResult Hash(const SyncBox& box) const;
        /// @brief Chunks the modified map holds (every chunk an event changed, never cleared).
        size_t ModifiedChunks() const;
        /// @brief The modified map holds `chunk` (an event changed it): not pristine.
        bool IsModified(const glm::ivec3& chunk) const;
        /// @brief The chunks the last operations changed, oldest first, as `(opSeq, chunk)` (at most 64;
        /// what a HashCheck's "recent" entries come from, stage 7b).
        std::vector<std::pair<uint32_t, glm::ivec3>> RecentChanged() const;
        /// @brief How many times each chunk coordinate came in a ChunkRequest (any peer, as received;
        /// tests: no chunk is requested twice). Empty unless ServerSettings::countChunkRequests.
        std::vector<std::pair<glm::ivec3, uint32_t>> ChunkRequestCounts() const;
        /// @brief The server tick at which the HashCheck planner of the peer in `slot` last picked
        /// `chunk` (tests); false: never picked, or it left that peer's box since.
        bool LastHashChecked(uint8_t slot, const glm::ivec3& chunk, uint32_t& tick) const;
        /// @brief The sync box of the joined client in `slot`: its last WindowUpdate's window inside
        /// the server's (what its Client::Hash covers); empty when there is no such client or it sent
        /// no window yet. Valid inside the SetOnClientLeft callback.
        SyncBox ClientSyncBox(uint8_t slot) const;
        /// @brief The join point of the joined client in `slot`: its Welcome's joinOpSeq and tick (the
        /// client's Client::JoinOpSeq / JoinTick). A slot is reused after a leave; (slot, join tick)
        /// names one client of a session (recheck of stage 8: the scripts match leave lines by it).
        /// false when there is no such client. Valid inside the SetOnClientLeft callback.
        bool ClientJoinPoint(uint8_t slot, uint32_t& opSeq, uint32_t& tick) const;
        /// @brief Server terrain mode's cost for the joined client in `slot` (terrainMode false when it
        /// never asked for it, or there is no such client).
        TerrainPeerCost TerrainCost(uint8_t slot) const;
        /// @brief Changes ServerSettings::maxBulkBytesPerSecond from the next tick on (0 = no cap; an
        /// admin's knob, and tests that hold a chunk's data back).
        void SetMaxBulkBytesPerSecond(double bytesPerSecond);
        const ServerStats& Stats() const;
        const std::deque<CastRecord>& Casts() const;   ///< The most recent ServerSettings::castRecordLimit.
        /// @brief Events made but not yet handed to every joined peer, encoded (stage 7a: no join log).
        size_t BacklogBytes() const;
        /// @brief Joined clients whose join data (chunks, baseline) is not all acknowledged yet (stage 8:
        /// the timeline's "during joins").
        size_t JoiningClients() const;
        /// @brief Chunk hashes computed by Hash so far (the rest came from the per-revision cache; tests).
        uint64_t ChunkHashesComputed() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_Impl;
    };
}
