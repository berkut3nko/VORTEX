module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

export module vortex.sim:gang;

import vortex.voxel;
import :player;
import :zones;
import :spell;
import :cast;
import :goblins;
import :simulation;
import :worldop;
import :blast;

// [foe-3] The roving gang of smugglers (engine/docs/design/enemies.md "[foe-3] and [foe-4]: the roving gang of smugglers"): five roles in one GoblinSet
// (kinds Potter to Leader), stepped by their own brain on the goblins' footing (FoeGround). Most attacks are areas: a
// thrown item flies on an arc for a known number of ticks (a FoeThrow, sent to the clients near), lands, and acts round
// its landing point for its life. The server owns it all: hits go out as GoblinHits through DealDamage
// (DamageCause::Gang), Root and Chill as zones that start at the landing tick (the zone lead), so the players' own step
// predicts them. No randomness: every choice follows from the states, the ids and the voxels.
// [foe-7] A player can answer every thrown item (enemies.md "[foe-7]: the counters"): the owner notes what its spells did
// (NoteGangDamage, NoteGangStop, NoteGangZones), and StepGang changes the item and sends the changed throw again.

export namespace vortex::sim {

    /// @brief One attack of a role, as data (enemies.md "[foe-2]: the foe framework and party scaling").
    struct FoeAttack {
        GangItem item = GangItem::None;
        float minRange = 0.0f, maxRange = 0.0f;   ///< metres from the target's feet to start it
        uint16_t windupTicks = 30;                ///< the telegraph before it leaves the hand or lands (>= 24: 0.4 s)
        uint16_t recoverTicks = 18;
        uint16_t cooldownTicks = 180;             ///< from the wind-up's start to the next use of this row
        float radius = 0.0f;                      ///< metres: the ring, the disc, the cone's length
        int16_t centre = 0, rim = 0;              ///< damage on landing at the centre and at the rim (linear between)
        uint16_t lifeTicks = 0;                   ///< ticks it acts after landing (the keg: its fuse)
        uint16_t everyTicks = 0;                  ///< a lingering area's damage period (0: none)
        int16_t lingerDamage = 0;                 ///< damage each period to a player inside
        bool area = true;                         ///< it counts against the gang's cap of areas
    };

    /// @brief A role: its body is GoblinSize's, its numbers here.
    struct FoeDef {
        FoeKind kind = FoeKind::Potter;
        int16_t health = 60;
        float speed = 3.4f;                       ///< m/s in a fight
        float keepMin = 8.0f, keepMax = 14.0f;    ///< metres it keeps from its target (the leader closes in)
        std::array<FoeAttack, 2> attacks{};
        uint8_t attackCount = 1;
    };

    struct GangRules {
        float sight = 24.0f;                      ///< metres to notice a player with a clear line
        float lose = 34.0f;                       ///< metres at which the gang gives up a target
        float leash = 45.0f;                      ///< metres from the camp a member never passes
        float walkSpeed = 1.4f, fleeSpeed = 4.4f;
        float catchUpSpeed = 2.4f;                ///< a member 1.5 m or more behind its moving home
        uint16_t sightEveryTicks = 10;
        uint16_t lostTicks = 240;
        uint16_t fleeTicks = 300;                 ///< the leader fell: the others run this long, then go back to camp
        uint32_t corpseTicks = 600;
        uint32_t respawnTicks = 36000;            ///< 600 s with no player near and someone dead: the gang re-forms at camp
        float emptyRadius = 80.0f;
        uint8_t areaCap = 3;                      ///< areas in flight or on the ground at once, per gang (the oldest stay)
        uint32_t hornEveryTicks = 1200;           ///< the leader's rally horn, in a fight
        uint16_t hornWindupTicks = 60, hornRecoverTicks = 12;
        uint16_t rallyTicks = 360;                ///< the horn's 6 s: the gang's cooldowns 2/3 as long (1.5x as fast)
        uint16_t flightMinTicks = 36, flightMaxTicks = 72;   ///< a throw's flight, 0.6-1.2 s by its length
        float flightTicksPerMetre = 2.5f;
        int16_t shovePush = 800, shoveLift = 300;  ///< the cleave's Shove zone, cm/s
        int16_t chillSlowQ = 8;                   ///< the caltrops' Chill (sixteenths of the speed taken)
        uint16_t chillTailTicks = 30;
        uint16_t netRootTicks = 60;               ///< the net's Root (the zones' control guard frees the player after)
        float partyRadius = 30.0f;                ///< the leader's party scaling (as the chief's)
        uint16_t flankTicks = 150;                ///< [foe-7] after its smoke the lookout runs round its target this long
        float flankSpeed = 4.4f;
        uint16_t guardTicks = 300;                ///< [foe-7] after a hit on the leader the lookout smokes the player who dealt it
    };

