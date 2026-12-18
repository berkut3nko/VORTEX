module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

module vortex.net:server_impl;

import vortex.core;
import vortex.fx;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;
import :transport;
import :wire;
import :messages;
import :session;
import :sync;
import :entities;
import :server;
import :server_parts;

// The server's state and the declarations of its member functions (an internal partition: nothing outside
// vortex.net sees it). docs/design/rules.md "File map" lists which unit defines which function. [wp-6]
namespace vortex::net {

    namespace detail {
        /// Server::Impl::tickEvents (stage 8): ticks that did join or leave work, timed apart.
        inline constexpr uint8_t kTickHello = 1, kTickFirstWindow = 2, kTickLeave = 4;

        /// [world-2b] Who gets an event (open-world.md "Zones"): every joined client, the clients of the sim zone that
        /// made it (its players' slots when it was made), or the clients whose window meets the chunks it changed (a
        /// terrain operation; judged when it is sent). The others get a SkipEvent for it.
        struct Audience {
            enum class Kind : uint8_t { All, Slots, Window } kind = Kind::All;
            std::bitset<256> slots;       ///< Slots: who gets it; Window: who gets `bytes` (the others `otherBytes`)
            glm::ivec3 min{0}, max{0};    ///< Window: the changed chunks' box [min, max)
        };

        struct LoggedEvent {
            uint32_t tick = 0;
            uint64_t maskVoxels = 0;      ///< Detach / ClearMask: what a client decodes (a batch holds at most kMaxMaskVoxels)
            std::vector<uint8_t> bytes;
            Audience audience;
            /// [world-2b] What a client outside the audience's slots gets of a Window event: a Detach without its NetId
            /// (that body is another sim zone's). Empty: the same bytes.
            std::vector<uint8_t> otherBytes;
        };

        /// Ticks of player states the server keeps: a late input older than this (it would also be
        /// older than the input queue, 16 ticks) captures its cast from the current state.
        inline constexpr uint32_t kStateHistory = 32;
        /// [mag-8] A SpellGesture waits this many ticks at most for its Spell edge (a late input is judged up to
        /// kStateHistory ticks back); at most this many wait per player.
        inline constexpr uint32_t kGestureKeepTicks = 64;
        inline constexpr uint32_t kCauldronRefillTicks = 1200;   ///< [castle-5] a cauldron pours again 20 s after a pour
        inline constexpr size_t kMaxKeptGestures = 8;

        /// A joined client's player (docs/design/networking.md "Player movement", "Time and ticks").
        struct Player {
            physics::CharacterId character;
            sim::PlayerState state;
            std::map<uint32_t, sim::PlayerInput> queue;   ///< inputs for ticks not simulated yet
            sim::PlayerInput last;          ///< the last real input: its movement is repeated while inputs are missing
            bool anyInput = false;
            uint32_t lastRealTick = 0;      ///< tick of `last` (a duplicate or older input is ignored)
            uint32_t ackTick = 0;           ///< newest input tick the server has (queued, used or late)
            /// The margin and the input it is about: the newest input of the packet with the newest
            /// last input so far, dropped ones included (Snapshot::marginTick). A reordered or
            /// duplicated older packet changes neither.
            uint32_t marginTick = 0;
            int16_t margin = kNoInputMargin;
            bool lateJump = false;          ///< a jump edge from a late input, made on the next step
            /// The state after each of the last kStateHistory ticks: a late input's cast is captured
            /// from the state of its own tick (networking.md "Time and ticks", stage 5). An entry
            /// never written has the tick kNoTick (review of stage 5: value-initialised entries said
            /// "tick 0, at the origin, cooldown 0").
            static constexpr uint32_t kNoTick = 0xFFFFFFFFu;
            std::array<std::pair<uint32_t, sim::PlayerState>, kStateHistory> history = [] {
                std::array<std::pair<uint32_t, sim::PlayerState>, kStateHistory> h{};
                for (auto& e : h) e.first = kNoTick;
                return h;
            }();
            /// The first tick this player was stepped: an input for an earlier tick no client makes.
            uint32_t joinTick = 0;
            /// The owner block of its snapshots: the newest cast edge's input tick and its fate.
            uint32_t lastCastTick = 0;
            CastRejection castRejected = CastRejection::None;
            /// Its crates (stage 6): the newest crate's tick and the NetIds of those alive, oldest first.
            bool anyCrate = false;
            uint32_t lastCrateTick = 0;
            std::deque<uint32_t> crates;
            /// [mech-1] The owner block's use result: the newest Use edge's input tick and its fate.
            uint32_t lastUseTick = 0;
            sim::UseResult useResult = sim::UseResult::None;
            /// [mag-2] The element of its last Spell edge (the remote record's colour of the hands).
            uint8_t spellElement = static_cast<uint8_t>(sim::Element::Metal);
            /// [pz-3] Its name (empty: its progress ends with the connection) and its quests.
            std::string name;
            sim::QuestBook quests;
            /// [foe-5] It hurt a member of the gang since the gang formed; the leader's bounty waits for its next quest step.
            bool struckGang = false;
            bool bounty = false;
            /// [mag-8] SpellGesture messages by their input tick, until their Spell edge is captured (old ones are dropped).
            std::map<uint32_t, sim::SpellGesture> gestures;
            /// [mech-1] Holding (mechanisms.md "One use key: E"): the held body (its scene::Held component is the
            /// truth), the busy rule's last change, the echo window after an auto-drop (0: none) and the
            /// replicated body it stood on last.
            scene::Entity held = scene::kNoEntity;
            uint32_t holdChangeTick = 0;
            bool anyHoldChange = false;
            uint32_t autoReleaseTick = 0;
            uint32_t autoReleaseEcho = 0;
            scene::Entity groundEntity = scene::kNoEntity;
            uint32_t groundTick = 0;
            /// An edge of an input made before its client saw the auto-drop: consumed, never acted on.
            bool InEcho(uint32_t inputTick) const { return autoReleaseEcho != 0 && inputTick <= autoReleaseTick + autoReleaseEcho; }

            /// The state after `tick`, if it is still kept.
            const sim::PlayerState* StateAt(uint32_t tick) const {
                const auto& h = history[tick % kStateHistory];
                return tick != kNoTick && h.first == tick ? &h.second : nullptr;
            }
            sim::PlayerState* StateAt(uint32_t tick) {
                auto& h = history[tick % kStateHistory];
                return tick != kNoTick && h.first == tick ? &h.second : nullptr;
            }
            void Store(uint32_t tick) { history[tick % kStateHistory] = {tick, state}; }
        };

        /// One bulk message waiting for a peer (stage 7a), encoded when it is dequeued.
        struct BulkItem {
            enum class Kind : uint8_t { Chunk, Entity } kind = Kind::Chunk;
            glm::ivec3 chunk{0};
            uint32_t netId = 0;
            bool repair = false;          ///< the answer to a ChunkRequest with reason Repair (stage 7b)
        };

        /// What a join cost (the `Join:` log line; stage 7a).
        struct JoinRecord {
            uint32_t joinTick = 0;
            uint32_t joinOpSeq = 0;       ///< the Welcome's (recheck of stage 8: Server::ClientJoinPoint)
            uint32_t windowChunks = 0, modifiedChunks = 0;
            uint32_t chunkData = 0;
            uint64_t chunkBytes = 0;
            uint32_t baseline = 0;
            uint64_t baselineBytes = 0;
            uint32_t requests = 0;
            size_t minWindow = 0, maxWindow = 0;
            double peakRate = 0.0;        ///< bulk bytes per second, the largest one-second sum
            double encodeSeconds = 0.0;   ///< wall clock of its bulk encodes and hand-overs (logged only)
            uint64_t secondBytes = 0;
            uint32_t secondStart = 0;
            bool logged = false;
            /// Stage 8: the join data is all acknowledged (queue empty and no bulk byte in flight):
            /// the end of the join for Server::JoiningClients (latched).
            bool done = false;
        };

        struct Peer {
            PeerId id = 0;                ///< its key in Impl::peers (set at Connected)
            /// [world-2b] The sim zone that holds its player, the one it moves to once that one holds it (0: none) and the
            /// tick the move was planned.
            uint32_t zoneId = 0, targetZone = 0, moveAsked = 0;
            bool leashHeld = false;        // the leash would hold it now: the plan links it to no one (net::ZoneMember::held)
            uint32_t leashPlanAfter = 0;   // the tick from which the leash may ask for a plan again
            uint32_t leashWallTick = 0;    // the last tick the leash held it as a wall (a refused zone): the owner block says so
            bool joined = false;
            bool closing = false;         ///< refused: disconnect once the refusal is delivered
            bool goblinsSent = false;     ///< [chr-3] its last GoblinStates held goblins
            bool bossSent = false;        ///< it has the boss's view (its health too, unless it was far off when that changed)
            bool bossHeard = false;       ///< it had the view once since it joined
            uint8_t slot = 0;
            uint32_t sentUpTo = 0;        ///< last opSeq handed to the transport for it
            uint32_t connectTick = 0;     ///< Hello timeout
            uint32_t closingTick = 0;     ///< refusal grace period
            std::unique_ptr<Player> player;   ///< from the Welcome on
            /// Snapshot priority of each awake body for this client (stage 6): grows by one every
            /// snapshot that left it out, back to 0 when it was sent.
            std::unordered_map<uint32_t, float> priority;

