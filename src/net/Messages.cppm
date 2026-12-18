module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

export module vortex.net:messages;

import vortex.voxel;
import vortex.sim;
import :wire;

export namespace vortex::net {

    /// Bumped whenever a message or an event changes its bytes. Part of Hello. 2: stage 4 (inputs,
    /// snapshots, the player tuning in Welcome; ServerStatus retired). 3: Snapshot::marginTick, the
    /// tick length and gravity in Welcome. 4: stage 5 (the owner block's lastCastTick / castRejected).
    /// 5: review of stage 5 (RefuseReason::LogTooLarge). 6: stage 6 (entity events, snapshot bodies,
    /// PlayerButton_Crate). 7: review of stage 6 (EntityWake). 8: stage 7a (chunk sync: WindowUpdate,
    /// WindowAck, ChunkData, ChunkRequest, ModelRequest, BaselineEntity, BaselineEnd; joins start at
    /// Welcome::joinOpSeq; RefuseReason 6 retired; BaselineNear 15 added by the review of 7a before
    /// protocol 8 was ever committed). 9: stage 7b (HashCheck, EntityCheck, EntityListRequest,
    /// EntityList, TerrainAck; ChunkRequest::reason; WindowUpdate::kTerrainMode accepted). 10: review
    /// of stage 7b (a TerrainAck codes the entering cells only, in ForEachEnteringChunk order).
    /// 11: [wp-7] (fight: Welcome fight fields, owner block +7, remote record +1, Roster 21, RoundUpdate 22,
    /// KillNotice 23, CastRejection NoCharge 4 / Dead 5).
    /// 12: [mech-1] (EntityKind::Mechanism, MechanismMove 37, the owner block's lastUseTick / useResult, PlayerButton_Use
    /// 16; EntityHold 41, EntityRelease 42, kObjectHeld, the remote record's holdPitch).
    /// 13: [land-5] (RegionGenerator::Land 2; the region's landHash and landSourceHash in Welcome).
    /// 14: [mag-2] (WorldOpKind MapShape 7 and MapMask 8 on the wire; ZoneStart 38, ZoneCancel 39, CastFx 40;
    /// PlayerInput::spell and PlayerButton_Spell 32; the owner block's magic state +20, the remote record +1, the
    /// roster +1 per player; Attune 24; CastRejection 6-11; Welcome's zone lead and push decays; BaselineEnd's zones).
    /// 15: [mag-8] (SpellGesture 25; CastFx +2 B and its points; the owner block's form cooldowns become mana and spellGap,
    /// -1 B; CastRejection 6 retired, NoMana 12, TooSoon 13, BadGesture 14).
    /// 16: siege (RegionTemplateId::Hollowkeep 2, GameMode::Siege 3, RoundEnd::Held 5; RoundUpdate +6 B: holdSince,
    /// holdTicks).
    /// 17: the status HUD (the owner block's attunement byte becomes burnTicks; the remote record's status byte gains
    /// Leaping in bit 6 and Burning in bit 7); Attune 24 retired; the roster entry loses its attunement byte (6 B).
    /// 18: [world-1] (no token: Hello loses its 16 token bytes, 11 B; RefuseReason 3 retired).
    /// 19: [world-4] (parties: PartyInvite 26, PartyAnswer 27, PartyUpdate 28).
    /// 20: [world-2b] (EventKind::Skip 43: a batch's opSeqs of other clients' events).
    /// 21: [chr-3] (goblins: GoblinStates 29; DamageCause::Goblin 6).
    /// 22: [world-2b2] (DespawnReason::Left 4: a body of a sim zone the client's player left; no tombstone).
    /// 23, 24: retired (separate builds of the changes in 25 used them before they were merged; never reuse).
    /// 25: the kill marker (the owner block's killSeq after hits, +1 B: kSnapshotOwnerBytes 64); [chr-4] (GoblinRecord
    /// +3 B, 22 B: action, actionTicks, maxHealth; the chief's slam is an Impulse zone); [castle-6] (RoundPhase Muster 4,
    /// RoundEnd Broken 6); [castle-7] (SiegeMark 31).
    /// 26: charged casts (magic.md "Charged casts"): PlayerButton_Charge 64 in an input; the owner block's spellCharge
    /// (+1 B: kSnapshotOwnerBytes 65) and PlayerStatus_Charging 128 in its status; the remote record's charge (+1 B:
    /// kSnapshotPlayerBytes 20); CastFx's charge (+1 B, 35 B).
    /// 27: [castle-6] the event on the wire: RoundUpdate's castle tail (flags u8, then for an event 20 B and 3 B per attacker
    /// side: the claim, the tickets, the dome; 23 B without an event), the roster entry's side tag (+1 B, 7 B), SpawnChoice 30
    /// (client -> server, 2 B), CastRejection Held 15, DamageCause Leave 7.
    /// 28: [mech-2] ropes in sessions: EntityKind::Rope 4 (a 35 B rope state after the spawn's 6 B, with [mech-5]'s holder
    /// byte), RopeCut 44 (12 B); [mech-5] rope flags Climb 4 and Tether 8, the mechanism desc's ownerTeam (+1 B, 64 B),
    /// PlayerButton_Rope 128 (kPlayerButtonMask 255).
    /// 29: magic.md "The stream": PlayerInput::spell carries sim::kStreamSpellFlag 128 over the streamed spell while the
    /// Charge level holds a stream (no byte added; a Spell edge never carries it).
    /// 30: Snapshot::Fight::kLeashed 8 in the owner block's fight flags (no byte added), sent with or without a fight.
    ///     RosterEntry::area u8 after the side tag (8 B a player); a server with sim zones sends the Roster in a sandbox too.
    /// 31: fight.md "Open-world PvP": a zone's spared players (4 x u8 after teamMask; ZoneStart 34 / 46 / 44 / 36 B).
    /// 32: spread.md [spread-S2]: the server's fire goes out as MapMask ops with the new map voxel::Map_Burn 16, and the
    ///     Turning table maps more materials (Ignite, Heat, Douse); no byte added.
    /// 33: enemies.md [foe-2] / [foe-3]: GoblinRecord::kind (+1 B, 23 B: sim::FoeKind), sim::GoblinAction 5-11 (the gang's
    ///     wind-ups), FoeThrows 32 (the gang's throws), DamageCause::Gang 9.
    /// 34: traps.md [trap-1]: DamageCause::Trap 8 (KillNotice), MechanismKind Drop 12 and Blade 16 in the mechanism
    ///     spawn (no byte added).
    /// 35: Welcome::maxWindowChunks (+1 B, the last byte): the widest client window the server's zones hold.
    /// 36: magic.md spell 14 (Ice Peaks): DamageCause::Frost 10, the Turning map voxel::Map_Spike 17 (MapCells and MapMask
    ///     ops); no byte added.
    /// 37: puzzles.md [pz-2]: MechanismKind 7-11 in the mechanism spawn, with the puzzle block after its segments (look u8,
    ///     input count u8, 4 B per input of a seal).
    /// 38: puzzles.md [pz-3]: Hello::name (length u8, then its bytes), QuestState 33.
    /// 41: swimming.md [swim-1]: DamageCause::Drown 11 (KillNotice), the owner block's breath after killSeq (+1 B:
    ///     kSnapshotOwnerBytes 66), sim::PlayerFlag_Swimming 8 in a player's flags.
    /// 42: enemies.md [foe-5]: RosterEntry::look u8 after the area tag (9 B a player).
    /// 43: summit-tower.md "The fight": BossStatus 34, DamageCause::Boss 12 (KillNotice).
    /// 46: enemies.md [foe-7]: FoeThrow::id u16 and fate u8 after its life (37 B a throw): a changed item is sent again.
    /// 45: interactions.md [phys-6]: MechanismDesc_Rideable 16 in the mechanism spawn's flags (no byte added).
    /// 49: the joined formats of 43 to 48, which were separate builds.
    /// 50: goblin-mines.md [mine-5]: the look sim::Look_Warden 2 in RosterEntry::look (no byte added).
    inline constexpr uint16_t kProtocolVersion = 50;

