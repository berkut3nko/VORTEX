module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <span>
#include <utility>
#include <vector>

export module vortex.sim:cast;

import vortex.voxel;
import :simulation;
import :worldop;
import :blast;
import :zones;
import :player;
import :rules;
import :spell;
import :gesture;
import :propagate;
import :knit;

export namespace vortex::sim {

    // --- the cast pipeline (docs/design/magic.md "The cast pipeline") ----------------------------
    //  CastSpell plans a spell on the simulation as it is at T_run, checks the spawn guard and the
    //  caps, and only then applies it: a refused cast changes nothing. Follow-ups (bands, a Punch's
    //  blow, the zone ticks) and the expiries of conjured matter run in RunScheduled on their ticks.
    //  Voxel changes are integer WorldOps and zones are integers; the hit tests on players and
    //  bodies are server decisions and use floats.

    /// @brief Why a spell was refused. A refusal keeps the gap spent and costs no mana.
    enum class SpellRefusal : uint8_t {
        None = 0,
        NotBuilt,          ///< not a spell of the table, or not built
        TooSoon,           ///< inside the gap after the caster's last spell
        NotAttuned,        ///< the element is not one of the caster's two
        Missed,            ///< no hit within the range (or a Dash with no horizontal aim)
        Outside,           ///< the hit is outside the operator's walls
        TooMuchConjured,   ///< the region holds kMaxConjuredPerRegion conjured voxels
        TooManyZones,      ///< the region's or the caster's live or pending zones are at their cap
        NearSpawn,         ///< an op box or a zone box meets an enemy spawn area
        Rooted,            ///< a Dash while the caster is rooted or pinned
        NoMana,            ///< the cost is over the caster's mana at T_run
        BadGesture,        ///< no longer given (FitGesture fits every gesture); kept for its wire value
        Held,              ///< an op box or a zone box meets a held box (CastContext::held: the castle event's held box)
    };
    const char* ToString(SpellRefusal refusal);

    /// @brief Something that is not a player and stops a spell's projectile (magic.md "Enemies stop spells"): a goblin. A
    /// large foe has several with one id, one after the other: a spell's hit counts once for the id.
    struct SpellStopper {
        uint16_t goblin = 0;                  ///< the goblin's id (1..)
        glm::vec3 feet{0.0f};
        float radius = 0.35f, height = 1.1f;  ///< its capsule
        /// A flying foe's way: t ticks later its feet are at feet + velocity * t + turn * t * t. A projectile with a speed
        /// meets it where both are at one tick, so a shot at it is led as a throw is. Both 0: it stands.
        glm::vec3 velocity{0.0f}, turn{0.0f};
    };

    /// @brief One captured cast of a spell.
    struct SpellCast {
        uint8_t player = 0;                   ///< slot + 1; 0 = a script (no player)
        TeamId team = kNoTeam;
        SpellId spell = 0;
        uint32_t inputTick = 0;
        glm::dvec3 eye{0.0};                  ///< metres: the eye at the input's tick
        glm::vec3 dir{0.0f, 0.0f, -1.0f};     ///< the look direction
        /// The caster's state: a Dash starts its move in it (StartDash). Null where the caster's own
        /// step starts the dash at the cast edge, or for a script with no player.
        PlayerState* casterState = nullptr;
        /// The gesture of the cast (no points: a tap along `dir`). The server fits it to its limits (FitGesture).
        SpellGesture gesture;
        /// The charge (CastPermille of the spell and the ticks the Charge button was held before the Spell edge: the
        /// overcharge at 2 s for a spell that overcharges): the spell is cast as ChargedDef(table, spell, chargePermille).
        /// 1000: a tap, except on a charge curve (the Fireball, [foe-1]), where a tap is CastPermille(table, spell, 0) (400)
        /// and 1000 lies between the points of 48 and 60 ticks held.
        uint16_t chargePermille = 1000;
        /// A pulse of a stream (magic.md "The stream"): cast as StreamedSpell(def) from the hands along the aim, with no gap.
        bool stream = false;
        /// The caster's party (any nonzero id; 0 none): a target of the same party is a friend and never stops a spell.
        uint8_t party = 0;
        /// Open-world PvP (FightRules::pvp, fight.md "Open-world PvP"): a caster of no team is an enemy of every other
        /// player of no team outside its party (Hostile; its Enemies zones act on them).
        bool pvp = false;
        /// Goblins (or other enemies that are not players) a projectile meets: they stop it as an enemy player does.
        std::span<const SpellStopper> stoppers;
    };

