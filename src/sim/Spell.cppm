module;

#include <array>
#include <cstdint>

export module vortex.sim:spell;

import :zones;

export namespace vortex::sim {

    // --- the two axes (docs/design/magic.md "The two axes as data") --------------------------------
    //  A spell is a form (how it moves through the world) times an element (what it does). The
    //  numbers below are wire values: never renumber them.

    enum class Form : uint8_t { Flow = 0, Plume = 1, Pierce = 2, Burst = 3 };
    enum class Element : uint8_t { Metal = 0, Thermal = 1, Pressure = 2, Frost = 3 };
    using SpellId = uint8_t;
    /// 0..15 the matrix; 16 Kindle and 17 Pour are spread.md's drills (not built here).
    inline constexpr SpellId kSpellCount = 18;
    /// The spell byte's stream flag (magic.md "The stream", protocol 29): PlayerInput::spell is the streamed spell with this
    /// bit while the Charge level holds a stream, so a charge of the same spell is never a stream.
    inline constexpr uint8_t kStreamSpellFlag = 0x80;

    constexpr SpellId MakeSpell(Form f, Element e) { return static_cast<SpellId>(static_cast<uint8_t>(f) * 4 + static_cast<uint8_t>(e)); }
    constexpr Form FormOf(SpellId s) { return static_cast<Form>(s / 4); }
    constexpr Element ElementOf(SpellId s) { return static_cast<Element>(s % 4); }

    inline constexpr SpellId kMoltenPour = MakeSpell(Form::Flow, Element::Metal);         // 0
    inline constexpr SpellId kPitchfall = MakeSpell(Form::Flow, Element::Thermal);         // 1
    inline constexpr SpellId kMeteorLeap = MakeSpell(Form::Flow, Element::Pressure);       // 2
    inline constexpr SpellId kRuneTrap = MakeSpell(Form::Flow, Element::Frost);           // 3
    inline constexpr SpellId kRisingSpire = MakeSpell(Form::Plume, Element::Metal);       // 4
    inline constexpr SpellId kWildfire = MakeSpell(Form::Plume, Element::Thermal);       // 5
    inline constexpr SpellId kUpdraft = MakeSpell(Form::Plume, Element::Pressure);       // 6
    inline constexpr SpellId kIcePeaks = MakeSpell(Form::Plume, Element::Frost);         // 7 (Permafrost Climb until 2026-12-14)
    inline constexpr SpellId kRebarLance = MakeSpell(Form::Pierce, Element::Metal);      // 8
    inline constexpr SpellId kFireball = MakeSpell(Form::Pierce, Element::Thermal);      // 9 (the Meltdown Beam until 2026-12-09)
    inline constexpr SpellId kDash = MakeSpell(Form::Pierce, Element::Pressure);         // 10
    inline constexpr SpellId kShatterSpike = MakeSpell(Form::Pierce, Element::Frost);    // 11
    inline constexpr SpellId kBarricadeWave = MakeSpell(Form::Burst, Element::Metal);    // 12
    inline constexpr SpellId kFirestormSweep = MakeSpell(Form::Burst, Element::Thermal); // 13
    inline constexpr SpellId kPunch = MakeSpell(Form::Burst, Element::Pressure);         // 14
    inline constexpr SpellId kFlashFreeze = MakeSpell(Form::Burst, Element::Frost);      // 15

    /// @brief SpellTable::boreCost of an id a bore never passes (indestructible and not a liquid).
    inline constexpr uint16_t kBoreStop = 0xFFFF;