    /// @brief First byte of every message. Wire format.
    enum class MessageType : uint8_t {
        Hello = 1,          ///< client -> server, events channel
        Welcome = 2,        ///< server -> client, events channel
        Refuse = 3,         ///< server -> client, events channel; the server then disconnects
        EventBatch = 4,     ///< server -> client, events channel: a run of the opSeq stream
        // 5 was ServerStatus (protocol 1); the snapshot header replaced it. Never reuse it.
        Inputs = 6,         ///< client -> server, state channel (unreliable): the unacknowledged inputs
        Snapshot = 7,       ///< server -> client, state channel (unreliable), even ticks
        // Chunk sync (stage 7a, docs/design/networking.md "Stage 7a plan").
        WindowUpdate = 8,   ///< client -> server, events channel: the client's window
        WindowAck = 9,      ///< server -> client, events channel: the window's modified chunks at asOfOpSeq
        ChunkData = 10,     ///< server -> client, bulk channel: one chunk as of asOfOpSeq
        ChunkRequest = 11,  ///< client -> server, events channel: chunks to send (again)
        ModelRequest = 12,  ///< client -> server, events channel: replicated objects to send
        BaselineEntity = 13,///< server -> client, bulk channel: one replicated entity as of asOfOpSeq
        BaselineEnd = 14,   ///< server -> client, bulk channel: the join's baseline is complete
        BaselineNear = 15,  ///< server -> client, bulk channel: the baseline's entities near the spawn are out (review of 7a)
        // Stage 7b (networking.md "Stage 7b plan" with its amendments).
        TerrainAck = 16,    ///< server -> client, events channel: a terrain-mode window's entering chunks (server terrain mode)
        HashCheck = 17,     ///< server -> client, events channel: chunk hashes at asOfOpSeq, compared in stream order
        EntityCheck = 18,   ///< server -> client, events channel: the replicated objects' count and hashes at asOfOpSeq
        EntityListRequest = 19, ///< client -> server, events channel: an EntityCheck at asOfOpSeq did not match
        EntityList = 20,    ///< server -> client, events channel: every replicated object's NetId and model hash at asOfOpSeq
        // [wp-7] the fight (docs/design/fight.md "Wire"): taken on receipt, not by opSeq.
        Roster = 21,        ///< server -> client, events channel: every player's team, kills and deaths
        RoundUpdate = 22,   ///< server -> client, events channel: the round's phase, score and result
        KillNotice = 23,    ///< server -> client, events channel: one death (the kill feed)
        // 24 was Attune (protocol 14-16: the two elements of the next life). Never reuse it.
        SpellGesture = 25,  ///< [mag-8] client -> server, events channel: the gesture of one input tick's Spell edge
        // [world-4] parties (docs/design/open-world.md "Parties"): taken on receipt, not by opSeq.
        PartyInvite = 26,   ///< client -> server: invite slot S; server -> client: slot S invites you
        PartyAnswer = 27,   ///< client -> server: the answer to slot S's invite
        PartyUpdate = 28,   ///< server -> client, events channel: the own party (leader first; empty: none)
        // [chr-3] the goblins (docs/design/characters.md "Goblins"): taken on receipt, not by opSeq.
        GoblinStates = 29,  ///< server -> client, events channel: the goblins near the receiver
        SpawnChoice = 30,   ///< [castle-6] client -> server, events channel: the spawn point a dead player picked
        SiegeMark = 31,     ///< [castle-7] server -> defender, events channel: one mark of the siege compass (30 is kept for SpawnChoice)
        FoeThrows = 32,     ///< [foe-3] server -> client, events channel: the gang's throws near the receiver (taken on receipt)
        QuestState = 33,    ///< [pz-3] server -> client, events channel: the receiver's quests (taken on receipt)
        BossStatus = 34,    ///< server -> client, events channel: the summit tower's dragon (taken on receipt)
    };

    /// @brief The rendezvous room code (rendezvous.md): 16 bytes that find the server's room and key the punch
    /// proofs. It never travels in Hello, and the server never checks it.
    using RoomCode = std::array<uint8_t, 16>;

    /// @brief Hello{protocolVersion, buildHash, name} (docs/design/networking.md "Transport"; no token since protocol 18).
    struct Hello {
        uint16_t protocolVersion = kProtocolVersion;
        /// net::BuildHash: the generator's golden hash and the material table (shred.md R6).
        uint64_t buildHash = 0;
        /// [pz-3] The name the server keeps the player's quests under (at most sim::kMaxPlayerName bytes). Empty, or one that
        /// is not sim::ValidPlayerName: the progress ends with the connection.
        std::string name;
    };

    enum class RefuseReason : uint8_t {
        Protocol = 1,     ///< another protocol version
        Build = 2,        ///< another generator or material table
        // 3 was Token (protocol 1-17: a wrong session token). Never reuse it.
        Full = 4,         ///< no free slot
        Malformed = 5,    ///< a message that does not decode
        // 6 was LogTooLarge (protocol 5-7: joins received the whole event log). Never reuse it.
    };
    const char* ToString(RefuseReason reason);

    struct Refuse {
        RefuseReason reason = RefuseReason::Malformed;
    };

    /// @brief One probe chunk: pristine generator output, never an edited chunk.
    struct ProbeHash {
        glm::ivec3 chunk{0};
        uint64_t hash = 0;
        friend bool operator==(const ProbeHash&, const ProbeHash&) = default;
    };