    /// @brief A cauldron's pour (castle-siege.md "Other interactions"): a Pitchfall of no player for `team`, tapped straight
    /// down from 0.25 m over `pourFrom` (the murder hole's top, world metres) at `inputTick`; it costs no mana.
    SpellCast CauldronCast(const glm::vec3& pourFrom, TeamId team, uint32_t inputTick);

    /// @brief A living player at the tick of the call: the server's hit tests and damage use it.
    struct SpellTarget {
        uint8_t player = 0;                   ///< slot + 1
        TeamId team = kNoTeam;
        glm::vec3 feet{0.0f};
        uint8_t party = 0;                    ///< SpellCast::party of this player (0 none)
    };
    /// @brief Damage for the caller to apply through its damage path.
    struct SpellDamage {
        uint8_t player = 0;                   ///< slot + 1
        uint16_t amount = 0;
        uint8_t source = 0;                   ///< the caster (slot + 1; 0 a script)
        SpellId spell = 0;
        uint8_t cause = 1;                    ///< a sim::DamageCause: Blast (1), or Lava (3) for the hazard scan's slag
        uint16_t goblin = 0;                  ///< a goblin's id (then `player` is 0): [foe-1] any spell's damage to a goblin
    };
    /// @brief A team's spawn area: the voxel box [min, max) (magic.md "Readability rules" 10).
    struct SpawnArea {
        TeamId team = kNoTeam;
        glm::ivec3 min{0}, max{0};
    };
    /// @brief A caster's mana and its gap. The mana is `mana` at `manaTick` (the last cast's tick), plus the regeneration
    /// since (ManaAt: a delay, a ramp, then SpellTable::manaPerTick a tick), up to the pool: a new caster is full.
    struct CasterState {
        uint16_t mana = 0xFFFF;
        uint32_t manaTick = 0;
        uint32_t spellReadyTick = 0;          ///< no Spell edge is captured before this tick (the gap)
        /// [foe-1] The cast rate in server time (SpellTable::castBurst): the theoretical arrival tick of the next capture
        /// (a cell rate rule). A capture at server tick T needs T + (castBurst - 1) * spellGapTicks >= rateTick.
        uint32_t rateTick = 0;
        /// The stream (StreamPulseDue): it runs from `streamStart` while the hold lasts; `dry` once a pulse found too little
        /// mana, until the hold ends.
        uint32_t streamStart = 0;
        bool streaming = false;
        bool dry = false;
    };
    /// @brief Who started a zone (server state, never in the zone).
    struct ZoneOwner {
        TeamId casterTeam = kNoTeam;
        uint8_t caster = 0;                   ///< slot + 1; 0 a script
        bool dispellable = false;             ///< a kind that lasts (Updraft's Lift, a Chill, a rune): a Punch ends it
        bool rune = false;                    ///< a Rune Trap's rune: the trigger test in RunScheduled reads it
        glm::ivec3 runeFloor{0};              ///< the voxel the rune lies on: when it turns to air, the rune breaks
        uint16_t chargePermille = 1000;       ///< the cast's charge: a rune's burst is as strong as its cast
        /// Ice Peaks: the spikes' middle columns. A live zone with peaks frosts the players and goblins in it (RunScheduled);
        /// once no cell of them holds frost ice, the zone ends.
        std::vector<glm::ivec3> peaks;
    };