    /// @brief A role's numbers (enemies.md, the table of roles).
    FoeDef GangDef(FoeKind kind);
    /// @brief The row that throws or swings `item` (the horn's from GangRules' defaults).
    FoeAttack GangAttackOf(GangItem item);

    /// @brief [foe-7] What a player (or a wall) did to a thrown item. Wire values.
    enum class ThrowFate : uint8_t {
        None = 0,
        Doused = 1,    ///< Frost: a keg's fuse is out, a fire pot's fire is quenched
        SetOff = 2,    ///< Thermal: the keg goes off now, where it is
        Shoved = 3,    ///< Pressure: the keg flies on to a new place, its fuse still burning
        Burnt = 4,     ///< Thermal: the item burnt in the air
        Blocked = 5,   ///< a wall that was not there at the launch: it falls at the wall's foot
        Cleared = 6,   ///< a wind: the smoke is gone, the caltrops are blown away
    };
    inline constexpr uint8_t kMaxThrowFate = 6;
    const char* ToString(ThrowFate fate);

    /// The items' ids follow the gang's: one id names one foe or one item in SpellStopper::goblin and SpellDamage::goblin.
    inline constexpr uint16_t kGangItemFirstId = 2001, kGangItemIds = 1000;
    constexpr bool IsGangItemId(uint16_t id) { return id >= kGangItemFirstId && id < kGangItemFirstId + kGangItemIds; }

    /// @brief A throw: the item flies from `from` to `to` over [launchTick, landTick], then acts round `to` for lifeTicks.
    /// A changed item is sent again with the same id and its fate: it replaces the one before. Wire: net::FoeThrow.
    struct FoeThrow {
        uint16_t foe = 0;
        GangItem item = GangItem::None;
        glm::vec3 from{0.0f}, to{0.0f};
        uint32_t launchTick = 0, landTick = 0;
        uint16_t lifeTicks = 0;
        uint16_t id = 0;                  ///< kGangItemFirstId..
        ThrowFate fate = ThrowFate::None;
        uint32_t EndTick() const { return landTick + lifeTicks; }
        friend bool operator==(const FoeThrow&, const FoeThrow&) = default;
    };

    /// @brief An area of the gang in flight or on the ground.
    struct GangArea {
        FoeThrow thrown;
        bool landed = false;
        bool blown = false;               ///< the keg went off (or was doused: it never will)
        uint8_t by = 0;                   ///< [foe-7] slot + 1 of the player who set it off or shoved it: it hurts the gang too
        uint16_t zoneId = 0;              ///< [foe-7] its Root or Chill zone (the owner names it: SetGangAreaZone)
    };

    /// @brief [foe-7] What a player's spell does to an item (enemies.md "[foe-7]: the counters").
    enum class CounterKind : uint8_t { Heat = 0, Cold = 1, Force = 2, Lift = 3, Gust = 4 };
    struct GangCounter {
        uint16_t item = 0;
        CounterKind kind = CounterKind::Heat;
        uint8_t by = 0;                   ///< slot + 1
        uint32_t tick = 0;                ///< it acts on this tick's step
    };