            // Chunk sync (stage 7a).
            bool hasWindow = false;
            uint32_t windowSeq = 0;       ///< the last WindowUpdate taken
            SyncBox window;
            std::deque<BulkItem> front;   ///< request answers, first in first out
            std::vector<glm::ivec3> chunks;   ///< queued chunks, farthest first (the nearest is at the back)
            std::unordered_set<glm::ivec3, ChunkCoordHash> queued;   ///< in `chunks`, in `front` or in `deferred`
            /// [world-2b2] Chunks whose ChunkData waits for its sim zone to load the cell (a quick move): queued again once
            /// loaded, never dropped while in the window.
            std::vector<glm::ivec3> deferred;
            /// [castle-8] Chunks the castle's reset sends again: no HashCheck picks them until their ChunkData is delivered
            /// (sent, and no bulk byte in flight), so the client never compares its old copy with the new one.
            std::unordered_set<glm::ivec3, ChunkCoordHash> resetHold;
            glm::ivec3 sortedFor{0};      ///< the player's chunk when `chunks` was sorted
            /// The entries at the back of `chunks` that are the nearest, sorted (review of stage 7b: only
            /// they are kept in order, the rest is selected again when they run out). 0: select now.
            size_t sortedTail = 0;
            std::deque<uint32_t> baseline;    ///< NetIds of the join's baseline, nearest first
            bool baselineOpen = false;    ///< BaselineEnd not sent yet
            uint32_t baselineSent = 0;
            uint32_t nearLeft = 0;        ///< baseline NetIds within baselineNearMetres not dequeued yet
            bool nearSent = false;        ///< BaselineNear sent
            std::unordered_set<uint32_t> modelsQueued;   ///< NetIds of ModelRequest answers in `front`
            std::unique_ptr<BulkPacer> pacer;
            std::vector<uint8_t> heldBulk;    ///< encoded, waiting for room in the window
            size_t eventBytesSince = 0;   ///< reliable non-bulk bytes sent to it since its last PumpBulk (the pacer's drain)
            double bulkCredit = 0.0;      ///< maxBulkBytesPerSecond
            JoinRecord join;
            // The checks (stage 7b).
            HashCheckPlanner planner;     ///< which chunks its HashChecks pick (when each was last checked)
            bool listOwed = false;        ///< an EntityListRequest came: the list goes with the next Flush
            // Server terrain mode (stage 7b M-b): sticky once a WindowUpdate carried kTerrainMode.
            bool terrainMode = false;
            uint32_t terrainFirstSeq = 0;
            /// Chunks a TerrainAck queued, by the update that queued them (their bytes are counted to
            /// that update when they are sent: the join's and each step's cost).
            std::unordered_map<glm::ivec3, uint32_t, ChunkCoordHash> terrainQueuedBy;
            /// The updates whose chunks are still queued: bytes so far (ack + data sent) and chunks left.
            /// An update leaves the map once nothing it queued is left (sent, or pruned with its chunk):
            /// bounded by the queue, which is bounded by the window (review of stage 7b).
            struct TerrainStep {
                uint64_t bytes = 0;
                uint32_t pending = 0;
            };
            std::unordered_map<uint32_t, TerrainStep> terrainSteps;
            uint32_t terrainStepCount = 0;            ///< finished steps (updates after the first)
            uint64_t terrainStepBytes = 0, terrainMaxStepBytes = 0;
            uint64_t terrainJoinAckBytes = 0, terrainJoinDataBytes = 0;
            uint32_t terrainJoinChunks = 0, terrainJoinUniform = 0;
            uint32_t maxQueued = 0;               ///< the most chunks queued after a window update
            std::array<uint32_t, 3> ackSteps{};   ///< later TerrainAcks by direction: x only, z only, both
            std::array<uint64_t, 3> ackStepBytes{}, maxAckStepBytes{};
            uint32_t lastListTick = 0;            ///< when its last EntityList went
            bool listSent = false;
            bool listDelayed = false;             ///< the owed list was counted in entityListsDelayed
        };

        /// A replicated object's rest state as the clients were told it (EntityRest), and the rest's
        /// tick and pose (a joiner's baseline puts a resting copy exactly there; stage 7a).
        struct BodyTrack {
            bool resting = false;
            uint32_t restTick = 0;
            glm::vec3 restPosition{0.0f};
            glm::quat restRotation{1.0f, 0.0f, 0.0f, 0.0f};
            bool held = false;            ///< [mech-1] held by a player: dragged, awake and sampled, never rested or woken
        };

        /// A cast waiting for the cast phase. A player's cast is a ray (captured at its input tick:
        /// eye and look of that tick), cast into the world when it is dequeued; a server-side cast
        /// (QueueCast) has its sphere already.
        struct QueuedCast {
            voxel::SphereQ sphere;
            uint16_t power = 0;
            uint32_t queuedTick = 0;
            uint8_t player = 0;           ///< CastRecord::player
            bool ray = false;
            sim::ActionRequest request;   ///< the captured action (ray casts; a server cast keeps the defaults)
            scene::Entity body = scene::kNoEntity;   ///< the body the ray resolved on (a mechanism takes a MechanismBlast)
            /// [mag-2] A spell (request.spell; request.eye and dir of its input's tick): sim::CastSpell runs it at dequeue.
            bool spell = false;
            sim::TeamId team = sim::kNoTeam;   ///< the caster's team at capture
            /// [mag-8] The gesture paired with the Spell edge (by its input tick; one that arrives after the capture is
            /// taken when the cast runs).
            bool hasGesture = false;
            sim::SpellGesture gesture;
            /// The ticks the Charge button was held before the Spell edge (sim::PlayerStepResult::charge): the cast runs
            /// at sim::CastPermille of the spell and it (magic.md "Charged casts", "The overcharge").
            uint8_t chargeTicks = 0;
            /// A pulse of a stream (sim::StreamPulseDue; magic.md "The stream"): no gesture, no charge, no gap.
            bool stream = false;
            /// A Dash or a Meteor Leap whose move started at its Spell edge (StepPlayer's spellMove, LateSpell): a later refusal
            /// still costs its mana (RunSpell).
            bool moveStarted = false;
            /// [foe-7] A smuggler's keg: the gang dealt its damage, so it only carves.
            bool foe = false;
        };

        struct HashEntry {
            uint64_t revision = 0;        ///< World::ChunkRevision it was taken at (0: none)
            uint64_t hash = 0;
        };

        /// VolumeHash per NetId with the model it was taken of (a model is never changed in place:
        /// ObjectModel / ReplaceModel put a new one; the weak pointer cannot be fooled by a new model at
        /// a freed one's address). Spares hashing every model at every opSeq (stage 7b: up to 5 ms in
        /// one tick on the arena).
        struct ModelHash {
            std::weak_ptr<const voxel::VoxelModel> model;
            uint64_t hash = 0;
        };

        /// [world-2b] One sim zone (open-world.md "Zones"): a simulation with its own window, physics and scene, its
        /// conjured matter and cast queue, its replicated bodies' rest states and its check values. The server's
        /// functions work on the current one (Server::Impl::zone, set by ZoneScope).
        struct Zone {
            uint32_t id = 0;
            int32_t size = 0;                                    ///< window side in chunks (0: the session's fixed window)
            uint64_t slotEstimate = 0;                           ///< [world-2b2] the store slots it was made for (ZoneBudgetAllows)
            std::unique_ptr<sim::Simulation> simulation;
            sim::CastContext castContext;
            std::deque<QueuedCast> queue;
            /// The on_destroy<NetId> observer's queue (DrainDespawns emits it).
            std::vector<EntityDespawn> despawned;
            std::unordered_map<uint32_t, BodyTrack> tracks;     ///< NetId -> rest state the clients know
            /// Per cell of the window: the chunk hashes by revision (CachedHash), and the chunks operations changed
            /// since (RefreshHashes).
            mutable std::vector<HashEntry> hashCache;
            std::unordered_set<glm::ivec3, ChunkCoordHash> hashStale;
            // The replicated objects' check values and list at `entityValuesAt` (computed once per opSeq).
            bool entityValuesValid = false;
            uint32_t entityValuesAt = 0;
            EntityCheck entityValues;
            std::vector<EntityListEntry> entityList;
            std::unordered_map<uint32_t, ModelHash> modelHashes;
            std::vector<scene::Entity> mechanisms;               ///< the yard's, in creation order
            std::map<uint32_t, scene::Entity> ropes;            ///< [mech-2] NetId -> rope entity (a rope has no body: the lights' way)
            /// [castle-5] The cauldrons among them: each one's pour (the murder hole's top) and the tick it may pour again.
            struct Cauldron {
                glm::vec3 pourFrom{0.0f};
                uint32_t readyTick = 0;
            };
            std::map<scene::Entity, Cauldron> cauldrons;
            scene::Entity bell = scene::kNoEntity;               ///< [castle-5] the bell's rope
            uint32_t bellReadyTick = 0;
            glm::dvec3 focus{0.0};                               ///< where its window centres (ZoneFocus)
            /// [spread-S2] The zone's fire: its index of burning chunks, its step clock and credits (RunSpread).
            sim::SpreadDriver spread;
            sim::DoorSet doors;                                  ///< the building doors it holds near its players (ServerDoors.cpp)
            sim::DeviceSet devices;                              ///< [pz-2] the puzzle sites it holds near its players (ServerPuzzles.cpp)
            sim::TrapSet traps;                                  ///< [trap-1] the blades' strikes on the way near its players

            void OnNetIdDestroyed(entt::registry& registry, entt::entity entity) {
                const scene::NetId& netId = registry.get<scene::NetId>(entity);
                despawned.push_back({netId.value, netId.despawn});
            }
        };

        /// [world-2b2] A sim zone's window follows its focus with this slack (WorldConfig::recenterSlackChunks).
        inline constexpr int32_t kZoneFollowSlackChunks = 1;

        /// [castle-8] Hollowkeep's event on a world server (castle-siege.md "Entry: walk in from the open world";
        /// ServerCastleWorld.cpp). Distances are metres from the dome's centre on x and z.
        /// The event zone loads when a player's feet come this near (300 m before 2026-12-09: the village, 242 m from the dome,
        /// kept its 14 400 slots loaded all session and the zone budget leashed spread players).
        inline constexpr double kEventLoadMetres = 200.0;
        inline constexpr double kEventInMetres = 120.0;        ///< the band's outer edge: a player this near moves into the event zone
        inline constexpr double kEventPlanOutMetres = 108.0;   ///< a member past this gets a world zone loaded for it (it waits)
        inline constexpr double kEventOutMetres = 124.0;       ///< a member past this moves into its world zone
        /// The event zone's fixed window: the band, the move box and the flood margin on each side, with room for the leave.
        inline constexpr int32_t kEventZoneChunks = 80;
        inline constexpr double kVillageInMetres = 120.0;      ///< a player this near the ring's middle moves into the village zone
        inline constexpr double kVillagePlanOutMetres = 110.0; ///< a member past this gets a world zone loaded for it (it waits)
        inline constexpr double kVillageOutMetres = 130.0;     ///< a member past this moves into its world zone
        inline constexpr double kVillageGateMetres = 105.0;    ///< gates farther than this from the ring's middle get no doors
        inline constexpr uint32_t kEventEndTicks = 3600;       ///< the zone ends this long after the last player left 200 m
        /// The reset in place makes at most this many edited chunks of the dome again a tick (about 0.3 ms a chunk on the
        /// Windows PC; castle-siege.md "Time limits and the reset").
        inline constexpr uint32_t kCastleResetChunksPerTick = 4;
        /// ... and looks this many times for chunks an operation edited while it ran before the castle opens.
        inline constexpr uint32_t kCastleResetRescans = 3;
        /// A spell's operations may reach this far past its aim point (e): the dome guard's margin for spells.
        inline constexpr double kSpellGuardMetres = 8.0;

        using parts::CastleWorld;
        using parts::CastleEvent;
        using parts::CastleEventRun;
        using parts::FightState;

        /// The peer table (design/cleanup.md R8): every peer by its id, and the joined ones by slot. The slot index is set at
        /// the join (Server::Impl::IndexJoin, where OnHello sets `joined`) and cleared where a peer leaves `peers`
        /// (ErasePeer, ClearPeers). Slots of joined peers are unique (OnHello takes the lowest free one), so a lookup finds
        /// the one peer a scan of `peers` found.
        struct PeerTable {
            std::map<PeerId, Peer> peers;
            std::array<Peer*, 256> slotPeer{};       ///< the joined peer of each slot (nullptr: none)
            std::vector<uint8_t> joinedSlots;        ///< the joined slots, ascending
        };