    enum class ScheduledKind : uint8_t {
        Band = 0,       ///< a band of conjured matter: its MapMask, less the cells players and bodies take at its tick
        ZoneTick = 1,   ///< a zone's start tick: its damage and its body impulses
        Blow = 2,       ///< a Punch's blast at the fist point
        Shatter = 3,    ///< the Shatter flood in `op.sphere` (its radius) at the zone tick: one MapMask(Shatter)
        Op = 4,         ///< an op planned at T_run, applied on its arrival (recorded under `owner` when `hasOwner`)
        Bore = 5,       ///< a bore planned at T_run (`site`), carved with its island search on its arrival
        Hit = 6,        ///< a projectile's direct damage to `target` on its arrival
        Splash = 7,     ///< `damage` to the enemies within `op.sphere` (its centre and radius, q) on its arrival
        Scorch = 8,     ///< `damage` to the enemies whose feet lie in `op.shape` (a box, a cylinder or a capsule), and the spell's Burning
        /// One step of Firestorm Sweep's front: `damage` and the spell's Burning to the enemies whose quantised feet lie in the
        /// front's slab (`op.shape`: a capsule's a-b along the sweep, its radius across, `halfHeightQ` over the ground row a.y,
        /// `belowQ` under it) and that no earlier step of the same `sweep` hit.
        Sweep = 9,
    };
    /// @brief A follow-up, run by RunScheduled in (tick, seq) order.
    struct ScheduledAction {
        uint32_t tick = 0;
        uint32_t seq = 0;
        ScheduledKind kind = ScheduledKind::Band;
        uint32_t owner = 0;                   ///< Band: the registry owner
        bool hasOwner = true;                 ///< Op: record the op under `owner`
        WorldOp op;                           ///< Band: its MapMask; Blow: its CarveSphere
        uint16_t zoneId = 0;                  ///< ZoneTick
        uint16_t damage = 0;                  ///< ZoneTick: to the targets inside the zone at its tick
        SpellId spell = 0;
        TeamId casterTeam = kNoTeam;
        uint8_t caster = 0;
        bool hasHitVoxel = false;             ///< Blow: the fist met terrain at `hitVoxel` (the absorb rule reads it)
        glm::ivec3 hitVoxel{0};
        uint16_t burnTicks = 0;               ///< Splash: Burning on each enemy it meets (the Fireball's)
        BlastSite site;                       ///< Bore
        uint8_t target = 0;                   ///< Hit: slot + 1
        uint32_t sweep = 0;                   ///< Sweep: the cast's id in CastContext::sweepHits
        uint16_t belowQ = 0;                  ///< Sweep: the slab reaches this far under its ground row
        bool lastStep = false;                ///< Sweep: the front's last step (its hit list goes)
    };

    /// @brief A player on fire (server only): Burning deals SpellTable::burnHpPerSecond until `untilTick`.
    struct Burning {
        uint32_t untilTick = 0;
        uint8_t source = 0;                   ///< the caster (slot + 1; 0 a script)
        TeamId sourceTeam = kNoTeam;
        SpellId spell = 0;
    };

    /// @brief A frosted player or goblin (server only; magic.md "Frost"): it stays frosted until `untilTick` (refreshed while it
    /// stands in a live Ice Peaks zone), takes SpellTable::frostHpPerSecond from `firstTick` + frostDelayTicks, and thaws at
    /// once when it burns.
    struct Frost {
        uint32_t firstTick = 0;
        uint32_t untilTick = 0;
        uint8_t source = 0;                   ///< the caster (slot + 1; 0 a script)
        TeamId sourceTeam = kNoTeam;
        SpellId spell = 0;
    };

    /// @brief The server-only state of spells, owned by whoever casts (the offline game, a server).
    struct CastContext {
        KnitRegistry registry;
        StructureCredit structure;
        std::vector<ScheduledAction> schedule;          ///< sorted by (tick, seq)
        uint32_t nextSeq = 1;
        uint16_t nextZoneId = 1;                        ///< wraps to 1, never 0
        std::map<uint16_t, ZoneOwner> zoneOwners;
        std::map<uint8_t, CasterState> casters;
        std::vector<SpawnArea> spawns;
        /// Voxel boxes [min, max) no op box or zone box of a cast may meet (SpellRefusal::Held): the server sets them for
        /// each cast of a player its castle event holds (castle-siege.md "Phases"); empty otherwise.
        std::vector<std::pair<glm::ivec3, glm::ivec3>> held;
        OperatorWalls walls;                            ///< WindowWalls offline; a server's play bounds
        PlayerTuning tuning;                            ///< the capsule, the eye height and castRange
        uint32_t maxZones = 32;                         ///< live or pending in the region
        uint32_t maxZonesPerPlayer = 4;                 ///< live or pending per player (not for scripts)
        uint32_t hotUntil = 0;                          ///< the hazard scan runs up to this tick (slag, pitch or hot metal may lie until then)
        std::map<uint8_t, Burning> burning;             ///< by player (slot + 1); ends at its tick or when the player is not a target
        /// [foe-1] Goblins on fire, by goblin id: Burning reaches goblins as players (one at a time, the latest wins); ends at
        /// its tick or when the goblin is not a target (dead).
        std::map<uint16_t, Burning> goblinBurning;
        std::map<uint8_t, Frost> frost;                 ///< by player (slot + 1); ends at its tick, when it burns or is not a target
        std::map<uint16_t, Frost> goblinFrost;          ///< by goblin id, as `frost`
        /// Firestorm Sweep: the players (slot + 1) each moving front has hit, by its id, until its last step.
        std::map<uint32_t, std::vector<uint8_t>> sweepHits;
        std::map<uint32_t, std::vector<uint16_t>> sweepGoblinHits;   ///< [foe-1] the same for goblins, by goblin id
        uint32_t nextSweepId = 1;
    };