    /**
     * @brief The server's answer to a valid Hello. Followed on the same channel by the live stream
     * from `joinOpSeq + 1` on; what was made before reaches the joiner as chunk data and the entity
     * baseline (stage 7a; until protocol 7 the whole event log came instead).
     */
    struct Welcome {
        uint8_t slot = 0;
        uint32_t tick = 0;                ///< The server's tick when it answered.
        sim::RegionDesc region;
        glm::dvec3 spawn{0.0};            ///< Where this client's player starts (the template's spawn point; feet).
        /// The session's movement and cast tuning: the client steps its prediction with these, never
        /// with its own (a client checks sim::IsValid).
        sim::PlayerTuning player;
        /// The session's tick length and gravity (raw float bits): every predicted step depends on
        /// them, so a client builds its simulation with these (Client::MakeSimulationConfig) and
        /// refuses one with others (review of stage 4).
        float tickSeconds = 1.0f / 60.0f;
        glm::vec3 gravity{0.0f, -9.81f, 0.0f};
        /// The stream position the joiner starts after (J): no event at or before it is ever sent to it.
        uint32_t joinOpSeq = 0;
        std::vector<ProbeHash> probes;    ///< Hashes of pristine chunks chosen from the seed (ProbeChunks).
        /// [mag-2] The zone lead in ticks (u8 after the fight fields, at most 60): a ZoneStart made at T_run starts at
        /// T_run + zoneLeadTicks (magic.md "Why zones, and why the lead").
        uint8_t zoneLeadTicks = 24;
        static constexpr uint8_t kMaxZoneLeadTicks = 60;
        /// The widest client window (chunks) the server's zones hold (net::MaxClientWindowChunks; u8 after the zone lead,
        /// protocol 35): a client takes min(its own, this). 0: no limit (a fixed server window). Even, at most
        /// kMaxClientWindowChunks.
        uint8_t maxWindowChunks = 0;
        /// [wp-7] The fight fields (7 B after the probes; fight.md "Wire"): mode, maxHealth, maxCharges,
        /// chargeTicks, respawnTicks. A sandbox session sends mode 0, max charges 0.
        struct Fight {
            sim::GameMode mode = sim::GameMode::Sandbox;
            uint8_t maxHealth = 100;
            uint8_t maxCharges = 0;
            uint16_t chargeTicks = 0;
            uint16_t respawnTicks = 0;
            friend bool operator==(const Fight&, const Fight&) = default;
        } fight;
    };
    using WelcomeFight = Welcome::Fight;

    /// @brief A run of consecutive events, opSeq `firstOpSeq`, `firstOpSeq + 1`, ... made on server
    /// tick `tick`. Header 11 bytes (type, opSeq, tick, count).
    struct EventBatch {
        uint32_t firstOpSeq = 0;
        uint32_t tick = 0;
        std::vector<Event> events;
    };
    inline constexpr size_t kEventBatchHeaderBytes = 11;
    /// Events a decoder accepts in one batch.
    inline constexpr uint32_t kMaxBatchEvents = 65535;

    /// Inputs a decoder accepts in one InputBatch (a client sends at most ClientSettings::maxInputsPerPacket, 16).
    inline constexpr uint32_t kMaxBatchInputs = 32;
    /// Bytes of one input on the wire (moveX, moveZ, yaw, pitch, buttons, spell) and of the batch header (type, first
    /// tick, count).
    inline constexpr size_t kInputBytes = 8;
    inline constexpr size_t kInputBatchHeaderBytes = 6;

    /**
     * @brief The inputs of consecutive ticks `firstTick`, `firstTick + 1`, ... (docs/design/networking.md
     * "Time and ticks": every packet carries the inputs the server has not acknowledged, at most 16).
     * Each input's `tick` is set by the decoder.
     */
    struct InputBatch {
        uint32_t firstTick = 0;
        std::vector<sim::PlayerInput> inputs;
    };

    /// @brief Another player as a snapshot shows it (interpolated by the client, drawn in the past).
    struct RemotePlayer {
        uint8_t slot = 0;
        glm::vec3 position{0.0f};         ///< feet
        uint16_t yaw = 0;                 ///< of its last input
        uint8_t flags = 0;                ///< sim::PlayerFlag
        /// [wp-7] bits 0-6 health (at most 127), bit 7 dead. A sandbox session sends 100.
        uint8_t fight = 100;
        static constexpr uint8_t kDeadBit = 0x80;
        /// [mech-1] sim::HoldPitch of its last input (-64..64): other clients pose what it holds.
        int8_t holdPitch = 0;
        /// [mag-2] bits 0-3 sim::PlayerState::status & 15 (Rooted, Pinned, Chilled, Lifted), bits 4-5 the element of its
        /// last Spell edge (the hands' colour), bit 6 Leaping (sim::PlayerStatus_Leaping), bit 7 Burning (server only).
        uint8_t statusBits = 0;
        static constexpr uint8_t kStatusMask = 0x0F, kElementShift = 4, kLeapingBit = 0x40, kBurningBit = 0x80;
        /// Protocol 26: the ticks its Charge button has been held (sim::PlayerState::spellCharge, at most 255) while it
        /// charges a spell (sim::PlayerStatus_Charging); 0 when it does not charge.
        uint8_t charge = 0;
        bool Charging() const { return charge != 0; }
        friend bool operator==(const RemotePlayer&, const RemotePlayer&) = default;
    };

    /// @brief An awake replicated body in a snapshot (stage 6; 31 bytes: netId, position as raw
    /// floats, rotation as 4 x int16 / 32767, velocity as 3 x int16 in 1/256 m/s, flags).
    struct BodySample {
        uint32_t netId = 0;
        glm::vec3 position{0.0f};         ///< the body's shape origin (= model origin), world metres
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 velocity{0.0f};
        uint8_t flags = kBodyAwake;
        static constexpr uint8_t kBodyAwake = 1;
    };
    /// @brief The rotation and velocity a client gets for a BodySample (what the quantisation leaves).
    glm::quat QuantizeRotation(const glm::quat& q);