        /// The event log (design/cleanup.md R8): events made but not handed to every joined peer yet, and what they changed.
        struct EventLog {
            /// backlog[i] has opSeq backlogFirst + i (stage 7a: no join log; a joiner starts at its join point).
            std::deque<LoggedEvent> backlog;
            uint32_t backlogFirst = 1;
            uint32_t lastOpSeq = 0;
            size_t backlogBytes = 0;
            /// Every chunk an event changed and the last such event (never cleared; sparse: stage 9's on-demand world needs
            /// nothing else). What a joiner or a moving window is sent.
            std::unordered_map<glm::ivec3, uint32_t, ChunkCoordHash> modified;
            /// The checks (stage 7b): the chunks the last operations changed, oldest first (at most 64).
            std::vector<std::pair<uint32_t, glm::ivec3>> recentChanged;
        };

        /// [world-2b] The zone set (open-world.md "Zones"; design/cleanup.md R8): the sim zones (one unless the session sets
        /// zone_window), what they share and the counters that pass between them. Server::Impl::zone, the current zone, is
        /// not part of it: ZoneScope and CastleScope move it, and SwitchZone hands the NetId and magic zone id counters
        /// over.
        struct ZoneSet {
            std::vector<std::unique_ptr<Zone>> zones;
            /// Ended zones' simulations, freed on their own threads (design/cleanup.md P0: freeing a zone's world took
            /// 40-620 ms of the tick). Declared after `zones`: the futures wait for every free before the zones go.
            std::vector<std::future<void>> retiring;
            uint32_t nextZoneId = 1;
            sim::SimulationConfig zoneConfig;                     ///< every sim zone's, its window side apart
            std::shared_ptr<voxel::IWorldGenerator> generator;    ///< shared by every sim zone's world
            std::shared_ptr<voxel::RegionStore> editStore;        ///< zone_window: every sim zone's, written at every change
            uint32_t spawnZoneId = 0;                             ///< the zone a join lands in (it holds the spawn)
            uint32_t spawnTarget = 0;                             ///< the zone the spawn moves to once it holds it (0: none)
            uint32_t netIdCounter = 1;                            ///< the next NetId of every zone
            uint16_t magicZoneCounter = 1;                        ///< the next magic zone id of every zone
            struct ZoneStats {
                uint32_t made = 0, ended = 0, moves = 0, refused = 0, bodiesLeft = 0, bodiesMet = 0, maxMoveWaitTicks = 0;
                uint64_t mirrored = 0, mirrorsFull = 0;
                double maxMoveMs = 0.0;
            } zoneStats;
            uint64_t editStoreBytes = 0;                          ///< the edit store's RLE bytes (every 30 ticks)
            bool editStoreFull = false;                           ///< over settings.editStoreCapBytes: casts are refused
            std::set<std::vector<int32_t>> refusedGroups;         ///< groups whose new zone the budget refused (logged once)
            bool leashPlanWanted = false;                         ///< a player met the leash: StepZones plans at the start of the next tick
            uint32_t leashedTicks = 0;
        };

        /// The client window a peer has before its first WindowUpdate (chunks per side).
        inline constexpr int32_t kDefaultClientWindowChunks = 48;

        /// [world-5] Idle regeneration (open-world.md "Idle regeneration"; ServerRegen.cpp): the cell (chunk columns per
        /// side), the scan period, the margin round a client window that keeps a cell, and the per-tick budget.
        inline constexpr int32_t kRegenCellChunks = 8;
        inline constexpr uint32_t kRegenScanTicks = 60;
        inline constexpr int32_t kRegenMarginChunks = 8;
        inline constexpr uint32_t kRegenMadePerTick = 4;
        inline constexpr uint32_t kRegenForgottenPerTick = 256;
        inline constexpr uint32_t kRegenStartsPerTick = 4;

        /// [world-5] The cells that hold edited chunks, their idle clocks, the queue of due cells and the cell being reset.
        struct IdleRegen {
            struct Cell {
                uint32_t lastActive = 0;
                bool due = false;                                  ///< in `queue` or being reset
                std::unordered_set<glm::ivec3, ChunkCoordHash> chunks;   ///< edited by an operation (may be pristine again since)
            };
            std::map<std::pair<int32_t, int32_t>, Cell> cells;     ///< by cell key (x, z): key order
            std::deque<std::pair<int32_t, int32_t>> queue;
            struct Running {
                bool active = false;
                std::pair<int32_t, int32_t> key{0, 0};
                std::vector<glm::ivec3> chunks;
                size_t next = 0;
                uint32_t startTick = 0, idleTicks = 0, made = 0, forgotten = 0, bodies = 0, ropes = 0, ticks = 0;
                double ms = 0.0;
            } run;
            struct Stats {
                uint32_t cellsReset = 0, held = 0, storeFull = 0;
                uint64_t made = 0, forgotten = 0, bodies = 0, ropes = 0;
                double maxTickMs = 0.0, lastScanMs = 0.0;
            } stats;
        };

        /// A terrain-mode peer's bulk goes nearest its eyes first: this far above the feet.
        inline constexpr double kEyeMetres = 1.6;

        /// Margins further off than this (17 s) are not reported: no clock is, a forged tick is.
        inline constexpr int64_t kMaxReportedMargin = 1024;

        inline uint64_t MaskVoxels(const Event& event) {
            auto volumeVoxels = [](const voxel::VoxelVolume& v) {
                return static_cast<uint64_t>(v.Size().x) * static_cast<uint64_t>(v.Size().y) * static_cast<uint64_t>(v.Size().z);
            };
            if (const EntitySpawn* spawn = std::get_if<EntitySpawn>(&event))
                return spawn->kind == EntityKind::Object ? volumeVoxels(spawn->object.volume) : 0;
            if (const ObjectModel* model = std::get_if<ObjectModel>(&event)) return volumeVoxels(model->volume);
            const sim::WorldOp* op = std::get_if<sim::WorldOp>(&event);
            if (!op || (op->kind != sim::WorldOpKind::Detach && op->kind != sim::WorldOpKind::ClearMask && op->kind != sim::WorldOpKind::MapMask))
                return 0;
            return op->mask.VoxelCount();
        }
    }
    using namespace detail;
    /// [wp-7] The `Fight:` line of a server's stats (fight.md "Rules"; G22 reads it).
    std::string FightLineOf(const ServerStats& st);

    struct Server::Impl {
        Impl(ServerSettings s, ITransport& t);
        ~Impl();

        ServerSettings settings;
        ITransport& transport;
        sim::RegionDesc region;
        /// [world-2b] The sim zones and what they share (design/cleanup.md R8). The first of the parts: every other part
        /// goes before the zones and their simulations.
        ZoneSet zoneSet;
        IdleRegen regen;   ///< [world-5]
        /// The current sim zone (one of zoneSet.zones; ZoneScope and CastleScope move it).
        Zone* zone = nullptr;
        /// A sim zone with a window of `size` chunks (0: zoneConfig's), initialised, its window not placed yet;
        /// nullptr when its physics could not start.
        Zone* MakeZone(int32_t size);

        // --- [world-2b] sim zones (open-world.md "Zones"; ServerZones.cpp) ------------------------------------------------
        bool Zoned() const { return settings.session.zoneWindowChunks != 0; }
        /// Whether `p`'s player is in the current sim zone: its character, ground and held body are handles of that
        /// zone's physics and scene only (always true without zones).
        bool InZone(const Peer& p) const { return !Zoned() || p.zoneId == zone->id; }
        /// Makes `z` the current zone; the NetId and magic zone id counters go with it.
        void SwitchZone(Zone* z);
        struct ZoneScope {
            ZoneScope(Impl& impl, Zone& z) : s(impl), prev(impl.zone) { s.SwitchZone(&z); }
            ~ZoneScope() { s.SwitchZone(prev); }
            ZoneScope(const ZoneScope&) = delete;
            ZoneScope& operator=(const ZoneScope&) = delete;
            Impl& s;
            Zone* prev;
        };
        Zone* ZoneById(uint32_t id) const;
        Zone& SpawnZone() const;
        Zone& ZoneOf(const Peer& p) const;               // the zone of its player (the spawn's without one)
        SyncBox ZoneBox(const Zone& z) const;            // its window as a sync box (the region's for a fixed window)
        Zone& ZoneHolding(const SyncBox& box) const;     // the first zone whose window holds `box`, else the spawn's
        int32_t ClientHalf(const Peer& p) const;         // half its client window
        int32_t ClientWindowCap() const;                 // net::MaxClientWindowChunks of the session (0: none)
        int32_t ClientWindowOf(const Peer& p) const;     // its client window, at most the cap (the default before one)
        int32_t JoinerHalf() const;                      // half the widest window a joiner may take (the cap, else the default)
        Audience ZoneAudience() const;                   // the current zone's players
        glm::dvec3 ZoneFocus(Zone& z) const;
        std::vector<glm::dvec3> ZoneColliderFocus(const Zone& z) const;
        void MirrorChunks(const std::vector<glm::ivec3>& changed);
        bool ZoneBudgetAllows(int32_t size, uint64_t& estimate, uint64_t& used) const;
        /// Its window holds the player's box and the flood margin loaded, and the feet are inside the leash.
        bool ZoneHolds(const Zone& z, const glm::dvec3& feet, int32_t half) const;
        /// The chunks ZoneHolds needs loaded around the feet: the reach and the flood margin, every row of the window.
        static void MoveBox(const voxel::World& w, const glm::dvec3& feet, glm::ivec3& lo, glm::ivec3& hi);
        void StepZones();                                // the plan every 30 ticks; the moves and the ends every 10
        void PlanZonesNow();
        /// After a teleport (an admin's, a respawn): the plan at once, and the move in the same tick when the zone it is
        /// to join already holds it (else MovePending moves it once that zone has loaded).
        void Relocate(Peer& p);
        void MovePending();
        void EndIdleZones();
        void EndZone(uint32_t id);
        /// The mover's client drops the bodies of `from` and gets those of `to` (events to it alone); no body is destroyed.
        void HandOverBodies(const Peer& p, Zone& from, Zone& to);
        void MovePlayer(Peer& p, Zone& to);
        std::string ZonesWorldLine() const;
        /// The cast context of the current zone (the play bounds' walls, the spawn areas).
        void InitCastContext();
        /// Refills the cast, event and entity credits (once per tick, before the first zone's casts).
        void RefillCredits();
        /// The replicated objects of `z` (the entity check: CompareEntities with a client's).
        std::vector<EntityInfo> EntitiesIn(const Zone& z) const;
        sim::RegionTemplate tmpl;
        std::vector<ProbeHash> probes;
        uint64_t buildHash = 0;
        sim::PlayArea playArea;           // sim::PlayAreaOf(region, settings.player): every player's StepPlayer area
        sim::AimRules aimRules;           // sim::SessionAimRules(settings.player, region): every player's cast
        bool started = false;
        bool failed = false;