    /// @brief Counters of one cast (logged; `visits` and `chunksRead` are charged as work).
    struct SpellStats {
        uint32_t visits = 0;
        uint32_t chunksRead = 0;
        uint32_t planned = 0;                 ///< conjured voxels planned (Barricade Wave, the ice of Frost)
        uint32_t ops = 0;                     ///< ops applied now and scheduled
        uint32_t bytes = 0;                   ///< wire bytes of the ops, the zone starts, the cancels and the cast's fx
        uint32_t path = 0;                    ///< operator `Path` cells (Updraft: the rise; Dash: the kept steps; Shatter Spike: the paid voxels)
        uint32_t front = 0;                   ///< operator `Front` cells (Updraft: the column's top; Barricade Wave: the strip)
        uint32_t boreSlices = 0;              ///< Shatter Spike: the slices the bore paid for
        uint32_t released = 0;                ///< Detach operations of the bore's island search
        uint32_t dashSteps = 0;               ///< Dash: path steps the trace kept
        uint32_t drawnLengthQ = 0;            ///< a drawn shape: its length after the 1.5-10 m rule (q)
        uint32_t steps = 0;                   ///< Rising Spire's stairs: the steps
        uint8_t riseShape = 0;                ///< a RiseKind: what Rising Spire made
        uint32_t sockets = 0;                 ///< Rebar Lance: the sockets bored (pegs set)
        uint32_t arcTicks = 0;                ///< a Flow spell: the ticks of its arc to the hit
        uint32_t heated = 0;                  ///< Thermal: voxels its Heat op will turn (the Fireball: its sphere's)
        uint8_t stoppedPlayer = 0;            ///< the enemy player (slot + 1) whose capsule stopped the projectile (0 none)
        uint16_t stoppedGoblin = 0;           ///< the goblin that stopped it (0 none)
        uint32_t pierced = 0;                 ///< a Pierce bore: the enemies (players and goblins) on its line that took its hit
    };

    struct CastSpellResult {
        SpellRefusal refusal = SpellRefusal::None;
        uint32_t runTick = 0;                 ///< T_run
        uint32_t zoneTick = 0;                ///< T_z = T_run + max(the flight, the zone lead)
        uint8_t flightTicks = 0;              ///< the projectile's flight: its effects land at T_run + flightTicks
        uint16_t manaCost = 0;                ///< charged at T_run (1/60 mana); 0 for a script
        uint16_t chargePermille = 1000;       ///< the scale it ran at (SpellCast::chargePermille; presentation)
        /// The gesture's points for CastFx when the spell drew a shape along them (else empty).
        std::vector<glm::ivec3> drawnPointsQ;
        glm::ivec3 hitQ{0};                   ///< the hit (Punch: the fist point; Dash: the path's end), q
        uint8_t face = 0;                     ///< the hit face: axis * 2 + (sign < 0)
        bool dashStarted = false;             ///< the caster's own move (a Dash, a Meteor Leap) started in SpellCast::casterState
        std::vector<BlastResult> groups;      ///< ops applied now (no flight), one group each, in order
        std::vector<Zone> zonesStarted;
        std::vector<std::pair<uint16_t, uint32_t>> zonesCancelled;   ///< (zoneId, endTick)
        std::vector<SpellDamage> damage;
        SpellStats stats;
        CastWork work;
        double ms = 0.0;                      ///< wall time, logged only
    };