    /// @brief Why the server did not run a player's cast (Snapshot owner block). Wire format.
    enum class CastRejection : uint8_t {
        None = 0,       ///< queued (it runs when the cast queue reaches it) or run
        Cooldown = 1,   ///< the cooldown at the input's tick had not run out
        Missed = 2,     ///< the ray from the eye met no terrain within PlayerTuning::castRange (cast at dequeue)
        Outside = 3,    ///< the hit is outside the play bounds or the window's rows (sim::CastFitsRegion)
        NoCharge = 4,   ///< [wp-7] no cast charge left at the input's tick (fight.md "Rules")
        Dead = 5,       ///< [wp-7] the player was dead at the input's tick
        // [mag-2] spells (magic.md "Wire values").
        // 6 was FormCooling (protocol 14: the form cooldowns, replaced by mana in [mag-8]). Never reuse it.
        NotAttuned = 7,       ///< the spell's element is not one of the caster's two, or the spell is not built
        TooMuchConjured = 8,  ///< the region holds the most conjured voxels
        TooManyZones = 9,     ///< the region's or the caster's live or pending zones are at their cap
        TooMuchFire = 10,     ///< reserved for spread's fire cap (nothing emits it yet)
        NearSpawn = 11,       ///< an op or a zone of the spell meets an enemy spawn area
        // [mag-8] casting (magic.md "Casting: mana, gestures and projectiles").
        NoMana = 12,          ///< the spell cost more than the caster's mana at T_run
        TooSoon = 13,         ///< inside the gap after the caster's last spell
        BadGesture = 14,      ///< no longer sent: the server fits every gesture (sim::FitGesture)
        // [castle-6] Hollowkeep's event (castle-siege.md "Phases").
        Held = 15,            ///< the point is inside the held castle box (Open: everyone; Muster: the attackers)
    };
    inline constexpr uint8_t kMaxCastRejection = 15;
    /// The retired rejection value a decoder refuses.
    inline constexpr uint8_t kRetiredCastRejection = 6;
    const char* ToString(CastRejection rejection);
    /// @brief The rejection a snapshot reports for a refusal of the rules seam (values are equal; [wp-6]).
    CastRejection RejectionOf(sim::ActionRefusal refusal);
    /// @brief The rejection a snapshot reports for a spell's refusal: NotBuilt -> NotAttuned; Missed and Rooted -> Missed
    /// (a Dash with no own move); Outside as a blast's; the others by name.
    CastRejection RejectionOf(sim::SpellRefusal refusal);

    /// `Snapshot::inputMargin` before the server has had an input from this client.
    inline constexpr int16_t kNoInputMargin = -32768;
    /// Header (type, tick, lastOpSeq, ackInputTick, marginTick, inputMargin, owner flag, player
    /// count, body count), owner state, one other player and one body, in bytes.
    inline constexpr size_t kSnapshotHeaderBytes = 22;
    inline constexpr size_t kSnapshotOwnerBytes = 66;
    inline constexpr size_t kSnapshotPlayerBytes = 20;
    inline constexpr size_t kSnapshotBodyBytes = 31;
    /// A snapshot is at most this large (networking.md "Entity replication": 1200 B hold about 36
    /// bodies after the players); bodies that do not fit wait for a later one (priority).
    inline constexpr size_t kSnapshotBudgetBytes = 1200;

    /**
     * @brief The state channel down, on even ticks (docs/design/networking.md "Player movement"): the
     * server's tick, the event stream position at that tick, what the server has of this client's
     * inputs, the owner's own state (unquantised) and every other player.
     */
    struct Snapshot {
        uint32_t tick = 0;                ///< The tick just simulated: `owner` is the state after it.
        /// The last event the server had made by the end of `tick` (opSeqAtTick): a client compares
        /// `owner` with its prediction only once it has applied the events up to here.
        uint32_t lastOpSeq = 0;
        uint32_t ackInputTick = 0;        ///< The newest input tick the server has of this client (0 = none).
        /// The input `inputMargin` is about: the newest input of the packet with the newest inputs
        /// that arrived so far, dropped ones included (an input 16 or more ticks early is dropped and
        /// never acknowledged, but its margin is what the clock must hear; review of stage 4).
        uint32_t marginTick = 0;
        /// How many ticks before it was needed the input of `marginTick` arrived (negative: late);
        /// kNoInputMargin before the first input. Drives the client's clock.
        int16_t inputMargin = kNoInputMargin;
        bool hasOwner = false;
        sim::PlayerState owner;
        /// Owner block (stage 5): the input tick of the newest cast edge the server took from this
        /// player (0 = none yet) and, if it was not run, why. A cast still queued is None.
        uint32_t lastCastTick = 0;
        CastRejection castRejected = CastRejection::None;
        /// [wp-7] The owner's fight (7 B after castRejected; fight.md "Wire"). `chargeTicks` and `respawnTicks`
        /// are ticks left (255 at most).
        struct Fight {
            uint8_t health = 100;
            uint8_t charges = 0;
            uint8_t chargeTicks = 0;      ///< until the next charge (0 = full)
            uint8_t flags = 0;
            uint8_t respawnTicks = 0;     ///< dead: until the respawn
            uint8_t lifeSeq = 0;          ///< +1 per spawn: a new value is a respawn (never a correction)
            uint8_t hits = 0;             ///< damage events this player dealt to enemies, wrapping (hit marker)
            uint8_t killSeq = 0;          ///< kills this player made (a credited enemy player or a goblin), wrapping (kill marker)
            uint8_t breath = 255;         ///< sim::Breath::Share: 255 full, 0 none left (swimming.md "Breath")
            /// kLeashed (protocol 30): the zone leash held this player at its zone's edge within the last second (no new zone
            /// fitted the store budget): the HUD says why the player stops there.
            static constexpr uint8_t kDead = 1, kProtected = 2, kSpectator = 4, kLeashed = 8;
            friend bool operator==(const Fight&, const Fight&) = default;
        } fight;
        /// [mech-1] The input tick of the newest Use edge the server took from this player (0 = none) and its result.
        uint32_t lastUseTick = 0;
        sim::UseResult useResult = sim::UseResult::None;
        /// [mag-2] After useResult, 20 B: the owner's push (i16 x 3), status, slowQ, slowLeft, rootLeft, pinLeft,
        /// ccGuardLeft, dashLeft (u8 each) and dashDir (i8 x 2) travel in `owner` (the client restores them before a
        /// replay); then [mag-8]'s mana (u16, 1/60 mana, at most kMaxMana) and spellGap (u8: ticks until a Spell edge is
        /// captured again; for the HUD and the client's own Dash, never a correction) and burnTicks (u8: the ticks of
        /// Burning left, 0 none, at most 255; server only, for the HUD); protocol 26: `owner.spellCharge` (u8) last.
        uint16_t mana = 0;
        uint8_t spellGap = 0;
        static constexpr uint16_t kMaxMana = 6000;
        uint8_t burnTicks = 0;
        std::vector<RemotePlayer> others;
        /// Awake replicated bodies, by the server's priority for this client (stage 6). At most 255.
        std::vector<BodySample> bodies;
    };

    using OwnerFight = Snapshot::Fight;

    /// @brief [mech-1] A mechanism's term of the entity checks: its newest segment, its flags and its model offset.
    uint64_t MechanismTerm(const scene::MechanismSegment& newest, uint8_t flags, const glm::ivec3& modelOffset);
    /// @brief [mech-1] A held body's term of the entity checks: who holds it, its relative yaw and since when.
    uint64_t HeldTerm(uint8_t holder, uint16_t relYaw, uint32_t since);
    /// @brief [mech-2] A rope's term of the entity checks (a rope has no model): its anchor, its flags, whether and when it
    /// was cut, and a tether's holder. Not its length (a tether's changes every tick) and not its load (gone on the server
    /// once despawned, still named on a client).
    uint64_t RopeTerm(const scene::Rope& rope);