        /// The event log (design/cleanup.md R8).
        EventLog eventLog;
        uint32_t steppedTick = 0;         // the tick whose physics was stepped last (the bodies' state is of it)
        double encodeTickSeconds = 0.0;   // bulk encodes of the current tick (wall clock, logged only)
        std::unordered_map<glm::ivec3, uint32_t, ChunkCoordHash> requestCounts;   // ChunkRequest coordinates received (tests only)
        std::map<uint32_t, sim::TemplateLight> lights;    // the template's lights (a joiner's baseline)
        /// [castle-5] The lit fragile lights among them (by NetId), and the ones an operation put out (a castle reset in
        /// place lights them again).
        std::set<uint32_t> fragileLights;
        std::vector<sim::TemplateLight> outLights;
        /// Spawns the template's lights (`fragile`: RegionTemplate::fragileLights) to `to` (nullptr: the default audience).
        /// Their NetIds.
        std::vector<uint32_t> SpawnLights(sim::Simulation& sim, const std::vector<sim::TemplateLight>& all, std::span<const uint32_t> fragile, const Audience* to);
        /// An operation over voxels [lo, hi) puts out the fragile lights within sim::kLightPutOutMetres (an EntityDespawn each).
        void PutOutLights(const glm::ivec3& lo, const glm::ivec3& hi);
        void RelightLights(sim::Simulation& sim, const Audience* to);
        /// The peer table (design/cleanup.md R8).
        PeerTable peerTable;
        void IndexJoin(Peer& p);
        void Unindex(const Peer& p);
        void ErasePeer(std::map<PeerId, Peer>::iterator it);
        void ClearPeers();
        /// The joined peer of `slot` (with or without a player), else nullptr.
        Peer* JoinedPeer(uint8_t slot) const { return peerTable.slotPeer[slot]; }
        int64_t castCredit = 0;
        int64_t eventCredit = 0;
        int64_t entityCredit = 0;         // the entity event budget (set to its burst at Start)
        double accumulator = 0.0;
        ServerStats stats;
        std::deque<CastRecord> casts;
        // Replicated objects (stage 6).
        std::shared_ptr<voxel::VoxelModel> crateModel;
        std::function<void(uint8_t)> onClientLeft;
        // Stage 8: what the current tick did besides its routine (kTickHello / kTickFirstWindow /
        // kTickLeave) and the colliders FlushBox cooked on this thread in it; the hash cache.
        uint8_t tickEvents = 0;
        uint32_t tickFlushCooks = 0;
        mutable uint64_t hashesComputed = 0;

        void RefreshHashes(size_t budget);

        /// WorldHash over [min, max) with each chunk's hash cached by its revision (stage 8: a leave's
        /// hash of a quiet window costs lookups). Equal to voxel::WorldHash by construction.
        voxel::WorldHashResult CachedHash(const glm::ivec3& min, const glm::ivec3& max) const { return CachedHash(*zone, min, max); }
        voxel::WorldHashResult CachedHash(const Zone& z, const glm::ivec3& min, const glm::ivec3& max) const;

        /// The colliders the server keeps: every player's, and the template's spawn for good (stage 8:
        /// a join finds the ground of its spawn built; before, the join tick cooked it, 120 ms).
        std::vector<glm::dvec3> ColliderFocus() const;
        /// [world-2a] The server's window as a sync box: the region's fixed window, or the moving one's current place.
        SyncBox ServerBox() const;
        bool MovingWindow() const { return settings.session.serverWindowChunks != 0; }
        /// [world-2a] Where the moving window centres: the middle of the joined players' feet (the spawn without any).
        glm::dvec3 WindowFocus() const;
        /// [world-2a] Keeps a player's client window inside the moving server window: its feet stay this far inside.
        /// [world-2b] A player in a sim zone that the leash would hold asks for a plan at once, as a member of no group:
        /// it gets a zone of its own (if the budget allows) and is spared (the owner's playtest of 2026-12-05).
        void LeashPlayer(Peer& peer);
        /// [world-2b] A player on its way to another sim zone whose window holds its feet: the leash spares it.
        bool LeashSpares(const Peer& peer) const;
        /// [world-2a] `World: zones Z, window ..., chunks C, edited E, ...` (every 10 s and at the end).
        std::string WorldLine() const;

        void DrainDespawns();

        /// The ObjectSpawn of a replicated entity as it is now (its body's pose and velocities).
        bool DescribeObject(scene::Entity entity, ObjectSpawn& out);

        /// EntitySpawn of a replicated entity (a template object, a crate, an object piece).
        void EmitObjectSpawn(uint32_t netId, scene::Entity entity);

        /// The object events of a cast after its operations: models, spawns, fragments, lost pieces,
        /// then every despawn the cast caused (evictions, objects broken apart).
        void EmitObjectEvents(const sim::BlastResult& r);

        /// Rest transitions after the tick's physics: a replicated object that fell asleep is
        /// announced with its pose (EntityRest), one that wakes with EntityWake (review of stage 6),
        /// both in the opSeq stream, and it shows up in snapshots while it moves.
        ///
        /// The layer follows the same rule as a client's copy (networking.md "Stage 6 as built",
        /// "Review of stage 6"): Layer::Rubble while it moves, Layer::Dynamic at rest - and while it
        /// moves under a player who stands on it (a client keeps its copy solid under its own player
        /// the same way), so that players on both sides collide with the same bodies at the same
        /// opSeq (a moving piece passes through a player everywhere; a player standing on a crate a
        /// blast wakes stays on it).
        void TrackBodies(uint32_t tick);

        scene::Entity EntityOf(uint32_t netId);

        /// A crate with its model origin at `corner` (stage 6): the playground's crate, a replicated
        /// placed object. 0 when it would leave the play bounds or the window's rows.
        uint32_t SpawnCrateAt(const glm::dvec3& corner, Peer* owner);

        /// A replicated placed object with its model origin at `corner` (a crate, an admin object).
        /// 0 when it would leave the play bounds or the window's rows.
        uint32_t SpawnObjectAt(const std::shared_ptr<voxel::VoxelModel>& model, const glm::dvec3& corner, Peer* owner);

        /// A crate edge of a player (its state after the input's tick, the input's look).
        void PlayerCrate(Peer& p, const sim::PlayerInput& input, const sim::PlayerState& at);

        /// The awake replicated bodies (snapshot candidates), in NetId order.
        std::vector<BodySample> AwakeSamples();

        uint32_t Tick() const { return zone && zone->simulation ? zone->simulation->Tick() : 0; }
        uint32_t LastOpSeq() const { return eventLog.lastOpSeq; }

        /// Logs and numbers one event. Only terrain operations charge the event credit (the cast
        /// queue's byte budget): entity events follow from Jolt's float poses and sleep (where a
        /// piece rests, which crate a blast catches), and a replayed server must put every cast on
        /// the same tick (shred.md R5; networking.md "Stage 6 as built"). They are counted apart.
        uint32_t Emit(const Event& event, const Audience* audience = nullptr);

        /// A terrain operation applied to the server's world: numbered, and every chunk it changed is
        /// marked modified at its opSeq (stage 7a; a chunk it did not change still equals the
        /// generator's output where it did before).
        uint32_t EmitOp(const sim::WorldOp& op, const sim::OpResult& result);

        /// False (and the session fails) when the server's own world could not apply `r` in full.
        /// True: send it. False: not sent; a refused-whole op (World::SetWholeEdits) is counted and logged, any other
        /// incomplete one ends the session (Fail).
        bool CheckOp(const sim::OpResult& r, const sim::WorldOp* op = nullptr);

        /// networking.md "Server world without a camera": a broken server world ends the session.
        /// Every peer is disconnected at once (what was not delivered yet is dropped), nothing more
        /// is made or sent, queued casts are dropped and new peers are turned away (Tick).
        void Fail(const char* why);

        void DropPlayer(Peer& p);

        /// The joined peers with a player, in slot order (the order players are stepped in).
        std::vector<std::pair<PeerId, Peer*>> PlayersBySlot();
        /// PlayersBySlot's peers, in its order, without a list: `f` must not add or remove peers.
        template <class F>
        void ForEachPlayerBySlot(F&& f) {
            for (const uint8_t s : peerTable.joinedSlots)
                if (Peer& p = *peerTable.slotPeer[s]; p.player && (!castleEvent.scope || InEventZone(p))) f(p);
        }

        std::vector<glm::dvec3> PlayerFocus() const;

        /// A cast edge the cooldown accepted, captured as a sim::ActionRequest (rules.md "The seam";
        /// networking.md "Time and ticks"): the eye of the player's state after the input's tick (`at`)
        /// and the look of `input`. The ray is cast and the blast run when the cast queue reaches it
        /// (RunCasts), on the world as it is then.
        void CaptureCast(Peer& p, const sim::PlayerInput& input, const sim::PlayerState& at, bool late);

        /// A cast edge the cooldown refused: reported to its owner (it predicted the same cooldown,
        /// so this is a misprediction or a forged input).
        void RejectCast(Peer& p, uint32_t inputTick);

        bool Queue(const voxel::SphereQ& sphere, uint16_t power, uint8_t player, bool foe = false);

        /// The joined peer with a player in `slot`, else nullptr.
        Peer* PlayerPeer(uint8_t slot) const {
            Peer* p = peerTable.slotPeer[slot];
            return p != nullptr && p->player ? p : nullptr;
        }
        /// The joined peer with a player of `player` (slot + 1; 0: none), else nullptr.
        Peer* PeerOfSlot(uint8_t player) const { return player == 0 ? nullptr : PlayerPeer(static_cast<uint8_t>(player - 1u)); }
        /// A queued cast's refusal for its owner, if it is still there and its last cast is this one.
        void MarkRejected(const QueuedCast& q, CastRejection why) {
            if (Peer* p = PeerOfSlot(q.player); p != nullptr && p->player->lastCastTick == q.request.inputTick) p->player->castRejected = why;
        }
        /// A new life at `feet` on the server's say (fight.md decision 7): standing still, every button held, Fresh, the
        /// character restored and its reach cooked in the current zone, the state kept for `tick`.
        void StartNewLife(Player& pl, const glm::dvec3& feet, uint32_t tick);
        /// The ground under (x, z): a ray down from the top of the height range (256 m), the feet 5 cm above the hit.
        std::optional<glm::dvec3> GroundFeet(const voxel::World& w, double x, double z) const;
        /// Every cell of the inclusive chunk box [lo, hi] is loaded (neither Unloaded nor Loading).
        static bool BoxLoaded(const voxel::World& w, const glm::ivec3& lo, const glm::ivec3& hi);
        /// A sim zone made for the plan: MakeZone, on the server's tick, with every magic zone, its cast context and the
        /// magic zone id counter; nullptr (and the session failed with `failWhy`) when its physics could not start.
        Zone* NewZone(int32_t size, uint64_t estimate, const char* failWhy);

        /// A player's cast at dequeue: its ray into the world as it is now. False (counted, reported
        /// to the owner if it is still there) when it meets no terrain within castRange or the hit
        /// does not fit the region (sim::CastFitsRegion). A replicated body in front of the terrain
        /// takes the cast (a crate, a falling piece), as offline (review of stage 6). (sim::AimAction,
        /// rules.md "Aim rules")
        bool ResolveRay(QueuedCast& q);

        /// A cast edge in a late input (tick `in.tick` < `now`): judged and captured at the input's
        /// tick, as its client predicted it (networking.md "Time and ticks", stage 5). The cooldown is
        /// the one the player had after that tick; if it is taken, the cooldown now is what it would
        /// be had the cast been taken then (the owner predicted exactly that). Origin: the state
        /// after the input's tick, or the current one if that is no longer kept.
        void LateCast(Peer& p, const sim::PlayerInput& in, uint32_t now);