    struct ScheduledResult {
        std::vector<BlastResult> groups;      ///< bands, blows and expiries applied, then the site checks that ran
        std::vector<SpellDamage> damage;
        uint32_t sitesRun = 0;
        uint32_t bodiesPushed = 0;
        std::vector<Zone> zonesStarted;                                  ///< a rune's burst: its Root and Chill
        std::vector<std::pair<uint16_t, uint32_t>> zonesCancelled;       ///< (zoneId, endTick): a rune that burst or broke
        std::vector<std::pair<uint16_t, uint8_t>> runeBursts;            ///< (the rune's zoneId, the player under it)
        uint32_t runesBroken = 0;
        uint32_t hazardHits = 0;              ///< the hazard scan's damage entries (Burning included)
    };

    /// @brief What Rising Spire's Rise gesture makes (magic.md "Casting: mana, gestures and projectiles").
    enum class RiseKind : uint8_t { None = 0, Stairs = 1, Bridge = 2, Pillar = 3 };
    struct RiseShape {
        RiseKind kind = RiseKind::None;
        uint32_t lengthQ = 0;                 ///< the stairs' or the deck's length along its slope (q), at most drawMaxQ
        uint32_t steps = 0;                   ///< the stairs' steps
        uint32_t horizontalQ = 0;             ///< a bridge: the deck's horizontal extent from S toward E (q)
    };
    /**
     * @brief The shape of a Rise gesture from its first point S to its last point E, from the points only: stairs when E
     * is stairsMinRiseQ or more above S (ceil(rise / stepRise) steps of stepRun, cut to drawMaxQ along their slope);
     * a bridge when E is within bridgeLevelQ of S's height and bridgeMinQ or more away horizontally (the deck cut to
     * drawMaxQ along its slope); else the pillar at S. None for a spell that draws no rise, another gesture or fewer
     * than 2 points. RiseShapeOn decides with the world.
     */
    RiseShape RiseShapeOf(const SpellTable& table, SpellId spell, const SpellGesture& gesture);
    /**
     * @brief The shape CastSpell builds for a Rise (magic.md "Longer walls and sloped bridges"): RiseShapeOf, then
     * - a bridge whose end has no solid voxel within bridgeEndQ is the pillar;
     * - stairs or the pillar become a sloped bridge when E is bridgeMinQ or more away horizontally, the slope is the
     *   stairs' (stepRise / stepRun) or flatter, S-E is drawMaxQ or shorter, both ends lie within bridgeEndQ of a solid voxel, and the ground under
     *   the straight S-E line has a gap: a sample (every metre, the ends left out) with no solid voxel from 1.5 m over
     *   the line down to bridgeDipQ under the lower end. A voxel outside `walls` or not loaded counts as solid.
     * Integer only. `visits` and `chunksRead` (optional) count the voxels and chunks read.
     */
    RiseShape RiseShapeOn(const voxel::World& world, const OperatorWalls& walls, const SpellTable& table, SpellId spell,
                          const SpellGesture& gesture, uint32_t* visits = nullptr, uint32_t* chunksRead = nullptr);

    /// @brief The zone lead's start tick of a cast at `runTick`.
    uint32_t ZoneStartTick(const SpellTable& table, uint32_t runTick);

    /**
     * @brief The capture checks of a cast at `tick` (changes nothing): NotBuilt, TooSoon (the gap). Every
     * element is open to every caster (the owner's decision of 2026-11-27); NotAttuned is no longer given. On None the caller calls
     * TakeCapture (the gap is never given back).
     */
    SpellRefusal CheckCapture(const CastContext& ctx, const SpellTable& table, const SpellCast& cast, uint32_t tick);
    /// @brief CheckCapture, and TooSoon when the cast rate in server time (SpellTable::castBurst) is spent at `serverTick`.
    SpellRefusal CheckCapture(const CastContext& ctx, const SpellTable& table, const SpellCast& cast, uint32_t tick, uint32_t serverTick);
    /// @brief Starts the gap of a capture at `tick`: no Spell edge is captured before tick + spellGapTicks.
    void TakeCapture(CastContext& ctx, const SpellTable& table, const SpellCast& cast, uint32_t tick);
    /// @brief TakeCapture, and spends one cast of the rate at `serverTick` (the server: its own tick; offline the same tick).
    void TakeCapture(CastContext& ctx, const SpellTable& table, const SpellCast& cast, uint32_t tick, uint32_t serverTick);

    // --- mana (magic.md "Casting: mana, gestures and projectiles"): server only, offline the same code ---