    // --- the fight ([wp-7], docs/design/fight.md "Wire") -------------------------------------------

    /// Most players a Roster holds.
    inline constexpr uint32_t kMaxRosterPlayers = 64;
    struct RosterEntry {
        uint8_t slot = 0;
        sim::TeamId team = 0;             ///< 0 (sandbox), 1 or 2
        uint16_t kills = 0, deaths = 0;
        uint8_t side = 0;                 ///< [castle-6] the castle event's side tag (0 = not in the event)
        /// The player's shared area (protocol 30; open-world.md "Shared areas"): equal tags share a sim zone and see each other's
        /// changes; 0 on a server without sim zones (everybody shares one). Tags are numbered afresh in each Roster.
        uint8_t area = 0;
        sim::PlayerLook look = sim::Look_Mage;   ///< [foe-5] what its finished quests changed on its figure (protocol 42)
        friend bool operator==(const RosterEntry&, const RosterEntry&) = default;
    };
    /// @brief Every joined player's team, kills, deaths and event side and shared area and look (slot ascending; count u8, 9 B each since protocol 42).
    struct Roster {
        std::vector<RosterEntry> players;
        friend bool operator==(const Roster&, const Roster&) = default;
    };
    /// @brief The round (22 B with the type byte): sent on every change and to a joiner.
    struct RoundUpdate {
        sim::GameMode mode = sim::GameMode::Sandbox;
        sim::RoundPhase phase = sim::RoundPhase::Warmup;
        uint32_t phaseEndTick = 0;
        std::array<uint16_t, 2> score{};
        uint16_t scoreLimit = 0;
        uint8_t winner = 0;               ///< 0 none, 1, 2, sim::kDraw
        sim::RoundEnd end = sim::RoundEnd::None;
        bool overtime = false;
        /// Siege: the tick the attackers' unbroken hold of the sanctum began (sim::Round::holdSince; 0 = none) and the
        /// hold that wins (FightRules::holdTicks). The HUD counts the hold from its own tick estimate.
        uint32_t holdSince = 0;
        uint16_t holdTicks = 0;
        /// [castle-6] Hollowkeep's event (protocol 27): a flags byte, and while kEvent is set the claim, the tickets and the
        /// dome (sim::CastleEventView).
        sim::CastleEventView castle;
        friend bool operator==(const RoundUpdate&, const RoundUpdate&) = default;
    };
    /// Without an event; with one: kRoundUpdateCastleBytes + kRoundUpdateSideBytes per attacker side.
    inline constexpr size_t kRoundUpdateBytes = 23;
    inline constexpr size_t kRoundUpdateCastleBytes = 43;
    inline constexpr size_t kRoundUpdateSideBytes = 3;
    /// @brief [castle-6] The spawn point a dead player picks (2 B): 0 the default, k the side's point k - 1 (a defender's
    /// D1-D4, an attacker's A1-A5). The server checks it at the respawn against the side's held points.
    struct SpawnChoice {
        uint8_t point = 0;
        friend bool operator==(const SpawnChoice&, const SpawnChoice&) = default;
    };
    inline constexpr uint8_t kMaxSpawnChoice = 9;
    inline constexpr size_t kSpawnChoiceBytes = 2;
    std::vector<uint8_t> Encode(const SpawnChoice& m);
    /// @brief Refuses a point over kMaxSpawnChoice.
    bool Decode(std::span<const uint8_t> bytes, SpawnChoice& out);
    /// @brief One death (9 B with the type byte). `victim` is a slot, `killer` slot + 1 (0 = none).
    struct KillNotice {
        uint32_t tick = 0;
        uint8_t victim = 0;
        uint8_t killer = 0;
        sim::DamageCause cause = sim::DamageCause::Blast;
        uint8_t flags = 0;
        static constexpr uint8_t kCredited = 1;
        friend bool operator==(const KillNotice&, const KillNotice&) = default;
    };
    inline constexpr size_t kKillNoticeBytes = 9;

    /// @brief [castle-7] One mark of the siege compass (castle-siege.md "Siege compass (defenders)"): its slot (0-31), what
    /// (Clear removes the slot's mark), where (world x, z in quarter metres) and its flags.
    struct SiegeMark {
        uint8_t mark = 0;
        sim::SiegeMarkKind kind = sim::SiegeMarkKind::Clear;
        uint8_t place = 0;
        uint8_t count = 0;
        int16_t x = 0, z = 0;
        uint8_t flags = 0;
        static constexpr uint8_t kFresh = 1, kSticky = 2;
        friend bool operator==(const SiegeMark&, const SiegeMark&) = default;
    };
    inline constexpr size_t kSiegeMarkBytes = 10;

    /// @brief [world-4] An invite (2 B): the other player's slot.
    struct PartyInvite {
        uint8_t slot = 0;
        friend bool operator==(const PartyInvite&, const PartyInvite&) = default;
    };
    /// @brief [world-4] The answer to the invite of `slot` (3 B).
    struct PartyAnswer {
        uint8_t slot = 0;
        bool accept = false;
        friend bool operator==(const PartyAnswer&, const PartyAnswer&) = default;
    };
    /// @brief [world-4] The receiver's party: its members' slots, the leader first (count u8, at most
    /// sim::kMaxPartySize; 0 = no party).
    struct PartyUpdate {
        std::vector<uint8_t> members;
        friend bool operator==(const PartyUpdate&, const PartyUpdate&) = default;
    };

    /// @brief [pz-3] Every quest the receiver has progress in, by id (count u8, then id u8, step u8, flags u8 each; at most
    /// sim::kMaxQuests: 98 B).
    struct QuestState {
        std::vector<sim::QuestState> quests;
        friend bool operator==(const QuestState&, const QuestState&) = default;
    };
    std::vector<uint8_t> Encode(const QuestState& m);
    bool Decode(std::span<const uint8_t> bytes, QuestState& out);

    std::vector<uint8_t> Encode(const PartyInvite& m);
    std::vector<uint8_t> Encode(const PartyAnswer& m);
    std::vector<uint8_t> Encode(const PartyUpdate& m);
    bool Decode(std::span<const uint8_t> bytes, PartyInvite& out);
    bool Decode(std::span<const uint8_t> bytes, PartyAnswer& out);
    bool Decode(std::span<const uint8_t> bytes, PartyUpdate& out);