        /// An InputBatch from a joined client (state channel: lost, duplicated, reordered).
        void OnInputs(Peer& p, std::span<const uint8_t> bytes);

        /// Every player, in slot order, steps with its input for this tick or the last movement repeated.
        void StepPlayers();

        void SendSnapshots(uint32_t tick);

        uint32_t JoinedCount() const;

        void Send(PeerId peer, Channel channel, const std::vector<uint8_t>& bytes);

        /// Sends the batch that starts after `from` (events of one tick, at most maxBatchBytes and
        /// kMaxMaskVoxels of masks; one larger event goes alone) and returns its last opSeq.
        uint32_t SendBatch(PeerId peer, uint32_t from, uint32_t to);

        /// Whether `p` gets `e` (its audience), else the event is a SkipEvent opSeq for it.
        /// 0: not (a SkipEvent opSeq), 1: its bytes, 2: its otherBytes.
        int Reaches(const LoggedEvent& e, const Peer& p) const;

        /// Hands a peer its next batches (all of them, unless a test holds them while
        /// maxEventBytesInFlight is on its way to it).
        void Pump(PeerId id, Peer& p);

        void Refuse(PeerId peer, Peer& p, RefuseReason reason);

        void OnHello(PeerId peer, Peer& p, std::span<const uint8_t> bytes);

        // --- chunk sync (stage 7a) ---------------------------------------------------------------

        /// The NetIds alive now (template lights, replicated objects), nearest `at` first: the join's
        /// baseline, made into BaselineEntity messages when they are dequeued.
        void QueueBaseline(Peer& p, const glm::dvec3& at);

        /// A replicated entity as it is now (light or object; a resting object at its EntityRest pose
        /// bit for bit, zero velocity). False when it is gone.
        bool MakeBaselineEntity(uint32_t netId, BaselineEntity& out);

        bool QueueChunk(Peer& p, const glm::ivec3& c);

        /// Horizontal distance (metres) from a chunk's centre to the peer's player; for a peer in
        /// server terrain mode the 3D distance from its eyes (stage 7b choice 6: the surface it sees
        /// before the buried rock under it).
        double ChunkDistance(const Peer& p, const glm::ivec3& c) const;

        /// The queue's nearest `kSortedTail` entries, selected and sorted at its back (pop_back = nearest),
        /// again when the player's chunk changed, something was added or the sorted tail ran out (review
        /// of stage 7b: a terrain-mode queue holds about 20 000 chunks; selecting is O(n), a full sort per
        /// chunk crossing cost 2-4 ms there). The key is the squared distance (ChunkDistance's order
        /// without a square root), ties in (y, z, x): the order is the same on every run.
        static constexpr size_t kSortedTail = 1024;
        void SortChunks(Peer& p, bool force);

        /// The nearest queued chunk is at the back (the sorted tail selected again when it ran out).
        void PopChunk(Peer& p);

        /// Queued chunks that left the peer's new window go now (review of stage 7b: on a slow link a
        /// walker's left-behind slabs stayed queued, at the far end of the queue, for the session).
        /// Request answers in `front` are left to the dequeue. Keeps the queue's order.
        void PruneQueue(Peer& p, const SyncBox& box);

        /// A terrain-mode chunk queued by update `seq` (its bytes count to that update when it goes).
        void TerrainQueued(Peer& p, const glm::ivec3& c, uint32_t seq);

        /// A terrain-mode chunk left the queue: sent (`bytes`), pruned or dropped (0). Its update is
        /// finished once nothing it queued is left.
        void TerrainChunkGone(Peer& p, const glm::ivec3& c, uint64_t bytes);

        void FinishTerrainStep(Peer& p, uint32_t seq);

        /// WindowUpdate: entering chunks (all of them with reset or for the first) the modified map
        /// holds are queued and get their bit in the ack; the ack goes at once, after the events made
        /// so far (so a client applies it with every event up to its asOf applied).
        bool OnWindowUpdate(PeerId id, Peer& p, std::span<const uint8_t> bytes);

        /// A terrain-mode WindowUpdate (stage 7b M-b, server terrain mode): every entering chunk inside
        /// the server's window is described as the server holds it now - uniform ones in the ack, the
        /// others queued as ChunkData (code 1 Dense, code 3 Packed: the client packs those as the
        /// server does) - modified or not. The ack goes at once after the events made so far, like a
        /// WindowAck, so the client takes it with every event up to its asOf applied.
        bool OnTerrainWindow(PeerId id, Peer& p, const WindowUpdate& u, const SyncBox& box, bool all);

        bool OnChunkRequest(Peer& p, std::span<const uint8_t> bytes);

        /// EntityListRequest (stage 7b): the list goes right after the peer's events of the next Flush,
        /// one per peer at a time (repeats merged).
        bool OnEntityListRequest(Peer& p, std::span<const uint8_t> bytes);

        // --- the checks (stage 7b) ---------------------------------------------------------------

        /// The replicated objects' check values and list at the last opSeq (objects with a body and a
        /// model, as Entities(); lights are not counted). Every change of the set or of a model is an
        /// event, so they are computed once per opSeq.
        void EntityValues();

        /// A peer's HashCheck: the planner's chunks and the server's hashes of them after the last event.
        void SendHashCheck(PeerId id, Peer& p);

        /// The checks and the entity list of one peer, right after its events (Pump): a client processes
        /// them with every event up to LastOpSeq applied and none after (networking.md "Stage 7b plan").
        void SendChecks(PeerId id, Peer& p);

        bool OnModelRequest(Peer& p, std::span<const uint8_t> bytes);

        /// The next bulk message of a peer, encoded now (asOf = the last event made): request answers,
        /// chunks within bulkNearMetres of its player, the baseline, then the other chunks nearest first.
        /// Empty when nothing is left; `dropped` when the item had left the window or was gone.
        std::vector<uint8_t> NextBulk(Peer& p, bool& any);

        /// Bulk of one peer, after its events: while its bytes in flight are under the pacer's window
        /// and within the optional hard cap. A message that does not fit what is left of the window
        /// waits for the peer's bulk in flight to drain, then goes alone while the bytes in flight
        /// (the live events) are under the window (review of stage 7a, 3); while the events alone fill
        /// the window nothing goes (recheck of stage 7a, 1: that is the pacer's back-off).
        void PumpBulk(PeerId id, Peer& p);

        void Receive();

        /// A failed session turns every new peer away.
        void ReceiveFailed();

        void RunCast(const QueuedCast& q, bool overdue);

        void RunCasts();

        /// The events of one group of operations (a blast's, a band's, an expiry's): its operations through EmitOp, then
        /// its hold releases, object events and mechanism changes, as a blast's. The operations it emitted.
        uint32_t EmitGroup(const sim::BlastResult& r, bool unloadedSearchOk = false);

        /// [spread-S2] The zone's fire (spread.md "[spread-S2]: fire in a session"): its driver's tick, after the scheduled
        /// spells. The landing ignitions' and the step's ops go out first (never on the cast queue's credit), then the site
        /// checks' groups; burning chunks the zone dropped go to a zone that holds them.
        void RunSpread();
        /// [spread-S2] Hands the burning chunks of `from` that another zone holds to that zone (a zone that ends, or chunks
        /// it dropped). Returns the chunks no zone took.
        std::vector<glm::ivec3> HandOverFire(Zone& from, std::span<const glm::ivec3> chunks);
        /// [spread-S2] Burning chunks an ending zone left with no zone to take them: the first zone that loads one adopts
        /// it (RunSpread), so its fire burns out.
        std::vector<glm::ivec3> orphanFire;
        bool spreadEmitting = false;   ///< Emit: the event is fire's (its bytes never charge eventCredit)

        // --- magic ([mag-2], docs/design/magic.md "The cast pipeline"; ServerMagic.cpp) ---------------------------
        // Order per tick: StepPlayers (a Spell edge: its own move inside StepPlayer when SpellMoveAllowed, then
        // CaptureSpell), RunCasts (spells in the one cast queue: RunSpell), RunScheduledSpells (bands, blows, zone ticks,
        // expiries, site checks, zone pruning), StepFight (a respawn refills the mana), snapshots.
        sim::SpellTable spellTable;
        uint64_t scheduledGroups = 0;     // groups RunScheduled emitted (the Magic: line)
        uint64_t sitesRun = 0;
        void StartMagic();                                   // at Start: the table, the walls, the spawn areas
        /// The capture checks a Spell edge of `input` would pass at `tick` (alive, the gap over, the mana for its
        /// cost), as StepPlayer's spellMoveAllowed: it changes nothing.
        bool SpellAllowed(const Peer& p, const sim::PlayerInput& input, uint32_t tick) const;
        /// A Spell edge: Dead, the capture checks (sim::CheckCapture: the gap), then the gap starts and the cast queue takes
        /// it with its gesture (mana is charged when it runs). `at`: the state after the input's tick.
        void CaptureSpell(Peer& p, const sim::PlayerInput& input, const sim::PlayerState& at, uint8_t chargeTicks, bool moveStarted = false);
        /// A stream's pulse due at the input's tick (sim::StreamPulseDue): queued as a spell with QueuedCast::stream.
        void CaptureStream(Peer& p, const sim::PlayerInput& input, const sim::PlayerState& at);
        /// A Spell edge in a late input: its capture is judged at its input's tick (no cast cooldown); a Dash allowed then
        /// starts now with the ticks it would have run taken off.
        void LateSpell(Peer& p, const sim::PlayerInput& in, uint32_t now);
        void RunSpell(const QueuedCast& q, bool overdue);
        void RunScheduledSpells();
        std::vector<sim::SpellTarget> SpellTargets();
        /// The party id a spell reads for `slot` (its leader's slot + 1; 0 none).
        uint8_t SpellParty(uint8_t slot) const;
        /// The living goblins as stoppers of a spell's projectile (none while the goblins are off).
        std::vector<sim::SpellStopper> SpellStoppers() const;
        /// The charge a remote record shows for `pl` (RemotePlayer::charge).
        static uint8_t RemoteChargeOf(const Player& pl);

        /// SpellGesture: kept by its input tick for the Spell edge of that tick; false only for a message that does not
        /// decode (the peer is dropped).
        bool OnSpellGesture(Peer& p, std::span<const uint8_t> bytes);

        void MagicJoin(uint8_t slot);
        void MagicLeave(uint8_t slot);