    /// @brief Where a spell puts its zone.
    enum class ZonePlace : uint8_t {
        None = 0,
        UpdraftColumn = 1,   ///< a y-cylinder over the Plume column
        DashPath = 2,        ///< a capsule along the traced dash path
        PunchShove = 3,      ///< a capsule along the aim, from `nearQ` to `farQ` out of the eye
        HitCylinder = 4,     ///< a y-cylinder of `radiusQ` and `halfHeightQ` round the hit (Shatter Spike)
        DiscCylinder = 5,    ///< a y-cylinder of `radiusQ` and `halfHeightQ` over the Burst disc's seed
        PlumeBox = 6,        ///< the Plume's cells' box, grown by `radiusQ` (voxels) sideways and `halfHeightQ` (voxels) down
        SpireLift = 7,       ///< a y-cylinder of `radiusQ` over the spire's column, up to `hoverQ` over its top (Rising Spire)
        RuneFloor = 8,       ///< a y-cylinder of `radiusQ` and `halfHeightQ` standing on the landing's floor (Rune Trap)
        LeapSlam = 9,        ///< a y-cylinder of `radiusQ` and `halfHeightQ` standing on the floor where the leap lands (Meteor Leap)
        SweepHalf = 10,      ///< a capsule of `radiusQ` over one half of Firestorm Sweep's path, started as the front reaches its middle
    };
    /// @brief Which players a zone acts on, seen from the caster's team.
    enum class ZoneTarget : uint8_t { Enemies = 0, Everyone = 1, Allies = 2 };

    /// @brief Per form: its projectile's speed (magic.md "Casting: mana, gestures and projectiles").
    struct FormDef {
        uint8_t speedMs = 0;   ///< m/s from the hand to the target (Flow: horizontal, over a parabola)
    };

    /// @brief How a spell's zone is placed and what it does. Integers only; q = 1/16 voxel.
    struct ZoneDef {
        ZoneKind kind = ZoneKind::None;
        ZonePlace place = ZonePlace::None;
        ZoneTarget target = ZoneTarget::Enemies;
        uint16_t durationTicks = 0;
        int16_t strength[2] = {0, 0};   ///< cm/s: Impulse {away from the axis, up}; Shove {along, up}; Lift {target up, 0}
        uint16_t radiusQ = 0;
        uint16_t nearQ = 0;             ///< PunchShove: the capsule's start, out of the eye
        uint16_t farQ = 0;              ///< PunchShove: the capsule's end, out of the eye
        uint16_t rampQ = 0;             ///< Lift: the rim's ramp width (the strength falls to 0 over it)
        uint16_t hoverQ = 0;            ///< Lift: the ease below the top
        uint16_t halfHeightQ = 0;       ///< DiscCylinder: the cylinder's half height (PlumeBox: voxels down)
    };

    /// @brief Molten Pour's pour (magic.md "Molten Pour's pour (decided 2026-12-08)"): the pour grid's numbers
    /// (sim::PourParams), the hollow's fill rate and the timing of the bands and the Set. Integers only.
    struct PourDef {
        uint16_t reach = 0;            ///< voxels: the grid's half width
        uint16_t climb = 0;            ///< voxels a neighbour's ground may be higher
        uint16_t volume = 0;           ///< voxels poured on open ground
        uint8_t steps = 0;
        uint8_t emitSteps = 0;
        uint8_t substeps = 0;          ///< send passes a grid step
        uint8_t stepTicks = 0;         ///< ticks a step
        uint8_t film = 0;              ///< q
        uint8_t yieldHot = 0;          ///< q
        uint8_t yieldSpan = 0;         ///< q
        uint8_t viscosity = 0;         ///< q (sim::PourParams::viscosity)
        uint8_t cool = 0;              ///< heat a step (a column of one voxel)
        uint16_t heatPour = 0;
        uint16_t heatCrust = 0;
        uint8_t crustTicks = 0;        ///< a frozen column sets at least this long after its cell arrived
        uint8_t coreSetTicks = 0;      ///< a column still molten at the run's end sets this long after it
        uint16_t hollowRate = 0;       ///< voxels a step a hollow fills by
        uint8_t hollowRows = 0;        ///< a hollow: the rim is at least this many rows over the landing row
        uint8_t waves = 0;             ///< MapMask(Slag) bands by arrival
        uint8_t setGroups = 0;         ///< MapMask(Set) groups by set tick
        // The stream (magic.md "The stream"): a pulse every streamPeriodTicks while RMB holds Molten Pour.
        uint8_t streamPeriodTicks = 0;
        uint16_t streamVolume = 0;     ///< voxels a pulse pours
        uint16_t streamMana = 0;       ///< 1/60 mana a pulse costs
        uint32_t streamSpeedFine = 0;  ///< the pulse's launch along the aim, 1/4096 voxel per tick
        uint16_t streamDropQ = 0;      ///< the hands under the eye
        uint16_t streamOutQ = 0;       ///< the hands out along the aim
    };