    struct GangState {
        glm::vec3 camp{0.0f};
        std::vector<GangArea> areas;
        uint8_t alertTarget = 0;          ///< slot + 1 of the player one member saw: the others join (a gang fights together)
        uint32_t alertTick = 0;
        uint32_t rallyUntil = 0;          ///< the horn's effect ends at this tick
        uint32_t nextHorn = 0;
        bool leaderDown = false;          ///< the leader fell in this life of the gang: the others fled
        uint32_t emptySince = 0;
        // [foe-4] On a trail (GangRoute): the members' homes move, and an idle member walks to its home and looks this way.
        bool roving = false;
        bool resting = false;             ///< at a camp or a lookout
        std::array<float, 6> look{};      ///< yaw, by member
        std::vector<GangCounter> counters;   ///< [foe-7] noted by the owner, taken by StepGang at their tick
        uint32_t nextItem = 0;            ///< [foe-7] items thrown: the next one's id
        uint32_t flankUntil = 0;          ///< [foe-7] the lookout runs to a flank until this tick
        int8_t flankSide = 1;             ///< the way round; it turns at a wall and after each run
        // Counters (the `Gang:` lines).
        uint32_t throws = 0, cleaves = 0, horns = 0, hits = 0, damage = 0, fled = 0, respawns = 0, capped = 0, kegs = 0;
        std::array<uint32_t, kMaxThrowFate + 1> fates{};   ///< [foe-7] by ThrowFate
        uint32_t held = 0;                ///< [foe-7] throws held back: a wall stands in the arc
        uint32_t flanks = 0, guards = 0;  ///< [foe-7] the lookout's runs; its turns to the player who hit the leader
    };

    /// @brief What a gang's step asks of its owner beyond the hits.
    struct GangZone : Zone {
        uint16_t item = 0;                ///< the thrown item it belongs to (0: the cleave)
    };
    /// @brief [foe-7] A keg a player turned on the gang hurts `foe`.
    struct GangHurt {
        uint16_t foe = 0;
        int16_t amount = 0;
        uint8_t by = 0;                   ///< slot + 1
    };
    struct GangEvents {
        std::vector<FoeThrow> throws;     ///< sent to the clients near (they draw the arc and the ring); a fate: a change
        std::vector<GangZone> zones;          ///< zoneId 0: the owner takes an id and starts them (each starts at least 24 ticks on)
        std::vector<glm::vec3> blasts;    ///< kegs that went off this tick: the owner carves there (kKegCarveMetres, kKegCarvePower)
        std::vector<glm::vec3> fires;     ///< [foe-7] fire pots that broke on the ground this tick (LightGangFire)
        std::vector<glm::vec3> quenched;  ///< [foe-7] fires put out this tick (QuenchGangFire)
        std::vector<std::pair<uint16_t, uint32_t>> cancels;   ///< [foe-7] (zoneId, endTick) of an item that is gone
        std::vector<GangHurt> hurt;       ///< [foe-7] for the owner's damage entry
    };

    /// @brief The gang's six at `camp` (ids firstId..): the leader, two potters, the lookout, the trapper, the powderman, round
    /// the camp's middle on a ring of 2.5 m, idle.
    GoblinSet MakeGang(const glm::vec3& camp, uint16_t firstId, GangState& state);

    /// @brief Puts a gang made at a camp of unknown height on the ground of `world`: the camp's floor is the lowest of 25
    /// columns 2 m apart round its x z, searched from `top` down to `bottom` metres (the ground, not a tree's crown); each
    /// member's home is the floor in its own column from 3 m over to 6 m under the camp's. False (nothing changed) while a
    /// column is not loaded or holds no floor: try again later.
    bool GroundGang(GoblinSet& gang, GangState& state, const voxel::World& world, float top, float bottom);

    /// @brief One tick of the gang: its areas (landing, lingering, the kegs' blasts), sight, the brain, movement, the wind-ups
    /// and launches, the flight when the leader fell, corpses and the re-forming. Hits on players go to `hits` (item set),
    /// throws and zones to `events`.
    void StepGang(GoblinSet& gang, GangState& state, const voxel::World& world, std::span<const GoblinTarget> players, uint32_t tick, float dt,
                  std::vector<GoblinHit>& hits, GangEvents& events, const GangRules& rules = {});