    /// @brief The caster's mana at `tick` (tick >= its manaTick): its mana, nothing more for manaRegenDelayTicks after
    /// manaTick, then a rate that rises in a straight line to manaPerTick over manaRampTicks, then manaPerTick; at most
    /// the pool ([foe-1], enemies.md "[foe-1]: the chief, the damage rule, the mana delay"). A closed form in integers: no per-tick state.
    uint16_t ManaAt(const SpellTable& table, const CasterState& caster, uint32_t tick);
    /// @brief The ticks of the regeneration delay left at `tick` (0 once it ended or with a full pool): the HUD dims the
    /// refill part of the mana bar while it lasts.
    uint32_t ManaDelayLeft(const SpellTable& table, const CasterState& caster, uint32_t tick);
    /**
     * @brief The stream rule (magic.md "The stream"), called once a tick for each living caster after its step: true when
     * a pulse of `spell` is due at `tick`. The stream runs while `held` (the Charge level) names a spell with a stream
     * (PourDef::streamPeriodTicks); a pulse is due on its first tick and every streamPeriodTicks after it while the
     * caster has the pulse's mana. Too little mana makes the stream dry until the hold ends. Integers only.
     */
    bool StreamPulseDue(CastContext& ctx, const SpellTable& table, uint8_t player, bool held, SpellId spell, uint32_t tick);
    /// @brief A full pool from `tick` on (a spawn, a respawn).
    void RefillMana(const SpellTable& table, CasterState& caster, uint32_t tick);
    /// @brief The length of the shape a Line draws for `spell` (q): the gesture's path within the spell's
    /// [drawMinQ, drawMaxQ]; 0 when the spell draws no line or the gesture is not a Line of two points or more.
    uint32_t DrawnLengthQ(const SpellTable& table, SpellId spell, const SpellGesture& gesture);
    /// @brief The mana a cast costs (1/60 mana): a drawn shape drawBaseMana + drawManaPerMetre per metre of
    /// DrawnLengthQ (rounded down), or of a Rise's stairs or bridge (RiseShapeOf: points only; SpellManaCostOn decides as the server), else the spell's tap cost. The charge and the overcharge do not change it.
    uint32_t SpellManaCost(const SpellTable& table, SpellId spell, const SpellGesture& gesture);
    /// @brief SpellManaCost of a cast at `chargePermille` (CastPermille): on a charge curve (the Fireball) the curve's cost
    /// at that charge; else SpellManaCost (the charge does not change it). The server charges this.
    uint32_t SpellManaCostAt(const SpellTable& table, SpellId spell, const SpellGesture& gesture, uint16_t chargePermille);
    /// @brief SpellManaCost with a Rise's shape from RiseShapeOn (what the server charges; the HUD's price).
    uint32_t SpellManaCostOn(const voxel::World& world, const OperatorWalls& walls, const SpellTable& table, SpellId spell,
                             const SpellGesture& gesture);

    /**
     * @brief Fits a gesture's points to the server's limits instead of refusing them (gesture-free): a kind or form
     * byte out of range makes a plain tap (no points); a form that is not `spell`'s is made the spell's (the spell
     * casts at the release point); the first kMaxGesturePoints are kept, each pulled in along its line from `eyeQ` to
     * gestureReachQ at most, and the path is cut at gesturePathQ. Steps and points in the air are kept. Integers only.
     */
    void FitGesture(const SpellTable& table, SpellId spell, const glm::ivec3& eyeQ, SpellGesture& gesture);

    /**
     * @brief The projectile's flight in ticks from `fromQ` to `toQ` (q) at `speedMs`:
     * ceil(dist * 60 / speed), dist the floored quantised distance (horizontal only for `horizontal`), at most
     * maxFlightTicks; 0 for a speed of 0.
     */
    uint8_t FlightTicks(const SpellTable& table, const glm::ivec3& fromQ, const glm::ivec3& toQ, uint32_t speedMs, bool horizontal = false);

    /// @brief The next zone id of the context's counter that no zone in `zones` and no owner holds (0 when none is
    /// free): a zone that is not a spell's (a goblin chief's slam) takes its id from the same counter.
    uint16_t TakeFreeZoneId(CastContext& ctx, const ZoneSet& zones);