    std::vector<uint8_t> Encode(const Roster& m);
    std::vector<uint8_t> Encode(const RoundUpdate& m);
    std::vector<uint8_t> Encode(const KillNotice& m);
    std::vector<uint8_t> Encode(const SiegeMark& m);
    /// @brief Refuses more than kMaxRosterPlayers, a team over 2, duplicate slots.
    bool Decode(std::span<const uint8_t> bytes, Roster& out);

    // --- magic ([mag-2], docs/design/magic.md "Wire values") --------------------------------------


    /// @brief [mag-8] The gesture of the Spell edge in the input of `inputTick` (8 B + 12 B per point with the type byte):
    /// inputTick u32, kind u8, form u8 (0-3 forced, sim::kAutoForm), count u8, then each point i32 x 3 (q). Sent once,
    /// reliably, with that input; the server pairs them by the tick (magic.md "Casting: mana, gestures and projectiles").
    struct SpellGesture {
        uint32_t inputTick = 0;
        sim::SpellGesture gesture;
        friend bool operator==(const SpellGesture&, const SpellGesture&) = default;
    };
    inline constexpr size_t kSpellGestureHeaderBytes = 8;
    std::vector<uint8_t> Encode(const SpellGesture& m);
    /// @brief Refuses a kind over 3, a form over sim::kAutoForm, more than sim::kMaxGesturePoints points.
    bool Decode(std::span<const uint8_t> bytes, SpellGesture& out);
    /// @brief Refuses a mode over 3, a phase over 4, a winner not 0, 1, 2 or 255, an end over 6, overtime over 1, unknown castle
    /// flags, more than sim::kMaxCastleSides sides.
    bool Decode(std::span<const uint8_t> bytes, RoundUpdate& out);
    /// @brief Refuses a cause of 0 or over sim::kMaxDamageCause (10), flags over 1, a killer that is the victim.
    bool Decode(std::span<const uint8_t> bytes, KillNotice& out);
    bool Decode(std::span<const uint8_t> bytes, SiegeMark& out);

    // --- goblins ([chr-3], docs/design/characters.md "Goblins") ---------------------------------

    /// @brief One goblin as the server stepped it (23 B): id u16, feet as 3 x i32 in 1/256 m, yaw u8 (1/256 turn),
    /// health u8, flags u8 (bits 0-2 sim::GoblinState, bit 3 chief, bit 4 moving, bit 5 gone), attackSeq u8, hitSeq u8,
    /// action u8 (sim::GoblinAction), actionTicks u8 (ticks left in the action's phase, at most 255), maxHealth u8,
    /// kind u8 ([foe-2] sim::FoeKind: a goblin, the chief or a gang member).
    struct GoblinRecord {
        uint16_t id = 0;
        glm::vec3 feet{0.0f};             ///< quantised to 1/256 m by the encoding
        uint8_t yaw = 0;                  ///< 1/256 turn, as sim::YawRadians' turn
        uint8_t health = 0;               ///< [foe-1] in units of ceil(maxHealth / 255) health (2 for the chief's 360)
        uint8_t flags = 0;
        uint8_t attackSeq = 0, hitSeq = 0;
        uint8_t action = 0;               ///< sim::GoblinAction
        uint8_t actionTicks = 0;
        uint8_t maxHealth = 0;            ///< in the same units as `health`
        uint8_t kind = 0;                 ///< [foe-2] sim::FoeKind
        static constexpr uint8_t kStateMask = 0x07, kChief = 0x08, kMoving = 0x10, kGone = 0x20;
        friend bool operator==(const GoblinRecord&, const GoblinRecord&) = default;
    };
    inline constexpr size_t kGoblinRecordBytes = 23;
    inline constexpr size_t kMaxGoblinRecords = 32;
    /// @brief The goblins near the receiver at `tick` (6 B with the type byte + 23 B per goblin): tick u32, count u8.
    struct GoblinStates {
        uint32_t tick = 0;
        std::vector<GoblinRecord> goblins;
        friend bool operator==(const GoblinStates&, const GoblinStates&) = default;
    };
    inline constexpr size_t kGoblinStatesHeaderBytes = 6;
    std::vector<uint8_t> Encode(const GoblinStates& m);
    /// @brief Refuses more than kMaxGoblinRecords, an id of 0, a state over sim::kMaxGoblinState, flag bits over 5, an
    /// action over sim::kMaxGoblinAction, a kind over sim::kMaxFoeKind.
    bool Decode(std::span<const uint8_t> bytes, GoblinStates& out);

    /// @brief [foe-3] The gang's throws of one server tick near the receiver (enemies.md "[foe-2]: the foe framework and party scaling"): 2 B header with
    /// the type byte, then 34 B a throw: foe u16, item u8 (sim::GangItem), from and to as 3 x i32 in 1/256 m, launchTick
    /// u32, flight u8 (landTick - launchTick), lifeTicks u16. The client draws the arc for the flight and the ring until
    /// the area's end.
    struct FoeThrows {
        std::vector<sim::FoeThrow> throws;
        friend bool operator==(const FoeThrows&, const FoeThrows&) = default;
    };
    inline constexpr size_t kFoeThrowBytes = 37;
    inline constexpr size_t kMaxFoeThrows = 16;
    std::vector<uint8_t> Encode(const FoeThrows& m);
    /// @brief Refuses more than kMaxFoeThrows, a foe of 0, an item of 0 or over sim::kMaxGangItem, a flight of 0,
    /// an id that names no item, a fate over sim::kMaxThrowFate.
    bool Decode(std::span<const uint8_t> bytes, FoeThrows& out);

    /// @brief The fight with the summit tower's dragon (summit-tower.md "The fight"), sent when the view changes and at a join:
    /// type u8, state u8, flags u8 (bits 0-1 phase, 2 sealed, 3 direction -1), place u8, start u32, end u32, angle f32,
    /// health i16, maxHealth i16, attack kind u8 (21 B); with an attack its start u32, hit and end as u16 after it, from and to
    /// as 3 x f32 (32 B); in Fire the 8 islands' burn ticks (32 B); in Fall and Return `at` as 3 x f32 (12 B). In the other
    /// states a client has zeros there.
    struct BossStatus {
        sim::BossView view;
        friend bool operator==(const BossStatus&, const BossStatus&) = default;
    };
    inline constexpr size_t kBossStatusBytes = 21;
    std::vector<uint8_t> Encode(const BossStatus& m);
    /// @brief Refuses a state, a place, a phase or an attack out of range, flag bits over 3, a negative health or one over the
    /// most, and numbers that are not finite.
    bool Decode(std::span<const uint8_t> bytes, BossStatus& out);

    // --- chunk sync (stage 7a) -------------------------------------------------------------------