    /// @brief The damage of an area at its landing (the keg: its blast) to a player with feet at `feet`: the row's centre to
    /// its rim (linear, horizontal), 0 outside the radius or more than 2 m up or down.
    int16_t GangLandingDamage(const FoeThrow& thrown, const glm::vec3& feet);
    /// @brief Whether `feet` stand inside the area (its radius, 2 m up or down).
    bool InsideGangArea(const FoeThrow& thrown, const glm::vec3& feet);
    /// @brief [foe-7] How blind a smoke makes a player with feet at `feet`: 1 from its landing to its end, then down to 0 over
    /// kBlindFadeTicks; 0 outside it. Presentation: the cloud takes no health and changes no rule.
    float SmokeBlind(const FoeThrow& thrown, const glm::vec3& feet, uint32_t tick);
    inline constexpr uint32_t kBlindFadeTicks = 30;
    /// @brief The radius of an item's area in metres.
    float GangItemRadius(GangItem item);
    /// @brief The throw's flight in ticks for a throw of `metres` (flightMinTicks.. flightMaxTicks).
    uint16_t GangFlightTicks(float metres, const GangRules& rules = {});
    /// @brief Areas in flight or on the ground at `tick` (the cap counts them).
    uint32_t LiveGangAreas(const GangState& state, uint32_t tick);
    /// @brief Where the item is at `tick`: on its arc, then at its landing. The drawn arc is this one.
    glm::vec3 GangThrowAt(const FoeThrow& thrown, float tick);

    // --- [foe-7] the counters (enemies.md "[foe-7]: the counters") ---------------------------------------------------------

    /// @brief The items that stop the projectile of `cast` at `tick` (as the gang's members do): a keg stops Thermal and
    /// Frost; an item in the air stops Thermal when the aim passes within 0.9 m of it on its way (the stopper is put on the
    /// aim, so a shot at what the player sees hits).
    std::vector<SpellStopper> GangItemStoppers(const GangState& state, const SpellTable& table, const SpellCast& cast, uint32_t tick);
    /// @brief The kegs as targets of the scheduled damage (RunScheduled): splash, scorch, sweeps and a Punch reach them.
    std::vector<SpellStopper> GangKegTargets(const GangState& state, uint32_t tick);
    /// @brief A spell's damage to an item acts on the next step. False: `damage` is not at an item (the owner deals it).
    bool NoteGangDamage(GangState& state, const SpellDamage& damage, uint32_t tick);
    /// @brief A cast that an item stopped acts on it when the projectile arrives.
    void NoteGangStop(GangState& state, const CastSpellResult& result, SpellId spell, uint8_t player);
    /// @brief The players' live zones act on the areas they touch: Chill is Cold, Lift is Lift, Shove and Impulse are Gust.
    /// The gang's own zones have no owner in `ctx` and never count.
    void NoteGangZones(GangState& state, const CastContext& ctx, const ZoneSet& zones, float voxelSize, uint32_t tick);
    // --- [foe-7] the ground (GangGround.cpp) -------------------------------------------------------------------------------

    /// The keg's crater: a blast of the cast pipeline with no caster. It hurts nobody: BlowKeg dealt the damage.
    inline constexpr float kKegCarveMetres = 1.25f, kKegCarvePower = 6.0f;
    /// No crater within this distance (on the ground plane) of a place where players wake: kegs thrown at a player who stands
    /// there would dig a pit that it wakes in again after each death, with no sight out.
    inline constexpr float kKegWakeMetres = 6.0f;

    /// @brief Whether a keg that blows at `at` carves: not when its crater meets kKegWakeMetres round one of `wakes` (x, z).
    bool KegCarves(const glm::vec3& at, std::span<const glm::vec2> wakes);

    /// @brief A fire pot broke at `at`: pitch, which burns from the first step of the fire rule and lights what can burn beside
    /// it, on the open cells over the floor within 1.75 m; never in a player's or a body's cells, never near a spawn area. The
    /// fire rule burns it out; the registry's backstop ends what a slow fire leaves. None where the simulation has no fire.
    std::optional<AppliedOp> LightGangFire(Simulation& simulation, CastContext& ctx, std::span<const SpellTarget> targets, const glm::vec3& at);
    /// @brief Cold on a fire pot's fire: Map_Douse over its ring. None: nothing burnt there.
    std::optional<AppliedOp> QuenchGangFire(Simulation& simulation, const glm::vec3& at);

    /// @brief The owner started the zone of `item` (GangZone::item) as `zoneId`.
    void SetGangAreaZone(GangState& state, uint16_t item, uint16_t zoneId);
}