    /// @brief Every number of one spell at the session's voxel size (0 where it has no use).
    struct SpellDef {
        bool built = false;
        // Burst: the strip across the aim (magic.md "Burst (Torrent): a sweep in the hit face's plane")
        uint16_t burstHalfWidth = 0;       ///< voxels
        uint16_t burstHalfThickness = 0;   ///< voxels
        uint16_t burstPops = 0;
        uint16_t burstVisitCap = 0;
        uint8_t stepMax = 0;               ///< voxels along the normal per step
        uint16_t burstPlane = 0;           ///< the box's in-plane half extent, voxels
        int16_t burstNormalMin = 0;        ///< the box along the normal, voxels
        int16_t burstNormalMax = 0;
        uint16_t burstDiscRadius = 0;      ///< voxels: a disc footprint (0: the strip)
        // Plume (the single column, or the full operator when plumeSeedRadius > 0)
        uint16_t riseMax = 0;              ///< voxels
        uint8_t plumeSeedRadius = 0;       ///< voxels: the seed disc
        uint16_t plumeRunPops = 0;
        uint16_t plumeLateral = 0;         ///< voxels from the hit column
        uint16_t plumeVisitCap = 0;
        uint8_t supportReach = 0;          ///< voxels: a Rise cell this close to support takes the fill
        // Flow (magic.md "Flow (Liquid): down, then lowest-first")
        uint8_t flowSeedRadius = 0;        ///< voxels: the seed disc (0: the single seed under the hit)
        uint16_t fallMax = 0;              ///< voxels a column falls at most
        uint16_t flowRunPops = 0;
        uint16_t flowLateral = 0;          ///< voxels from the hit column in x and z
        uint16_t frontCount = 0;           ///< the lowest popped cells: the pool
        uint16_t flowVisitCap = 0;
        uint16_t fillCap = 0;              ///< voxels a Flow fill (slag, the rune's ice) takes at most, lowest key first
        bool levelFill = false;            ///< Molten Pour: a hole fills level with the ground round it (magic.md "Metal builds")
        uint8_t setDelayTicks = 0;         ///< Molten Pour: the slag sets into knit this long after it lands
        PourDef pour;                      ///< Molten Pour: the pour grid and its timing
        uint16_t splashRadiusQ = 0;        ///< Molten Pour: enemies within this of the landing take splashDamage
        uint16_t splashDamage = 0;
        // Rising Spire (magic.md spell 2; ledgeSpacing 0 now): ledges every `ledgeSpacing` voxels of height on the side
        // facing the caster
        uint8_t ledgeSpacing = 0;
        uint8_t ledgeWidth = 0;            ///< voxels across
        uint8_t ledgeOut = 0;              ///< voxels out of the column
        uint8_t ledgeThick = 0;            ///< voxels
        uint8_t peakCount = 0;             ///< Ice Peaks: spikes on a tap; a full charge adds 2 (riseMax is their height)
        uint8_t bandVoxels = 0;            ///< voxels of height per band (band k: [k, k + 1) of them over the seed)
        // Rising Spire's firing post (magic.md "Rising Spire, revised"): a platform of postRadius voxels round the top and a
        // parapet postWall voxels high on its rim, open toward the caster; wallStairs: a tap at a wall raises stairs to its top.
        uint8_t postRadius = 0;
        uint8_t postWall = 0;
        bool wallStairs = false;
        // Rising Spire's Rise gesture: stairs or a bridge (magic.md "Casting: mana, gestures and projectiles")
        bool drawsRise = false;
        uint8_t stepRise = 0, stepRun = 0, stepWidth = 0;    ///< voxels
        uint8_t deckWidth = 0, deckThick = 0;                ///< voxels
        uint16_t stairsMinRiseQ = 0;       ///< E at least this above S: stairs
        uint16_t bridgeLevelQ = 0;         ///< E within this of S's height ...
        uint16_t bridgeMinQ = 0;           ///< ... and at least this far: a bridge
        uint16_t bridgeEndQ = 0;           ///< each end of a bridge this close to a solid voxel
        /// A sloped bridge (E bridgeLevelQ or more above or below S): the ground under the straight S-E line has a gap
        /// this deep under the lower end, and the slope is the stairs' (stepRise / stepRun) or flatter.
        uint16_t bridgeDipQ = 0;
        // Rebar Lance (magic.md spell 3): two sockets along the face and their pegs
        uint8_t socketSpacing = 0;         ///< voxels from the lower socket to the upper one
        uint16_t pegLengthQ = 0;           ///< the pegs reach this far out of the face
        bool aimLevel = false;             ///< the bore's aim is made horizontal (yaw only)
        // Rune Trap (magic.md spell 13)
        uint16_t armTicks = 0;             ///< the rune arms this long after the cast
        uint16_t burstRadiusQ = 0;         ///< the burst's zones and its ice round the rune
        // Meteor Leap (magic.md spell 9): the caster's own arc, traced at most this many ticks
        uint16_t leapMaxTicks = 0;
        // Thermal's verbs (magic.md "The sixteen spells"): Heat on the matter a spell touches (Cool after
        // heatLifetimeTicks), the Fireball's Heat sphere, the damage of a scorch (Wildfire's plume,
        // Firestorm Sweep's disc or curtain) and the Burning a hit starts (server only)
        uint16_t heatLifetimeTicks = 0;
        uint16_t heatRadiusQ = 0;
        uint16_t scorchDamage = 0;
        uint16_t burnTicks = 0;
        // Pierce (magic.md "Pierce (Solid): a bore that pays for every voxel it adds")
        uint16_t pierceRadiusQ = 0;
        uint16_t piercePower = 0;          ///< 1/16 hardness
        uint32_t pierceBudget = 0;         ///< bore cost units (SpellTable::boreCost)
        uint16_t pierceMaxSlices = 0;
        // the caster's dash
        uint8_t dashTicks = 0;
        uint16_t dashSpeedCmS = 0;
        uint16_t dashEndPushCmS = 0;       ///< `push` along the dash on its last tick
        uint16_t dashRangeQ = 0;           ///< the server's path trace: at most this far
        uint16_t dashStepQ = 0;            ///< the path trace's step
        // the blow
        uint16_t fistRangeQ = 0;           ///< the fist point: the first hit within this of the eye
        uint16_t blowRadiusQ = 0;          ///< the blast at the fist point
        uint16_t blowPower = 0;            ///< 1/16 hardness
        // the element's verbs
        uint8_t fillMap = 0;               ///< a voxel::TurningMapId
        uint8_t rimHeight = 0;             ///< voxels, the strip cell included
        uint8_t bandCount = 0;
        uint8_t bandFirstTick = 0;         ///< after the dequeue tick
        uint8_t bandSpacingTicks = 0;
        uint16_t lifetimeTicks = 0;        ///< of the conjured matter
        uint8_t expiryMap = 0;             ///< a voxel::TurningMapId
        // Frost's verbs
        uint16_t floeLifetimeTicks = 0;    ///< Flash Freeze's floe slab on water
        uint16_t floeRadiusQ = 0;
        uint16_t rimeRadiusQ = 0;          ///< Shatter Spike's Rime capsule around the bore
        uint8_t peakSpread = 0;            ///< Ice Peaks: voxels from the middle spike to an outer one
        uint16_t rimeLifetimeTicks = 0;    ///< until the Thaw
        // the Shatter flood (Punch's, at the zone tick)
        uint16_t shatterRadiusQ = 0;
        uint8_t shatterDepth = 0;          ///< voxels from an exposed face
        uint16_t shatterVisitCap = 0;
        ZoneDef zone;
        ZoneDef zone2;                     ///< a second zone of the same place (a Chill after a Root)
        ZoneDef release;                   ///< an ally Release of the same place (Punch)
        ZoneDef zone3;                     ///< a third zone (Rune Trap's burst: zone2 the Root, zone3 the Chill)
        // the server only
        uint16_t directDamage = 0;
        uint16_t zoneDamage = 0;
        uint8_t maxBodies = 0;             ///< bodies woken by one cast
        uint16_t maxBodyKickCmS = 0;
        uint16_t dispelRadiusQ = 0;
        // casting (magic.md "Casting: mana, gestures and projectiles")
        uint16_t manaCost = 0;             ///< 1/60 mana: the cost of a tap (a drawn shape costs by its length)
        uint8_t speedMs = 0;               ///< the projectile's speed, m/s (0: its form's FormDef::speedMs; the Fireball's own)
        bool noProjectile = false;         ///< the caster is the projectile (Punch, Dash): no flight
        bool drawsLine = false;            ///< a Line gesture draws the shape along its polyline
        uint16_t drawHalfWidthQ = 0;       ///< the drawn shape across the line (the wall's half thickness, the ice strip's half width)
        uint8_t drawHeight = 0;            ///< voxels of a drawn wall above the ground (0: one cell on the ground)
        uint16_t drawMinQ = 0;             ///< the drawn shape's length: at least this (the last segment is extended)
        uint16_t drawMaxQ = 0;             ///< and at most this (the polyline is cut)
        uint16_t drawZoneRadiusQ = 0;      ///< the zones of a drawn shape: a capsule from its first to its last point
        // Firestorm Sweep's front (magic.md spell 8): it starts sweepStartQ in front of the feet and moves in steps of
        // sweepStepQ at sweepSpeedMs; drawHalfWidthQ, drawHeight and drawMaxQ give its width, height and travel.
        uint16_t sweepStartQ = 0;
        uint16_t sweepStepQ = 0;
        uint8_t sweepSpeedMs = 0;
    };

