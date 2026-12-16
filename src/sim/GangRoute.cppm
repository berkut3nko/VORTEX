module;

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <string>

export module vortex.sim:gangroute;

import vortex.voxel;
import :goblins;
import :gang;

// [foe-4] The gang's way round its trail (engine/docs/design/enemies.md "[foe-4] as built"). While nobody is near,
// the gang is not simulated: its place is a closed function of the tick (GangPlaceAt). Near a player, in a world that
// holds the place, it materialises there as its members on foot, who follow the same clock; a fight holds the clock. When
// the players go, it parks: only the clock's delay, the members' health and the defeat stay.

export namespace vortex::sim {

    struct GangRouteRules {
        uint32_t ticksPerPoint = 43;      ///< a trail point is about 1 m: 1.4 m/s
        uint32_t campTicks = 10800;       ///< 180 s at a camp
        uint32_t lookoutTicks = 3600;     ///< 60 s at a lookout
        uint32_t gatherTicks = 480;       ///< the end of a rest (at most half of it) in which the members line up for the trail
        float materialise = 96.0f;        ///< metres from a player to the gang's place: past the 64 m at which clients see foes
        float park = 120.0f;              ///< no player nearer: the gang parks
        uint32_t retryTicks = 15;         ///< between two tries while the place's voxels stream in
        float lag = 6.0f;                 ///< metres a member may trail its place before the clock waits for it
        uint32_t stuckTicks = 900;        ///< a member behind for this long that comes no nearer is put at its place
        uint32_t reformTicks = 36000;     ///< 600 s after its defeat the gang re-forms at another camp
        float reformClear = 64.0f;        ///< metres from every member and the new camp to the nearest player for that
        uint32_t healTicks = 36000;       ///< parked this long, an undefeated gang is whole again
    };

    /// @brief Where the gang is on its trail.
    struct GangPlace {
        glm::vec3 at{0.0f};               ///< on the map's ground
        float along = 0.0f;               ///< in trail points from the first
        uint32_t stop = 0;                ///< resting: the stop; walking: the stop it goes to
        bool resting = false;
        bool gathering = false;           ///< the end of a rest: the members take their places in the file
        friend bool operator==(const GangPlace&, const GangPlace&) = default;
    };

    /// @brief The ticks of one round of the trail, its rests included (0: no trail).
    uint32_t GangRoundTicks(const voxel::SmugglerRoute& route, const GangRouteRules& rules = {});
    /// @brief The gang's place `clock` ticks into its round (any clock: it wraps). Needs a trail.
    GangPlace GangPlaceAt(const voxel::SmugglerRoute& route, uint32_t clock, const GangRouteRules& rules = {});
    /// @brief The trail's ground `along` points from its first (it wraps).
    glm::vec3 GangTrailAt(const voxel::SmugglerRoute& route, float along);
    /// @brief The clock at which the rest at `stop` begins.
    uint32_t GangStopClock(const voxel::SmugglerRoute& route, uint32_t stop, const GangRouteRules& rules = {});

    /// @brief The gang between zones.
    struct GangRover {
        uint32_t delay = 0;               ///< the round's clock is the tick less this, modulo the round
        bool present = false;             ///< materialised: its members stand in a world
        bool defeated = false;            ///< the leader or all of them fell: it stays where it is until it re-forms
        uint32_t defeatTick = 0;
        uint32_t parkedTick = 0;
        uint32_t nextTry = 0;
        uint32_t behind = 0;              ///< ticks since the members out of place last came nearer
        float gap = 0.0f;                 ///< how far the last of them was then, metres
        // Counters (the `Gang:` lines).
        uint32_t materialised = 0, parked = 0, reformed = 0, healed = 0, held = 0;
        uint32_t Clock(uint32_t tick, uint32_t round) const { return round == 0 ? 0u : (tick % round + round - delay % round) % round; }
    };

    /// @brief What the rover did on a tick (the owner's log).
    enum class GangRoverEvent : uint8_t { None, Materialised, Parked, Defeated, Reformed };

    /// @brief The brain's rules for a gang on a trail: the rover parks and re-forms it, not StepGang.
    GangRules RovingGangRules();

    /// @brief One tick of the gang's way, before StepGang. `world`: the world whose window holds the gang's place, or null
    /// when none does. It materialises a gang near a player once the voxels under every living member are there, moves
    /// the members' homes along the trail, holds the clock while one fights or trails, parks, and re-forms after a defeat
    /// at the camp farthest from every player. StepGang follows only while `rover.present`.
    GangRoverEvent StepGangRover(GangRover& rover, GoblinSet& gang, GangState& state, const voxel::SmugglerRoute& route, const voxel::World* world,
                                 std::span<const GoblinTarget> players, uint32_t tick, const GangRouteRules& rules = {});

    /// @brief Puts the clock at `clock` at `tick` (scripts and tests).
    void SetGangClock(GangRover& rover, const voxel::SmugglerRoute& route, uint32_t clock, uint32_t tick, const GangRouteRules& rules = {});

    /// @brief "camp 2 of 6", "on the trail to lookout 3 of 6, 412 m along": a place in words (the `Gang:` lines).
    std::string DescribeGangPlace(const voxel::SmugglerRoute& route, const GangPlace& place);
}