        // [world-4] parties (open-world.md "Parties"; ServerParty.cpp): server state only.
        sim::Parties parties;
        /// PartyInvite / PartyAnswer: false only for a message that does not decode (the peer is dropped).
        bool OnPartyInvite(Peer& p, std::span<const uint8_t> bytes);
        bool OnPartyAnswer(Peer& p, std::span<const uint8_t> bytes);
        void PartyLeave(uint8_t slot);
        /// A PartyUpdate (its party, or none) to each of `slots`.
        void SendPartyUpdates(const std::vector<uint8_t>& slots);
        /// Where a party member (not the leader) respawns: beside its living leader, grounded; nullopt otherwise.
        std::optional<glm::dvec3> PartySpawn(uint8_t slot);
        void FillMagicOwner(Snapshot& snap, uint8_t slot) const;
        uint8_t RemoteStatusOf(uint8_t slot, const Player& pl) const;
        /// The zones a joiner gets in its BaselineEnd: live or pending now, at most kMaxBaselineZones.
        std::vector<sim::Zone> BaselineZones() const;
        /// Judges a cast edge of a late input by the state of its tick (true: taken; the cooldown and the kept
        /// states are rewritten as if it was taken then).
        bool LateTake(Peer& p, const sim::PlayerInput& in, uint32_t now);

        /// Disconnects a joined peer at once (a broken sync stream, too slow).
        void DropPeer(PeerId id);

        void Flush();

        /// Events every joined peer has: gone (a joiner starts at the newest one).
        void TrimBacklog();

        void CheckStore();

        // --- the fight ([wp-7], docs/design/fight.md; ServerFight.cpp) ---------------------------------------
        // Fight order per tick (Server::Tick): StepPlayers (the dead are not stepped, their cast edges refused
        // Dead; the living take environment damage after their step while Live), CaptureCast (a charge per cast
        // in Countdown / Live / Ended, else NoCharge), RunCasts (blast damage through DealDamage while Live),
        // StepFight (charges, respawns, the round), SendSnapshots (owner block and remote record).
        /// The fight's state (design/cleanup.md R8; parts::FightState).
        FightState fight;
        const sim::FightRules& Rules() const { return castleEvent.scope ? castleEvent.world->rules : settings.session.fight; }
        bool Fighting() const { return Rules().Active(); }   // [castle-8] the event's rules inside a CastleScope
        /// The team a joiner gets (fewer players, ties to 1; kNoTeam in a sandbox).
        sim::TeamId JoinTeam(uint8_t slot);
        /// @brief ServerSettings::slotSpawns' feet of `slot` (the siege simulation), if it has one.
        std::optional<glm::dvec3> SlotSpawn(uint8_t slot);
        // [castle-6] Hollowkeep's event (castle-siege.md "The event"; FightRules::castleEvent).
        /// The castle event's state (design/cleanup.md R8; parts::CastleEvent): the plan, the run the reset sets back, the
        /// slots' joins, the compass ([castle-7]) and the world server's event ([castle-8]: `castleEvent.world`, `scope`).
        CastleEvent castleEvent;
        uint32_t CastleAloneSide(uint8_t slot) const { return 2000u + slot + 256u * castleEvent.joins[slot]; }
        /// A party's side: its leader's slot and joins, in its own range (a new leader in a reused slot is a new side).
        uint32_t CastlePartySide(uint8_t leader) const { return 0x40000000u + leader + 256u * castleEvent.joins[leader]; }
        /// The castle event's rules: the server's step of sim::StepCastleEvent and everything it decides (castle-siege.md
        /// "The event"). [castle-8] calls it for the event zone.
        void StepCastle();
        std::vector<sim::CastlePlayer> CastlePlayers();
        std::optional<glm::dvec3> CastleSpawn(uint8_t slot);
        /// The held castle box: whether a cast of `slot` at `at` (world metres) is refused CastRejection::Held.
        bool CastleHeld(uint8_t slot, const glm::vec3& at) const;
        /// The castle event's side of `slot` now (kept for the event, else its party's or its own).
        uint32_t CastleSide(uint8_t slot) const;
        /// Whether the castle event lets `source` hurt `target` (both in the dome; the Leave cause from outside).
        bool CastleDamageCounts(const sim::DamageEvent& event);
        void CastleAfterDeath(uint8_t slot);
        bool OnSpawnChoice(Peer& p, std::span<const uint8_t> bytes);
        /// The gates of these levers go down, from wherever they are (the Great Winch).
        void CastleGatesDown(std::initializer_list<size_t> levers);
        /// Every portcullis up and every bar drawn (castle-siege.md "Phases", Open).
        void CastleGatesUp();
        void StepCompass(const std::vector<sim::CastlePlayer>& players);
        /// [castle-7] A gate's mechanism touched: every hit of `r` on a mechanism, or `slot`'s use (`changes`: the lever and its
        /// gate) when the slot is no defender. The compass marks the gate (castle-siege.md "Siege compass").
        void CompassMechanismHits(const sim::BlastResult& r);
        /// [castle-5] The cauldrons of `t` (aligned with zone->mechanisms) noted in the zone; a throw of one by `slot` pours
        /// its pitch (sim::CauldronCast, queued as a spell of no player for the slot's team) when it is ready (refill 20 s).
        void NoteCauldrons(const sim::RegionTemplate& t);
        void CauldronUse(uint8_t slot, scene::Entity target, std::span<const sim::MechanismChange> changes);
        /// [castle-5] A defender's pull of the bell's rope in Muster or Live rings the bell (the compass marks the attackers
        /// inside the curtain for 8 s; again after 60 s).
        void BellUse(uint8_t slot, scene::Entity target);
        void CompassUse(uint8_t slot, scene::Entity target, std::span<const sim::MechanismChange> changes);
        // [castle-8] Hollowkeep's event on a world server (castle-siege.md "Entry: walk in from the open world", "Time
        // limits and the reset"; ServerCastleWorld.cpp). The world stays a sandbox; the event zone's members play the
        // event's rules inside a CastleScope: Rules() is the event's, PlayersBySlot and SendToJoined see the members only,
        // `tmpl` is the castle's and the current zone is the event zone.
        struct CastleScope {
            explicit CastleScope(Impl& impl);
            ~CastleScope();
            CastleScope(const CastleScope&) = delete;
            CastleScope& operator=(const CastleScope&) = delete;
            Impl& s;
            bool was;
            std::optional<ZoneScope> zone;
        };
        Zone* EventZone() const { return castleEvent.world && castleEvent.world->zoneId != 0 ? ZoneById(castleEvent.world->zoneId) : nullptr; }
        // The village zone (the owner's hot fix of 2026-12-04, modelled on [castle-8]'s event zone): on a land world server
        // with sim zones, the spawn zone's window stays round the village ring and holds its gate doors. A player within
        // kVillageInMetres of the ring's middle moves into it; a member past kVillagePlanOutMetres gets a world zone and moves into
        // it past kVillageOutMetres. The spawn zone is no member of net::PlanZones then (ServerVillage.cpp).
        struct VillageGates {
            sim::RegionTemplate tmpl;                  ///< the gate doors (mechanisms only)
            std::vector<glm::dvec3> middles;           ///< each gate's middle (metres)
            glm::dvec2 centre{0.0};                    ///< the ring's middle (x, z): the zone's fixed focus and the band's centre
            bool built = false;
        };
        std::optional<VillageGates> village;
        bool InVillageZone(const Peer& p) const { return village && p.zoneId == zoneSet.spawnZoneId; }
        /// The loose leash ([castle-8]): a member of a fixed zone (the event's, the village's) may walk to its window's edge.
        bool LooseLeash(const Peer& p) const { return InEventZone(p) || InVillageZone(p); }
        bool FixedZone(const Zone& z) const { return (castleEvent.world && z.id == castleEvent.world->zoneId) || (village && z.id == zoneSet.spawnZoneId); }
        double VillageDistance(const glm::vec3& feet) const;
        void StartVillage();                                 // at Start, after the template: the gates' doors to build
        void StepVillage();                                  // every tick before the zones: the doors once their chunks load

        // Building doors (mechanisms.md "Building doors"; ServerDoors.cpp): on a land world server with sim zones, every
        // sim zone builds the doors of the land structures' doorways near its players and takes away the far ones, within a
        // budget. A door that damage destroyed or freed is not built again until idle regeneration resets its cell.
        std::shared_ptr<const std::vector<sim::BuildingDoor>> buildingDoors;
        std::map<uint32_t, size_t> buildingDoorIndex;        ///< key -> index into *buildingDoors
        std::set<uint32_t> brokenDoors;                      ///< keys of doors damage destroyed or freed
        struct DoorStats {
            uint64_t built = 0, dropped = 0, lost = 0, restored = 0, steps = 0;
            uint32_t maxLive = 0;                            ///< the most doors one zone held
            double maxStepMs = 0.0;                          ///< the longest step of every zone's set in one tick
            uint64_t crumbled = 0;                           ///< [trap-1] crumbling blocks set off
        } doorStats;
        // [trap-1] The traps' strikes (ServerDoors.cpp): the blades of the door plan, each zone's set.
        struct TrapStats {
            uint64_t issued = 0, strikes = 0, hits = 0;
            double maxStepMs = 0.0;                          ///< the longest trap step of every zone in one tick
            double totalMs = 0.0;
            uint64_t steps = 0;
        } trapStats;
        void StepTraps();                                    // every tick after StepDoors, before the players: zones ahead, strikes now
        std::string TrapLine() const;
        bool HasMechanisms(const Zone& z) const { return !z.mechanisms.empty() || z.doors.Live() > 0 || z.devices.Live() > 0; }
        void SetBuildingDoors(std::vector<sim::BuildingDoor> doors);
        void StartDoors();                                   // at Start, after StartVillage: the plan's doors
        void StepDoors();                                    // every tick after StepZones: every kDoorStepTicks, each zone's set
        void RestoreDoors(const glm::ivec2& lo, const glm::ivec2& hi);   // a reset cell's chunk columns [lo, hi): its broken doors come back
        std::string DoorLine() const;

        // [pz-2] Puzzle sites (puzzles.md "Where state lives"; ServerPuzzles.cpp).
        std::vector<sim::PuzzlePlacement> landPuzzles;       ///< [pz-5] of the land's structures; every plan starts with them
        std::vector<sim::PuzzlePlacement> puzzlePlan;
        /// A site whose matter goes down now, some operations a tick; the edits are the world's, so another zone can go on.
        struct PuzzleLay {
            std::vector<sim::WorldOp> ops;
            size_t next = 0;
            uint32_t startTick = 0;
            double maxMs = 0.0;
        };
        std::map<uint32_t, PuzzleLay> puzzleLays;            ///< by site key
        bool puzzleLaying = false;                           ///< one goes on at the next tick
        int64_t puzzleLayVoxels = 0;                         ///< what this tick may still write
        sim::PuzzleStore puzzleStore;                        ///< the state of every device, of every zone
        std::map<uint32_t, std::vector<uint32_t>> puzzleLights;   ///< site key -> the NetIds of its lights
        struct PuzzleServerStats {
            uint64_t laid = 0, refused = 0, built = 0, removed = 0, forgotten = 0, solved = 0, lit = 0, dark = 0, wrongOrders = 0, moves = 0, ops = 0, crates = 0;
            uint32_t maxLive = 0;                            ///< the most devices one zone held
            double maxLayMs = 0.0;                           ///< the longest a tick's lay of matter took
            double layMs = 0.0, stepMs = 0.0;                ///< all lays, all steps
            uint64_t layTicks = 0, steps = 0;                ///< how many ticks laid, how many zone steps
            double maxStepMs = 0.0;                          ///< the longest StepPuzzles of one zone
        } puzzleStats;
        void SetPuzzles(std::span<const PuzzleSiteDesc> sites);
        void StepPuzzleSites();                              // every tick after StepDoors: every kDoorStepTicks, each zone's set
        void StepPuzzles();                                  // per zone, after the spells and the fire, before the mechanisms' step
        /// Why a site cannot stand there (docs/design/puzzles.md "Where state lives"), or null.
        const char* BadPuzzlePlace(const sim::PuzzleTemplate& t) const;
        bool LayPuzzle(const sim::PuzzlePlacement& p);       // the current zone goes on laying a site's matter; true once it and its lights are there
        void ReplicateSite(const sim::PuzzleSite& site);
        void DespawnLights(std::span<const uint32_t> ids);
        void ForgetPuzzles(const glm::ivec2& lo, const glm::ivec2& hi);   // chunk columns [lo, hi) lost edits: their sites start again
        bool PuzzleSolved(uint32_t key) const;
        std::string PuzzleLine() const;

