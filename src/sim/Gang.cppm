module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

export module vortex.sim:gang;

import vortex.voxel;
import :player;
import :zones;
import :goblins;

// [foe-3] The roving gang of smugglers (engine/docs/design/enemies.md "[foe-3] and [foe-4]: the roving gang of smugglers"): five roles in one GoblinSet
// (kinds Potter to Leader), stepped by their own brain on the goblins' footing (FoeGround). Most attacks are areas: a
// thrown item flies on an arc for a known number of ticks (a FoeThrow, sent to the clients near), lands, and acts round
// its landing point for its life. The server owns it all: hits go out as GoblinHits through DealDamage
// (DamageCause::Gang), Root and Chill as zones that start at the landing tick (the zone lead), so the players' own step
// predicts them. No randomness: every choice follows from the states, the ids and the voxels.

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
    };

    /// @brief A role's numbers (enemies.md, the table of roles).
    FoeDef GangDef(FoeKind kind);
    /// @brief The row that throws or swings `item` (the horn's from GangRules' defaults).
    FoeAttack GangAttackOf(GangItem item);

    /// @brief A throw: the item flies from `from` to `to` over [launchTick, landTick], then acts round `to` for lifeTicks.
    /// Wire: net::FoeThrow.
    struct FoeThrow {
        uint16_t foe = 0;
        GangItem item = GangItem::None;
        glm::vec3 from{0.0f}, to{0.0f};
        uint32_t launchTick = 0, landTick = 0;
        uint16_t lifeTicks = 0;
        uint32_t EndTick() const { return landTick + lifeTicks; }
        friend bool operator==(const FoeThrow&, const FoeThrow&) = default;
    };

    /// @brief An area of the gang in flight or on the ground.
    struct GangArea {
        FoeThrow thrown;
        bool landed = false;
        bool blown = false;               ///< the keg went off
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
        // Counters (the `Gang:` lines).
        uint32_t throws = 0, cleaves = 0, horns = 0, hits = 0, damage = 0, fled = 0, respawns = 0, capped = 0, kegs = 0;
    };

    /// @brief What a gang's step asks of its owner beyond the hits.
    struct GangEvents {
        std::vector<FoeThrow> throws;     ///< sent to the clients near (they draw the arc and the ring)
        std::vector<Zone> zones;          ///< zoneId 0: the owner takes an id and starts them (each starts at least 24 ticks on)
        std::vector<glm::vec3> blasts;    ///< kegs that went off this tick (the owner's log and pictures; the keg carves no terrain yet)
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
    /// @brief The radius of an item's area in metres.
    float GangItemRadius(GangItem item);
    /// @brief The throw's flight in ticks for a throw of `metres` (flightMinTicks.. flightMaxTicks).
    uint16_t GangFlightTicks(float metres, const GangRules& rules = {});
    /// @brief Areas in flight or on the ground at `tick` (the cap counts them).
    uint32_t LiveGangAreas(const GangState& state, uint32_t tick);
}