    /// Largest client window a decoder accepts per axis, and the chunk coordinates it accepts.
    inline constexpr int32_t kMaxClientWindowChunks = 128;
    inline constexpr int32_t kMaxSyncChunkCoordinate = 1 << 24;
    /// Most coordinates / NetIds in one ChunkRequest / ModelRequest.
    inline constexpr uint32_t kMaxChunkRequest = 256;
    inline constexpr uint32_t kMaxModelRequest = 64;

    /// @brief The client's window (a box of chunks), numbered 1, 2, ... per client. Every chunk of
    /// the window that was not in the previous one (all of them with `kReset` or for the first) is
    /// "entering": the server says which of them are modified (WindowAck) and sends those.
    struct WindowUpdate {
        uint32_t windowSeq = 0;
        uint8_t flags = 0;
        glm::ivec3 minChunk{0};
        glm::ivec3 size{0};
        static constexpr uint8_t kReset = 1;          ///< every chunk of this window counts as entering
        /// Server terrain mode (stage 7b): this client does not generate the server's terrain; every
        /// entering chunk is described by a TerrainAck (uniform inline, the others as ChunkData).
        /// Sticky: a peer that sent it once must send it on every later update.
        static constexpr uint8_t kTerrainMode = 2;
    };
    inline constexpr size_t kWindowUpdateBytes = 24;

    /// @brief The server's answer to WindowUpdate `windowSeq`: `modified` (over the update's box,
    /// VoxelMask order: x fastest, then y, then z) has a bit for every entering chunk the server's
    /// modified map holds at `asOfOpSeq`; it will come as ChunkData. An entering chunk without a bit
    /// is pristine at `asOfOpSeq` (the client's generator makes it).
    struct WindowAck {
        uint32_t windowSeq = 0;
        uint32_t asOfOpSeq = 0;
        voxel::VoxelMask modified;
    };

    /// @brief One chunk as it was after event `asOfOpSeq` (World::EncodeChunkAt bytes), encoded when
    /// the server dequeued it.
    struct ChunkData {
        glm::ivec3 chunk{0};
        uint32_t asOfOpSeq = 0;
        std::vector<uint8_t> rle;
    };
    inline constexpr size_t kChunkDataHeaderBytes = 17;

    /// @brief Why chunks are asked for (stage 7b). Wire format.
    enum class ChunkRequestReason : uint8_t {
        Sync = 0,       ///< the ring no longer covered the chunk's base, or a slot freed for an Unsynced one (7a)
        Repair = 1,     ///< a HashCheck found the chunk different from the server's (7b)
    };
    inline constexpr uint8_t kMaxChunkRequestReason = 1;

    struct ChunkRequest {
        std::vector<glm::ivec3> chunks;     ///< 1..kMaxChunkRequest
        ChunkRequestReason reason = ChunkRequestReason::Sync;
    };
    struct ModelRequest {
        std::vector<uint32_t> netIds;       ///< 1..kMaxModelRequest, none 0
    };

    /// @brief A replicated entity of a joiner's baseline (or a ModelRequest's answer) as it was after
    /// event `asOfOpSeq` on server tick `tick`: an EntitySpawn (a light, or an object; a resting object
    /// carries its exact EntityRest pose and zero velocity, `restTick` its rest's tick).
    struct BaselineEntity {
        uint32_t asOfOpSeq = 0;
        uint32_t tick = 0;
        uint32_t restTick = kAwake;
        EntitySpawn spawn;
        static constexpr uint32_t kAwake = 0xFFFFFFFFu;
    };
    /// Most zones a BaselineEnd carries (the server's cap of live or pending zones).
    inline constexpr uint32_t kMaxBaselineZones = 32;
    /// @brief The join's baseline is complete: `count` BaselineEntity messages were sent before it. [mag-2] `zones`
    /// are the zones live or pending at `asOfOpSeq` (u8 count, each a ZoneStart body without its kind byte).
    struct BaselineEnd {
        uint32_t asOfOpSeq = 0;
        uint32_t count = 0;
        std::vector<sim::Zone> zones;
    };
    /// @brief The join's baseline entities within ServerSettings::baselineNearMetres of the spawn are
    /// sent (`count` BaselineEntity messages so far): the joiner's start gate may open (9 bytes).
    struct BaselineNear {
        uint32_t asOfOpSeq = 0;
        uint32_t count = 0;
    };

    // --- checks and server terrain mode (stage 7b) ------------------------------------------------

    /// @brief What a TerrainAck says about one cell of the window (wire format).
    enum class TerrainCode : uint8_t {
        NotInAck = 0,     ///< not entering with this update, or outside the server's window (never edited: generated here)
        Data = 1,         ///< the server holds it Dense (visible or modified): ChunkData follows on bulk, installed as content (InstallMode::Content: shown, not an edit)
        Uniform = 2,      ///< every voxel has the run's id (0 = air) as of asOfOpSeq
        HiddenData = 3,   ///< the server holds it Packed (hidden, unmodified): ChunkData follows, installed packed (amendment 1)
    };
    inline constexpr uint8_t kMaxTerrainCode = 3;
    /// @brief `count` consecutive entering cells (ForEachEnteringChunk order) with one code.
    struct TerrainRun {
        uint32_t count = 0;               ///< at least 1
        TerrainCode code = TerrainCode::NotInAck;
        uint8_t id = 0;                   ///< Uniform only
        friend bool operator==(const TerrainRun&, const TerrainRun&) = default;
    };
    /// @brief The answer to a terrain-mode WindowUpdate (stage 7b, server terrain mode): one code per
    /// cell that entered with the update (all of its box for the first update, a reset or a new size;
    /// else the cells outside the previous window), in ForEachEnteringChunk order, as runs. On the wire
    /// the runs follow their total (LEB128, at most the box's cells): review of stage 7b, protocol 10 -
    /// a window step's ack is about its 4224 entering cells, not the 101 376 of the box.
    struct TerrainAck {
        uint32_t windowSeq = 0;
        uint32_t asOfOpSeq = 0;
        glm::ivec3 size{0};
        std::vector<TerrainRun> runs;
    };

    /// Most entries a HashCheck holds.
    inline constexpr uint32_t kMaxHashCheckEntries = 32;
    /// @brief One chunk of a HashCheck: the server's ChunkHash of it after event asOfOpSeq.
    struct HashCheckEntry {
        glm::ivec3 chunk{0};
        uint64_t hash = 0;
        bool pristine = false;            ///< not in the server's modified map: the client's generator made it
        friend bool operator==(const HashCheckEntry&, const HashCheckEntry&) = default;
    };
    /// @brief Chunk hashes after event `asOfOpSeq` (C), sent right after the events up to C: the
    /// client compares them in stream order (applied == C) for its current chunks whose base is at
    /// or below C, and asks for the ones that differ (ChunkRequest reason Repair).
    struct HashCheck {
        uint32_t asOfOpSeq = 0;
        std::vector<HashCheckEntry> entries;   ///< 1..kMaxHashCheckEntries
    };
    inline constexpr size_t kHashCheckHeaderBytes = 6;
    inline constexpr size_t kHashCheckEntryBytes = 21;