        // [pz-3] Quests (puzzles.md "Quests and progress"; ServerQuests.cpp).
        sim::QuestPlan questPlan;
        sim::QuestStore questStore;                          ///< progress by name, the quest file's content
        bool questsDirty = false;                            ///< the store changed since the file was written
        bool questFileOk = true;                             ///< the file could be read: it may be written
        uint32_t questSaveWait = 0;                          ///< ticks from the last write to the next one
        uint32_t questSavedTick = 0;
        struct QuestServerStats {
            uint64_t steps = 0, boardUses = 0, done = 0, sent = 0, saves = 0;
        } questStats;
        void StartQuests(const voxel::LandStructures& structures);   // at Start: the map's chain
        void LoadQuests();
        void SaveQuests();
        void QuestJoin(Peer& p, const std::string& name);
        void SendQuests(Peer& p);
        void NoteQuests(Peer& p, std::span<const sim::QuestEvent> events);
        void StepQuests();                                   // every tick after the zones
        void UseBoard(Peer& p);   // a Use edge at the tally board
        // [foe-5] The smugglers' goods (enemies.md "`[foe-5]` as built"; ServerQuests.cpp).
        std::map<uint32_t, uint32_t> goods;                  ///< each crate's NetId and the tick it goes, later while it is held
        std::optional<glm::vec3> goodsFall;                  ///< where the leader fell: the crates come with the next quest step
        uint32_t goodsZone = 0;                              ///< the sim zone of the player nearest to him then, 0: nobody near
        uint32_t goodsDropped = 0, goodsDelivered = 0;
        void LeaderFell(const glm::vec3& at);                // the bounty of every player who earned it
        void StepGoods();
        uint32_t GoodsHeldBy(Peer& p);                       // the NetId of the crate of goods in its hands, 0: none
        /// What `p` holds falls in the current zone, which is its own; the echo of an auto-drop starts.
        void LetGo(Peer& p);
        /// A crate of goods leaves `from` and lies at the same place in `to`, with a new NetId; near `carrier` (its feet)
        /// when that place is far from it.
        void MoveGoods(uint32_t netId, Zone& from, Zone& to, const glm::vec3* carrier);
        bool InEventZone(const Peer& p) const { return castleEvent.world && castleEvent.world->zoneId != 0 && p.zoneId == castleEvent.world->zoneId; }
        /// Metres on x and z from the dome's centre.
        double DomeDistance(const glm::vec3& feet) const;
        void StartCastleWorld();                             // at Start: the plan, the template, the rules
        void StepCastleWorld();                              // every tick before the zones: the event zone's load, build and end
        void MakeEventZone();
        /// Ends the castle's event zone early for a player's new zone when nobody uses it (true if it ended).
        bool YieldEventZone();
        void BuildCastleBodies();                            // the template's mechanisms, props and (once) lights in the event zone
        void CastleMoved(Peer& p, uint32_t from, uint32_t to);   // a move into or out of the event zone
        void StepCastleWorldFight();                         // after StepPveLives: the event's rules, the warning, the reset
        /// What DealDamage does with `event` on a world server with the event: 0 as usual, 1 deal it under the event's
        /// rules, 2 drop it (a member in the band, or a player outside the dome).
        int CastleDamageOf(const sim::DamageEvent& event) const;
        bool CastleEnvironment(uint8_t slot) const;          // a member in the dome in Live: falls and lava hurt
        bool CastleCaster(uint8_t player) const;             // a member in the dome: its casts aim and hurt under the event's rules
        /// The dome guard: a cast of a player outside the dome (not a member in it) whose operations may reach the dome
        /// (`point` within the dome's radius plus `reach`) is refused Outside.
        bool DomeGuardRefuses(uint8_t player, const glm::dvec3& point, double reach);
        /// A spell's aim: the first terrain its eye ray meets within castRange, else the ray's end.
        glm::dvec3 SpellAimPoint(const sim::ActionRequest& request) const;
        /// One tick of the reset in place: the moves and the despawns at its first, then at most `chunkBudget` edited
        /// chunks made again a tick, then the bodies and the opening on the tick after the last one. True when it opened.
        bool ResetCastle(uint32_t chunkBudget);
        void BeginCastleReset();
        uint32_t ResetCastleChunks(uint32_t chunkBudget);
        void FinishCastleReset();
        std::vector<glm::ivec3> DomeEditedChunks() const;
        /// [castle-8], [world-5] Chunk `c` pristine again: out of the modified map, the recent changes and the edit store;
        /// with `install`, made by the generator and installed whole in every sim zone whose window holds it (its edits
        /// forgotten, its hash stale). Returns the encoded chunk (empty without `install`).
        std::vector<uint8_t> MakeChunkPristine(const glm::ivec3& c, bool install);
        /// Takes the current zone's bodies at places `in` holds (mechanisms, their chains and held bodies stay) and the
        /// ropes anchored there or holding one of them. `resting`: only bodies at rest. How many of each.
        std::pair<uint32_t, uint32_t> ClearBodies(const std::function<bool(const glm::dvec3&)>& in, bool resting);
        /// Whether a sim zone's window holds chunk `c`.
        bool AnyZoneHolds(const glm::ivec3& c) const;
        /// [world-5] Whether every sim zone whose window holds chunk `c` has a free store slot (a made-again chunk may be dense).
        bool ZonesCanTake(const glm::ivec3& c) const;
        /// [world-5] Whether chunk `c`'s column meets the castle event's dome (false without the event).
        bool ChunkInDome(const glm::ivec3& c) const;
        // --- [world-5] idle regeneration (open-world.md "Idle regeneration"; ServerRegen.cpp) ----------------------------
        bool RegenOn() const { return Zoned() && settings.session.idleRegenTicks != 0; }
        void RegenTouch(const glm::ivec3& c);                // an operation changed `c`: its cell is active
        void StepRegen();                                    // StepZones: the scan, then the budget of this tick
        void ScanRegen();
        /// The chunk-column boxes (x, z; min inclusive, max exclusive) round the players that keep a cell, grown by `margin`.
        std::vector<std::pair<glm::ivec2, glm::ivec2>> RegenKeepBoxes(int32_t margin) const;
        void BeginRegenCell(const std::pair<int32_t, int32_t>& key);
        void FinishRegenCell(bool held);
        std::string RegenLine() const;
        void ResetNewLife(Peer& p, const glm::dvec3& feet);
        void ReleaseResetHolds(PeerId id, Peer& p);
        std::string CastleWorldLine() const;
        void FightJoin(Peer& p);                             // log, RoundUpdate + Roster to the joiner, Roster to the others
        void FightLeave(uint8_t slot);
        void DealDamage(const sim::DamageEvent& event);      // decision 16: the one damage entry
        void EnvironmentDamage(uint8_t slot, const sim::PlayerState& before, const sim::PlayerState& after);
        /// [swim-1] The player's breath after its step, in every session where players have lives, in every round phase.
        void StepPlayerBreath(uint8_t slot, const sim::PlayerState& after);
        void Respawn(uint8_t slot);
        void StepFight();                                    // charges, respawns, round; after RunCasts; then the roster
        void StepRoundAndLives();
        std::vector<sim::PlayerView> PlayerViews();          // slot ascending, joined players
        std::array<uint32_t, 2> TeamPlayers();
        std::array<uint32_t, 2> TeamsInSanctum();            // siege: living players per team with their feet in the sanctum
        void LogHold(uint32_t holdBefore);
        void SendToJoined(const std::vector<uint8_t>& bytes);
        Roster MakeRoster();
        RoundUpdate MakeRoundUpdate() const;
        void SendRoster();                                   // marks the roster changed (FlushRoster sends it)
        void FlushRoster();
        /// A sandbox world server's Roster for the shared areas (open-world.md "Shared areas"), outside any CastleScope.
        void FlushAreas();
        void SendRound();
        void SendKill(const KillNotice& kill);
        void LogRound();
        /// Dead now, or `inputTick` is not of its current life (at or before its last spawn). False outside a fight.
        bool NotAliveAt(uint8_t slot, uint32_t inputTick) const;
        /// A cast edge of a player not alive at its input's tick (NotAliveAt): refused Dead (fight.md "Rules").
        /// True when it was refused.
        bool RefuseDeadCast(Peer& p, uint32_t inputTick);
        Snapshot::Fight OwnerFightOf(uint8_t slot) const;
        uint8_t RemoteFightOf(uint8_t slot) const;
        void BuildFellingTowers();
        void CheckCrowns();
        // --- the goblins ([chr-3], docs/design/characters.md "Goblins"; ServerGoblins.cpp) -----------------
        // StepGoblins runs after StepFight: the goblins see the players of this tick, their swings go through DealDamage
        // (DamageCause::Goblin), and every 6th tick the clients near them get a GoblinStates. A blast's or a spell's
        // damage to a goblin goes through DealDamage too (DamageEvent::goblin).
        sim::GoblinSet goblins;
        sim::GoblinRules goblinRules;
        bool goblinsOn = false;
        std::array<uint32_t, 256> pveHurtTick{};             // [pve] the last tick a goblin hurt the slot (the regeneration waits)
        double goblinStepSeconds = 0.0, goblinStepMax = 0.0;
        uint64_t goblinSteps = 0;
        /// [chr-4] The Impulse zone of each chief's slam still to land: cancelled if the chief dies in its wind-up.
        struct PendingSlam {
            uint16_t goblin = 0, zoneId = 0;
            uint32_t landTick = 0;
        };
        std::vector<PendingSlam> pendingSlams;
        uint32_t goblinSlamZonesStarted = 0, goblinSlamZonesCancelled = 0;
        /// Health, death and respawn are on: a fight, or a sandbox with `pve`.
        bool Lives() const { return Fighting() || Rules().pve || Rules().pvp; }
        /// A cast ends the spawn protection: in a round past the warmup, or under `pvp` in the open world.
        bool CastEndsProtection() const { return Fighting() ? fight.round.phase != sim::RoundPhase::Warmup : Rules().pvp; }
        void StartGoblins();
        void StepGoblins();
        /// [world-2b2] The sim zone that steps the goblins: of the zones whose window holds the dungeon's middle with the
        /// flood margin, the one with most players (then the lower id); nullptr when no zone holds it (they wait).
        Zone* GoblinZone() const;
        /// [world-2b2] Despawns the body of `netId` (Destroyed) in whichever sim zone holds it (a player's crates stay in
        /// the zone it dropped them in); its zone drains the despawn with its own events.
        void DespawnNetId(uint32_t netId);
        void SendGoblins();
        /// [chr-4] Cancels the slam zone of a chief that died (or lost its wind-up) before the slam landed; forgets landed ones.
        void CancelDeadSlams();
        /// Ends a zone early at `endTick`, or at its start when that is later: a client refuses an end before the start, and a
        /// zone that ends at its start acts on no tick. False when the zone is gone.
        bool EndZoneEarly(uint16_t zoneId, uint32_t endTick);
        void GoblinBlast(const sim::ActionRequest& request, const voxel::SphereQ& sphere);
        void DealGoblinDamage(const sim::DamageEvent& event);
        void StepPveLives();                                 // [pve] respawns and the slow regeneration
        /// [world-2b2] The sim zone whose window holds `middle` with the most players (then the lower id); nullptr when
        /// none does. The goblins' and the gang's.
        Zone* FoeZone(const glm::vec3& middle, const Zone* except = nullptr) const;
        /// The living players (slot + 1, feet, alive) that the foes stepped in `z` see: its own and every player whose feet
        /// its window holds.
        std::vector<sim::GoblinTarget> FoeTargets(const Zone& z);