    /// @brief One integer table that holds every number of the spells (magic.md "sim::SpellTable").
    struct SpellTable {
        float voxelSize = 0.125f;
        std::array<FormDef, 4> forms{};
        std::array<SpellDef, kSpellCount> spells{};
        uint16_t ablateRadiusQ = 0;        ///< the absorb rule's patch (0.25 m)
        uint32_t zoneLeadTicks = 24;
        /// q per metre, rounded (lengths and flights are integers on the quantised points).
        uint16_t metreQ = 128;
        // Mana (server only; 1/60 mana units) and the gap between spells.
        uint16_t manaPool = 6000;
        uint16_t manaPerTick = 15;
        /// [foe-1] (enemies.md "[foe-1]: the chief, the damage rule, the mana delay"): after a cast (and a stream's pulse) no mana comes back for
        /// manaRegenDelayTicks; then the rate rises in a straight line from 0 to manaPerTick over manaRampTicks (ManaAt).
        uint16_t manaRegenDelayTicks = 60;
        uint16_t manaRampTicks = 60;
        uint16_t spellGapTicks = 12;
        /// [foe-1] The hard rate in server time (magic.md "The cast rate"): a caster's Spell edges are captured at most
        /// castBurst at once and then one per spellGapTicks of server ticks, however late their inputs arrive (a burst of
        /// late inputs is judged by its own ticks for the gap, by the server's for this rate).
        uint8_t castBurst = 2;
        // The charge (magic.md "Charged casts", the owner's revision of 2026-12-04): a Spell edge after the Charge button
        // was held under chargeMinTicks (the gesture classifier's tap) is a tap; from there the effect grows linearly to
        // chargeMaxPermille / 1000 at chargeFullTicks held, and stays there. The mana cost does not change.
        uint16_t chargeMinTicks = 12;
        uint16_t chargeFullTicks = 120;
        uint16_t chargeMaxPermille = 1300;
        /// The overcharge (magic.md "The overcharge", the owner's request of 2026-12-09): a Spell edge after the Charge
        /// button was held chargeFullTicks or more casts the spell at overchargePermille[spell] / 1000 (1500: 50 % greater)
        /// for the same mana. 0: the spell does not overcharge (the drawn spells, the Dash, the spells not built); its
        /// charge stops at chargeMaxPermille.
        std::array<uint16_t, kSpellCount> overchargePermille{};
        /// [foe-1] A charge curve (magic.md "The Fireball's charge curve", the owner's playtest of 2026-12-10): the cast's
        /// damage permille, area permille and mana cost at holds of 0, 12, ... 120 ticks (chargeFullTicks / 10 apart),
        /// exponential, linear between the points; a tap (under chargeMinTicks) takes the first point. The cast's
        /// chargePermille is the damage permille (CastPermille), from which ChargedDef finds the area and the cost on the
        /// same curve. Integers only. `on` false: the spell charges as chargeMaxPermille / overchargePermille say.
        struct ChargeCurve {
            bool on = false;
            std::array<uint16_t, 11> damagePermille{}, areaPermille{}, manaCost{};
        };
        ChargeCurve fireballCurve;
        uint16_t drawBaseMana = 600;       ///< a drawn shape: this plus drawManaPerMetre per metre of its length
        uint16_t drawManaPerMetre = 300;
        // Projectiles.
        uint8_t maxFlightTicks = 60;
        uint8_t lineSpeedMs = 20;          ///< a drawn shape grows along its line at this speed
        // Flow's arc (magic.md "Inputs every operator shares"): 1/4096 voxel units.
        uint32_t arcSpeedFine = 0;         ///< a tap's launch speed per tick (22 m/s)
        uint32_t arcGravity = 0;           ///< per tick^2: round(9.81 / voxelSize * 4096 / 3600)
        uint16_t arcMaxTicks = 150;        ///< the trace stops after this many ticks
        uint8_t lobMinTicks = 6;           ///< a lob to a gesture's release point flies at least this long
        // The server's hazard scan (magic.md "Damage and hazards"): every hazardTicks, hazardDamage per Hot contact.
        uint8_t hazardTicks = 6;
        uint8_t hazardDamage = 1;
        // Pitch under or beside a player, and Burning (server only); the hazard scan deals at most hazardCapHpPerSecond in all.
        uint8_t pitchHpPerSecond = 15;
        uint8_t burnHpPerSecond = 8;
        uint8_t hazardCapHpPerSecond = 15;
        // Frost (server only; magic.md "Frost"): a player or foe inside a live Ice Peaks zone is frosted until frostLingerTicks
        // after it left; from frostDelayTicks after it was first frosted it takes frostHpPerSecond (within the hazard cap). A
        // frosted foe steps frostSlowQ sixteenths slower. Burning ends it.
        uint8_t frostDelayTicks = 60;
        uint8_t frostLingerTicks = 60;
        uint8_t frostHpPerSecond = 6;
        uint8_t frostSlowQ = 6;
        // The server's gesture limits (q; FitGesture fits a gesture to them, refusing none).
        uint32_t gestureReachQ = 0;        ///< each point pulled in to this from the eye
        uint32_t gestureStepQ = 0;         ///< no longer checked (gesture-free); kept in the table hash
        uint32_t gesturePathQ = 0;         ///< the path cut at this length
        uint16_t gestureSupportQ = 0;      ///< no longer checked (gesture-free); kept in the table hash
        /// What a bore pays per voxel of each world id: `round(hardness * 16)`, authored in code; 0 for air
        /// and liquids, kBoreStop for the indestructible ids that are not liquids (bedrock, floe).
        std::array<uint16_t, 256> boreCost{};
    };