    /// @brief The replicated objects after event `asOfOpSeq` (C), in stream order like HashCheck:
    /// how many, the xor of their NetIds and the xor of HashMix64(netId, VolumeHash(model)) (a plain
    /// xor of model hashes would cancel for any two crates). Lights are not counted.
    struct EntityCheck {
        uint32_t asOfOpSeq = 0;
        uint32_t count = 0;
        uint32_t idXor = 0;
        uint64_t modelXor = 0;
        friend bool operator==(const EntityCheck&, const EntityCheck&) = default;
    };
    inline constexpr size_t kEntityCheckBytes = 21;
    /// @brief One object's term of EntityCheck::modelXor.
    uint64_t EntityModelTerm(uint32_t netId, uint64_t modelHash);

    /// @brief A client's EntityCheck at `asOfOpSeq` did not match: send the list (merged while one is owed).
    struct EntityListRequest {
        uint32_t asOfOpSeq = 0;
    };
    inline constexpr size_t kEntityListRequestBytes = 5;

    /// Most entries an EntityList holds.
    inline constexpr uint32_t kMaxEntityList = 16384;
    struct EntityListEntry {
        uint32_t netId = 0;
        uint64_t modelHash = 0;           ///< VolumeHash of its model
        friend bool operator==(const EntityListEntry&, const EntityListEntry&) = default;
    };
    /// @brief Every replicated object after event `asOfOpSeq` (Q), NetId order, sent right after the
    /// events up to Q (amendment 2: ids and models, not bodies; the client asks for the bodies it
    /// lacks or holds with another model, and drops the ones the list does not have).
    struct EntityList {
        uint32_t asOfOpSeq = 0;
        std::vector<EntityListEntry> entries;
    };
    inline constexpr size_t kEntityListHeaderBytes = 9;
    inline constexpr size_t kEntityListEntryBytes = 12;

    std::vector<uint8_t> Encode(const TerrainAck& m);
    std::vector<uint8_t> Encode(const HashCheck& m);
    std::vector<uint8_t> Encode(const EntityCheck& m);
    std::vector<uint8_t> Encode(const EntityListRequest& m);
    std::vector<uint8_t> Encode(const EntityList& m);
    /// @brief Refuses a size outside 1..kMaxClientWindowChunks, a run of 0, an unknown code, runs that
    /// do not add up to the box exactly (short or long).
    bool Decode(std::span<const uint8_t> bytes, TerrainAck& out);
    /// @brief Refuses a count of 0 or over kMaxHashCheckEntries, unknown flag bits, coordinates
    /// beyond kMaxSyncChunkCoordinate.
    bool Decode(std::span<const uint8_t> bytes, HashCheck& out);
    bool Decode(std::span<const uint8_t> bytes, EntityCheck& out);
    bool Decode(std::span<const uint8_t> bytes, EntityListRequest& out);
    /// @brief Refuses more than kMaxEntityList entries, a NetId of 0, NetIds not strictly ascending.
    bool Decode(std::span<const uint8_t> bytes, EntityList& out);

    /// @brief True if `bytes` is a valid EncodeChunk stream (kind, uniform id, runs adding up).
    bool IsValidChunkStream(std::span<const uint8_t> bytes);

    std::vector<uint8_t> Encode(const WindowUpdate& m);
    std::vector<uint8_t> Encode(const WindowAck& m);
    std::vector<uint8_t> Encode(const ChunkData& m);
    std::vector<uint8_t> Encode(const ChunkRequest& m);
    std::vector<uint8_t> Encode(const ModelRequest& m);
    std::vector<uint8_t> Encode(const BaselineEntity& m);
    std::vector<uint8_t> Encode(const BaselineEnd& m);
    std::vector<uint8_t> Encode(const BaselineNear& m);
    /// @brief Refuses a size of 0 or over kMaxClientWindowChunks, coordinates beyond
    /// kMaxSyncChunkCoordinate, flags other than kReset and kTerrainMode.
    bool Decode(std::span<const uint8_t> bytes, WindowUpdate& out);
    /// @brief Refuses runs that do not add up to the box.
    bool Decode(std::span<const uint8_t> bytes, WindowAck& out);
    /// @brief Refuses a chunk body that is not a valid codec stream.
    bool Decode(std::span<const uint8_t> bytes, ChunkData& out);
    bool Decode(std::span<const uint8_t> bytes, ChunkRequest& out);
    bool Decode(std::span<const uint8_t> bytes, ModelRequest& out);
    /// @brief Refuses an event that is not an EntitySpawn with a NetId, or a model over the batch budget.
    bool Decode(std::span<const uint8_t> bytes, BaselineEntity& out);
    bool Decode(std::span<const uint8_t> bytes, BaselineEnd& out);
    bool Decode(std::span<const uint8_t> bytes, BaselineNear& out);

    std::vector<uint8_t> Encode(const Hello& m);
    std::vector<uint8_t> Encode(const Refuse& m);
    std::vector<uint8_t> Encode(const Welcome& m);
    std::vector<uint8_t> Encode(const InputBatch& m);
    std::vector<uint8_t> Encode(const Snapshot& m);
    /// @brief A batch whose events are already encoded (WriteEvent bytes, concatenated): the
    /// server encodes each event once, when it is made.
    std::vector<uint8_t> EncodeBatch(uint32_t firstOpSeq, uint32_t tick, uint32_t count, std::span<const uint8_t> eventBytes);
    std::vector<uint8_t> Encode(const EventBatch& m);

    /// @brief The type byte, or nothing for an empty message.
    std::optional<MessageType> PeekType(std::span<const uint8_t> bytes);
    /// @brief The protocol version of a Hello of any protocol (the version follows the type byte in every one), so a
    /// Hello of another layout is refused `Protocol`, not `Malformed`.
    std::optional<uint16_t> PeekHelloProtocol(std::span<const uint8_t> bytes);
    /// @brief Each decoder checks the type byte, every field and that nothing is left over. An
    /// EventBatch decodes at most kMaxMaskVoxels of masks in all.
    bool Decode(std::span<const uint8_t> bytes, Hello& out);
    bool Decode(std::span<const uint8_t> bytes, Refuse& out);
    bool Decode(std::span<const uint8_t> bytes, Welcome& out);
    bool Decode(std::span<const uint8_t> bytes, EventBatch& out);
    /// @brief At most kMaxBatchInputs inputs, at least one.
    bool Decode(std::span<const uint8_t> bytes, InputBatch& out);
    /// @brief Refuses non-finite positions and velocities.
    bool Decode(std::span<const uint8_t> bytes, Snapshot& out);
}