        // --- the gang ([foe-3], engine/docs/design/enemies.md "[foe-3] and [foe-4]: the roving gang of smugglers"; ServerGang.cpp) ----------------
        // One gang of smugglers at the session key `gang`'s camp. It is grounded (GroundGang) when a sim zone's window first
        // holds the camp with its voxels loaded, then stepped in that zone after the goblins. Its hits go through DealDamage
        // (DamageCause::Gang); its throws go out as FoeThrows to the clients near; its Root, Chill and Shove as zones.
        sim::GoblinSet gang;
        sim::GangState gangState;
        sim::GangRules gangRules;
        bool gangOn = false;          ///< a camp or a trail is set
        bool gangGrounded = false;    ///< its members stand on the voxels
        // [foe-4] The session key `gangs = 1`: the gang walks the land map's trail (sim::StepGangRover). Grounded means
        // materialised then: in the sim zone that holds its place, while a player is near.
        voxel::SmugglerRoute gangRoute;
        sim::GangRover gangRover;
        sim::GangRouteRules gangRouteRules;
        double gangStepSeconds = 0.0, gangStepMax = 0.0;
        uint64_t gangSteps = 0;
        uint32_t gangFormed = 0;                             ///< the gang's re-forms when Player::struckGang was last cleared
        /// The cleave's Shove zone still to act: cancelled when the leader dies in its wind-up.
        struct PendingGangZone {
            uint16_t foe = 0, zoneId = 0;
            uint32_t startTick = 0;
        };
        std::vector<PendingGangZone> pendingGangZones;
        uint32_t gangZonesStarted = 0, gangZonesCancelled = 0;
        void StartGang();
        void RoveGang(const voxel::SmugglerRoute& route);
        void StepGang();
        /// [foe-7] A spell's damage in its order: at a thrown item it is a counter (sim::NoteGangDamage), else DealDamage.
        void DealSpellDamage(std::span<const sim::SpellDamage> damage);
        /// [foe-7] The gang's operations on the ground this tick: craters through the cast queue, fires, quenched fires.
        void GangGround(const sim::GangEvents& events);
        void SendFoeThrows(std::span<const sim::FoeThrow> throws);
        /// The foe set that holds `id`: the dungeon's or the gang's (nullptr: none).
        sim::GoblinSet* FoeSetOf(uint16_t id);
        void PveRespawn(uint8_t slot);

        // --- the dragon of the summit tower (engine/docs/design/summit-tower.md "The fight"; ServerBoss.cpp) ---------
        // One boss at the session key `boss`, stepped after the gang in the sim zone that holds the arena (no zone of its
        // own: the rules of the event hold on the arena, wherever its players' zones lie).
        sim::Boss boss;
        sim::BossRules bossRules;
        sim::BossArena bossArena;
        fx::DragonRoute bossRoute;        ///< the ambient dragon's: where it comes from and goes to
        sim::BossView bossSent;           ///< the view the clients have
        bool bossOn = false;
        uint32_t bossDead = 0;            ///< bit: slot of a player who died in the fight and has not come back
        std::vector<glm::ivec3> bossReset;   ///< edited chunks of the arena still to make again
        uint32_t bossRescans = 0, bossRescanTick = 0;   ///< looks again for what changed after the list was made
        uint16_t bossStompZone = 0;       ///< the landing's push on its way: cancelled when the dragon dies first
        struct BossStats {
            uint32_t damage = 0, deaths = 0, rescues = 0, sealMoves = 0, resets = 0, resetChunks = 0, messages = 0;
            uint64_t bytes = 0, steps = 0;
            double stepSeconds = 0.0, stepMax = 0.0;
        } bossStats;
        void StartBoss();
        void PlaceBoss(const sim::BossArena& arena);
        void StepBoss();
        void BossRescue(uint8_t player);
        /// Puts a living player to `feet` as a new life's place, with the health and the protection it has.
        void BossMove(Peer& p, const glm::dvec3& feet);
        /// The player leaves: the next one of its slot takes no part in the fight.
        void BossLeave(uint8_t slot);
        /// The edited chunks of the fight's box, the highest first.
        std::vector<glm::ivec3> BossEditedChunks() const;
        /// Two players of the running fight: their spells spare each other as a party's do.
        bool BossAllies(uint8_t a, uint8_t b) const;
        void BossDeath(uint8_t slot);
        /// Where a player who died in the fight comes back (once): the gallery.
        std::optional<glm::dvec3> BossSpawn(uint8_t slot);
        std::vector<sim::SpellStopper> BossVolumes() const;
        void DealBossDamage(const sim::DamageEvent& event);
        void DriveBossSeal();
        void BeginBossReset();
        void StepBossReset();
        void SendBoss();

        // --- mechanisms and holding ([mech-1], docs/design/mechanisms.md; ServerMechanisms.cpp) ---------------------
        // Order per tick: StepPlayers (PoseMechanisms and PushOutOfMechanisms before each StepPlayer; after it the
        // throw, then the Use edge), RunCasts (a blast's releases before its object events), StepHolds, StepMechanisms.
        std::vector<glm::vec3> holdFeet;                   // HoldEnvFor()'s storage
        uint32_t NetIdOf(scene::Entity entity) const;      // 0 without a NetId
        void BuildYard();                                  // at Start: the playground with SessionConfig::mechanisms, Hollowkeep always
        /// The mechanism's state with its ring's segments still running at `tick` (always the newest), oldest first.
        bool MakeMechanismState(scene::Entity entity, uint32_t tick, MechanismState& out) const;
        void EmitMechanismSpawn(uint32_t netId, scene::Entity entity);
        void EmitMechanismChanges(std::span<const sim::MechanismChange> changes);
        uint32_t LeadOf(PeerId id, const Player& pl) const;   // ceil(RTT / dt) + max(margin, 0) + 2, clamped
        uint32_t UseLead();                                // the largest LeadOf over the joined players
        /// A Use edge (`at`: the state after the input's tick; nullptr when it is no longer kept).
        void PlayerUse(Peer& p, const sim::PlayerInput& in, const sim::PlayerState* at, uint32_t now);
        /// The Cast edge while holding and the edges of the echo window (step order of mechanisms.md "Where it runs"):
        /// true when the edges are consumed (no cast, no use).
        bool HoldEdges(Peer& p, const sim::PlayerInput& in, uint8_t pressed);
        sim::HoldEnv HoldEnvFor();
        void EmitHold(const sim::HoldChange& c);
        /// Ends `p`'s hold for `reason` at the hold pose of its state now (the holder's anchor fix-up).
        void ReleaseHeld(Peer& p, sim::HoldEnd reason, uint16_t yaw, int16_t pitch);
        /// Ends `p`'s hold where the body is now (HolderGone: no fix-up).
        void ReleaseGone(Peer& p);
        /// A release the player did not ask for: its echo window opens.
        void AutoReleased(uint8_t slot);
        void EmitHoldChanges(std::span<const sim::HoldChange> changes);
        void ClearLostHolds();                             // a held entity gone or without scene::Held
        void StepHolds();
        /// The model term of the checks: VolumeHash, a mechanism's MechanismTerm or a held body's HeldTerm mixed in.
        uint64_t CheckModelHash(scene::Entity entity, uint64_t volumeHash) const;

        // --- ropes ([mech-2] session part, mechanisms.md "Ropes with physics"; ServerRopes.cpp) ----------------------
        // Cuts come from a cast (RunCast, a missed ray in ResolveRay), a release (PlayerUse) and StepRopeCuts (before the
        // mechanisms' step): each is a RopeCut, a cut chain's jam a MechanismMove after it.
        std::vector<sim::RopeCutEvent> ropeCutScratch;
        void BuildYardRopes(const sim::RegionTemplate& yard);   // after the yard's mechanisms: loads, then ropes
        uint32_t RopeNetIdOf(scene::Entity rope) const;          // 0 when it is no replicated rope
        bool MakeRopeState(scene::Entity rope, RopeState& out) const;
        void EmitRopeCuts(std::span<const sim::RopeCutEvent> cuts);
        void StepRopeCuts(uint32_t tick);
        /// A Use edge at a cleat (UseTargetKind::Rope): ReleaseRope, its RopeCut.
        sim::UseResult UseRope(scene::Entity rope, uint32_t now);
        void CutRopesOnMissedRay(const sim::ActionRequest& request);   // a cast into the sky still cuts the ropes on its ray
        uint32_t RopeLead() const;                               // UseLead without its statistics: a jam's lead
        void StepWinches(uint32_t tick);                         // [mech-3] crews of the zone's winches (E held), then their segments
        std::vector<sim::MechanismChange> winchScratch;
        // [mech-5] The rope tool (mechanisms.md "The rope tool: [mech-5] as built"): a Rope edge attaches, ties or lets go;
        // every tick before physics a tether reels and pulls (StepTethers). A tether is a rope with a NetId (a spawn with
        // its holder); a tie is the tether's despawn and a new load rope's spawn.
        void PlayerRopeTool(Peer& p, const sim::PlayerInput& input);
        void EndTether(const Peer& p);                           // a leaving peer's tether: destroyed and despawned
        /// [mech-5] Crush damage after the mechanisms' step: sim::FindCrushes over the zone's living players, each a
        /// DealDamage with DamageCause::Crush (no source).
        void CrushPlayers(uint32_t tick);
        void StepTethers();
        void SpawnRope(scene::Entity rope);                      // a NetId, the zone's map, an EntitySpawn
        void DespawnRope(scene::Entity rope);                    // the EntityDespawn of a rope entity already destroyed
        glm::dvec3 HandOf(const Player& pl) const;               // where a holder's tether starts: 0.35 m under the eye
    };
}