    /**
     * @brief The table at `voxelSize`: metres become voxels (`lround(m / vs)`) and q
     * (`lround(m / vs * 16)`) once, in double from the float voxel size, so both sides of a
     * session hold the same integers. Built: all sixteen spells of the matrix (Thermal without fire spread).
     */
    SpellTable BuildSpellTable(float voxelSize);
    /**
     * @brief The scale of a cast whose Charge button was held `ticks` before its Spell edge: 1000 under chargeMinTicks,
     * then linear to chargeMaxPermille at chargeFullTicks, and that after it. Integers only.
     */
    uint16_t ChargePermille(const SpellTable& table, uint32_t ticks);
    /// @brief The charge as the clients draw it: 0 for a tap, 1 at full charge (presentation only).
    float ChargeFraction(const SpellTable& table, uint32_t ticks);
    /// @brief The spell overcharges (SpellTable::overchargePermille is not 0).
    bool Overcharges(const SpellTable& table, SpellId spell);
    /// @brief A hold of `ticks` overcharges `spell`: it overcharges and ticks >= chargeFullTicks.
    bool Overcharged(const SpellTable& table, SpellId spell, uint32_t ticks);
    /**
     * @brief The scale a cast of `spell` runs at after the Charge button was held `ticks` before its Spell edge:
     * SpellTable::overchargePermille[spell] when Overcharged, else ChargePermille. Integers only. The server and the
     * offline game cast at it (ChargedSpell); the mana cost does not change.
     */
    uint16_t CastPermille(const SpellTable& table, SpellId spell, uint32_t ticks);
    /**
     * @brief `spell` scaled by `permille` (1000: unchanged; integer, rounded down, never below the base): its damage
     * (direct, zone, splash, scorch), its areas (every zone's and the splash's, scorch's, burst's, floe's, rime's,
     * heat's, shatter's, blow's and drawn zone's radius, the bore's radius, the Burst disc, half width, half thickness and
     * plane, the seed discs), its powers (the bore's and the blow's) and its footprints and budgets (the bore's slices
     * and its budget by permille cubed, the fill cap, the operators' pops, fronts, lateral reach and visit caps, the
     * rise and the fall). Durations, strengths, lifetimes and the mana cost stay.
     */
    SpellDef ChargedSpell(const SpellDef& spell, uint16_t permille);
    /// @brief The charge curve of `spell` (SpellTable::fireballCurve for the Fireball when on), else nullptr.
    const SpellTable::ChargeCurve* ChargeCurveOf(const SpellTable& table, SpellId spell);
    /**
     * @brief `spell` cast at `permille`: on a charge curve, its damage and Burning scaled by `permille` and its areas, powers
     * and footprints by the curve's area permille at the same hold (both may be under 1000), its mana cost the curve's;
     * else ChargedSpell(table.spells[spell], permille). Integers only.
     */
    SpellDef ChargedDef(const SpellTable& table, SpellId spell, uint16_t permille);
    /// @brief The bore cost of every id of the default world palette (SpellTable::boreCost).
    std::array<uint16_t, 256> BoreCostTable();
    /// @brief A hash of every field of the table.
    uint64_t SpellTableHash(const SpellTable& table);
    /// @brief Ticks after a Molten Pour's landing by which every cell it pours has arrived and set
    /// (magic.md "Molten Pour's pour"): the later of the pour grid's run plus its core's set and the largest hollow plus
    /// its set.
    uint32_t PourSettleTicks(const SpellDef& def);
    /// @brief A stream pulse of Molten Pour (magic.md "The stream"): `def` with the pulse's volume (and fill cap), 2 bands
    /// and 2 Set groups, no splash, and the pulse's mana cost.
    SpellDef StreamedSpell(const SpellDef& def);
}