    /**
     * @brief Casts a spell at T_run = `simulation.Tick()`: fits its gesture, plans it, checks the spawn guard,
     * the caps and the caster's mana (charged then; a script pays none), then applies what lands now and schedules
     * what lands later (docs/design/magic.md "The cast pipeline", "Casting: mana, gestures and projectiles").
     * @details The projectile: every effect lands at T_run + flightTicks (FlightTicks from the eye to the hit at the
     * form's speed; none for Punch and Dash) and every zone starts at max(that, T_run + the lead). A gesture is
     * first fitted (FitGesture; no gesture is refused). A Line draws Barricade Wave (a knit wall drawHeight high and
     * 2 x drawHalfWidthQ thick on the ground under the line, or hanging under the line where it has no ground) and Flash Freeze (an
     * ice strip, floe over water, Root and Chill in a capsule from its first to its last point) along the polyline
     * cut to [drawMinQ, drawMaxQ]; segment s lands at its distance along the line at lineSpeedMs after the flight to
     * the first point. A Line points Punch's shove along its last segment. Any other spell with points casts at
     * the release point (a Dash keeps its look).
     * @details Updraft: a Lift y-cylinder over the Plume column from the air cell in front of the
     * hit, everyone. Dash: StartDash in `cast.casterState`, a capsule trace of the path from the
     * feet (at most dashRangeQ, stopped before the first step that meets a collider), an Impulse
     * capsule along it for enemies. Punch: the fist point (the first terrain or enemy capsule within
     * fistRangeQ of the eye, else that far out), a blow at T_z, a Shove capsule for enemies at T_z,
     * and the dispel of enemy dispellable zones live at T_z whose centre (a capsule's segment, a
     * cylinder's axis) is within dispelRadiusQ of the fist, an ally Release of the Shove's capsule and the Shatter flood
     * round the fist at T_z. Shatter Spike: a Pierce bore (its island search and load check run on its arrival, paid from the structure credit, or
     * now on the cast's work when it has no flight), a Rime capsule from the hit to the bore's end (Thaw at its lifetime), a Chill round the hit; a
     * direct hit on an enemy in front of the terrain bores nothing. Flash Freeze: a Burst disc; water under the hit
     * becomes a floe slab (FreezeWater over a y-cylinder, two voxels deep), the disc's Path cells over dry ground an
     * ice film (Freeze); Root, then Chill over the disc. Ice Peaks: frost spikes round the aim's floor (Map_Spike; no
     * collider), and a Chill zone over them that the server's Frost reads (RunScheduled) until the spikes are gone. Molten Pour and Rune Trap: the integer arc (TraceArc; a lob to a gesture's release
     * point, else launched along the aim) gives the hit and the flight. Molten Pour: the Flow operator; slag over its
     * Fall skin cells and its pool, lowest key first (fillCap), Set into knit setDelayTicks after the landing, a splash
     * round the landing; the hazard scan burns while slag lies. Rune Trap: the single seed's fall gives the landing; a
     * Rune zone on its floor, armed armTicks after the cast; the caster's older rune ends now. Rising Spire: the
     * Plume filled with knit in bands, ledges on the caster's side (a floor hit), a Lift over the column whose
     * floor each band waits for (the band timing rule), ending a lead after the last band; a Rise gesture makes
     * stairs or a bridge instead (RiseShapeOn). Rebar Lance: two level bores a socketSpacing apart up the face and one
     * knit band over both sockets and their pegs, a Root at the hit; a direct hit on an enemy bores nothing.
     * Meteor Leap: the launch of LeapPushOf along `dir` from the feet under the eye (StartLeap in `cast.casterState` when
     * one is given; else the Spell edge's step already started it and the eye is after that step), traced with TraceArc
     * to its landing (the floor under the cell it meets), then at max(the landing tick, T_run + the lead) an Impulse
     * and a Pin y-cylinder round the landing for enemies, its damage with the Pin, and the Shatter flood there.
     * Thermal (pitch expires with Unknit after lifetimeTicks, or with SimulationConfig::spread burns out by the fire rule
     * and lights timber; Heat's metal cools after heatLifetimeTicks): Pitchfall, a lob as Molten Pour, pitch over the Fall and Run skin cells and the
     * pool, Heat over the support voxels they touch that Heat changes, a splash round the landing. Wildfire: the full
     * Plume (a Rise gesture: from S up to E's height), pitch over its Rise and Run skin cells and the Front cells that
     * are skin or join it, Heat on what they touch, a scorch over the plume's box on the arrival. The Fireball (spell 9): a projectile at its own speedMs to the first face, body or enemy; on its arrival a Heat sphere of heatRadiusQ, then a
     * blow (a blast of blowRadiusQ and blowPower) at the point, then a splash of splashDamage and Burning round it. Firestorm Sweep (no projectile): a front
     * drawHalfWidthQ each side of its path starts sweepStartQ in front of the feet along the aim's horizontal direction
     * (a Line: along the polyline from its first point, cut to [drawMinQ, drawMaxQ]) at T_run + the lead and moves
     * drawMaxQ in steps of sweepStepQ at sweepSpeedMs; each step lays a band of pitch on the ground it crosses up to the
     * next step (Unknit lifetimeTicks after it lands) and Heat on its Contact, and runs a Sweep hit test; two Shove
     * capsules, one per half of the path, start as the front reaches each half's middle.
     * Barricade Wave: a Burst strip extruded into knit bands at their ticks; no band cell
     * in a player's capsule grown by one voxel, a rigid body's box or a spawn area (a cell in an
     * enemy's refuses the cast). Work: operator visits and chunks read, and every op now or
     * scheduled, charged at T_run.
     * Enemies stop spells (magic.md "Enemies stop spells", the owner's revision of 2026-12-04): a Flow, Plume or Burst
     * spell, or the Fireball, that flies a projectile at a point (not a drawn shape, not Firestorm Sweep, Punch, Dash or Meteor Leap) lands
     * at the first enemy capsule its path meets (its straight ray, or Flow's arc tick by tick): the hit is the point on
     * that capsule and the operator seeds on the ground under it (at most 4 m down; the hit's voxel when none). A Pierce
     * bore passes through enemies: each enemy capsule on its line from the eye to the bore's end takes directDamage once.
     * An enemy: a target that is not the caster, of a team (never kNoTeam), not of the caster's team and
     * not of its party, or a stopper. The charge: the spell is cast as ChargedSpell(def, chargePermille).
     * Zones that act on players are placed in feet space: the membership test reads the quantised
     * feet, so an aim line is moved down by the eye height.
     * @param targets The living players at T_run.
     */
    CastSpellResult CastSpell(Simulation& simulation, const SpellTable& table, const SpellCast& cast, CastContext& ctx,
                              std::span<const SpellTarget> targets);

    /**
     * @brief The follow-ups due at `tick` in (tick, seq) order, the runes (one whose floor voxel turned to air or holds a
     * film over it breaks;
     * the first target of the rune's teams whose feet lie in it bursts it: the rune ends at `tick`, Root and Chill round it
     * and the damage start a lead later, an ice band on the floor's skin lands then), the hazard scan (every hazardTicks
     * while slag, pitch or hot metal may lie: the strongest of pitch and a Hot id within two voxels of a capsule, and
     * Burning, at most hazardCapHpPerSecond in all), then the registry's expiries, the site
     * checks on the structure credit (it refills once per call: call it once per tick, after the
     * players' step of that tick) and the pruning of ended zones. A blow's island search is not
     * known at T_run: its work is paid from the structure credit.
     * @param targets The living players at `tick`.
     * @param goblins [foe-1] The living goblins at `tick` (GoblinStoppers): they are enemies of every caster and take each
     * spell's own damage as a player in the same place does (a splash, a scorch, a sweep, a damaging zone) and its
     * Burning, as SpellDamage with `goblin` set (enemies.md "[foe-1]: the chief, the damage rule, the mana delay").
     */
    ScheduledResult RunScheduled(Simulation& simulation, const SpellTable& table, CastContext& ctx, uint32_t tick,
                                 std::span<const SpellTarget> targets, std::span<const SpellStopper> goblins = {});

    /// @brief The work of a cast as CastSpell charged it.
    CastWork CastWorkOf(const CastSpellResult& spell);

    /**
     * @brief Spawn areas from team spawn points (team, feet in metres): a box 6 m around each in x and
     * z (V(6) voxels per side), over the window's rows.
     */
    std::vector<SpawnArea> SpawnAreasOf(std::span<const std::pair<TeamId, glm::dvec3>> spawns, const voxel::World& world);

    /// @brief The team bits of a zone that targets `target` as seen from `casterTeam`: bit t acts on team t.
    uint8_t ZoneTeamMask(ZoneTarget target, TeamId casterTeam, bool pvp = false);
    /// @brief The zone membership of feet at `feetQ` (q): inside its shape, as StepPlayer tests it.
    bool ZoneHoldsFeet(const Zone& zone, const glm::ivec3& feetQ);
}
