module;

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

export module vortex.sim:goblins;

import vortex.voxel;
import :player;
import :rules;
import :combat;

// The goblins of the dungeon (engine/docs/design/characters.md "Goblins"): health, a small brain and kinematic movement on
// the voxels. A session server steps them (net::Server, damage through DealDamage); the offline game steps the same code.
// Nothing here is replicated by the opSeq stream: a client draws the server's `Goblins` messages.

export namespace vortex::sim {

    enum class GoblinState : uint8_t { Idle = 0, Chase = 1, Attack = 2, Flee = 3, Return = 4, Dead = 5 };
    inline constexpr uint8_t kMaxGoblinState = 5;
    const char* ToString(GoblinState state);

    struct GoblinRules {
        float chaseSpeed = 2.6f;      ///< m/s
        float walkSpeed = 1.4f;       ///< m/s, back home and idle steps
        float fleeSpeed = 3.0f;
        float sight = 14.0f;          ///< metres to notice a player with a clear line
        float lose = 20.0f;           ///< metres at which a chase gives up
        float reach = 1.4f;           ///< metres from feet to feet for a hit
        float leash = 30.0f;          ///< metres from home a goblin never passes
        int16_t hit = 6, chiefHit = 12;
        uint16_t attackTicks = 60;
        int16_t health = 50, chiefHealth = 120;
        uint16_t fleeTicks = 180;
        uint16_t sightEveryTicks = 10;
        uint16_t lostTicks = 180;     ///< no line of sight this long: back home
        uint32_t corpseTicks = 600;   ///< a dead goblin lies this long, then is gone
        uint32_t respawnTicks = 10800;   ///< no player within `emptyRadius` of the middle this long: the dead come back
        float emptyRadius = 60.0f;
        float stepUp = 0.6f, dropMax = 1.0f;
        float height = 1.1f, radius = 0.35f;
    };

    struct Goblin {
        uint16_t id = 0;              ///< 1.., the index + 1
        glm::vec3 home{0.0f};
        glm::vec3 feet{0.0f};
        float yaw = 0.0f;             ///< radians, as sim::YawRadians
        int16_t health = 0, maxHealth = 0;
        bool chief = false;
        GoblinState state = GoblinState::Idle;
        uint8_t target = 0;           ///< slot + 1 of the chased player; 0 = none
        uint32_t stateTick = 0;       ///< the tick the state began
        uint32_t seenTick = 0;        ///< the last tick it saw its target
        uint32_t nextAttack = 0;
        uint8_t attackSeq = 0, hitSeq = 0;   ///< +1 per swing, +1 per hit taken (the clients' animation)
        bool gone = false;            ///< dead and its corpse removed
        bool moving = false;          ///< moved on the last step (the clients' walk)
    };

    /// @brief A living player as the goblins see it.
    struct GoblinTarget {
        uint8_t player = 0;           ///< slot + 1
        glm::vec3 feet{0.0f};
        bool alive = true;
    };

    /// @brief A goblin's swing that met a player.
    struct GoblinHit {
        uint16_t goblin = 0;
        uint8_t player = 0;           ///< slot + 1
        int16_t amount = 0;
    };

    struct GoblinSet {
        std::vector<Goblin> goblins;
        glm::vec3 middle{0.0f};
        uint32_t emptySince = 0;      ///< the tick no player was near the middle any more; 0 = a player is near
        uint32_t respawns = 0;
        uint32_t kills = 0;
        uint32_t sightChecks = 0;     ///< world rays cast for lines of sight (the per-tick cost)
    };

    /// @brief One goblin per home, full health, idle (ids 1..N in the homes' order).
    GoblinSet MakeGoblins(std::span<const voxel::GoblinHome> homes, const glm::vec3& middle, const GoblinRules& rules = {});

    /// @brief One tick of every goblin: sight, the brain, movement, swings (`hits`, in goblin order), corpses and the
    /// respawn. `players` are the players that may be seen (dead ones are ignored).
    void StepGoblins(GoblinSet& set, const voxel::World& world, std::span<const GoblinTarget> players, uint32_t tick, float dt,
                     std::vector<GoblinHit>& hits, const GoblinRules& rules = {});

    /// @brief Takes `amount` from goblin `id` (a living one); `source` (slot + 1) becomes its target. True if it died now.
    bool DamageGoblin(GoblinSet& set, uint16_t id, int16_t amount, uint8_t source, uint32_t tick, const GoblinRules& rules = {});

    /// @brief The living goblin a ray from `eye` along `dir` meets first within `maxDistance` (0 = none) and the distance.
    uint16_t RayGoblin(const GoblinSet& set, const glm::dvec3& eye, const glm::vec3& dir, double maxDistance, double& distance,
                       const GoblinRules& rules = {});

    /// @brief The damage a blast at `centreQ` (1/16 voxel) deals to each living goblin (BlastDamageAt with the goblin's
    /// size), in goblin order; amounts of 0 are left out.
    struct GoblinDamage {
        uint16_t goblin = 0;
        int16_t amount = 0;
    };
    void GoblinsInBlast(const GoblinSet& set, const BlastDamageRule& rule, const glm::ivec3& centreQ, float voxelSize,
                        std::vector<GoblinDamage>& out, const GoblinRules& rules = {});
    /// @brief A spell's damage round a point: `centre` damage at the point, 0 at `radius` metres.
    void GoblinsNear(const GoblinSet& set, const glm::vec3& point, float radius, int16_t centre, std::vector<GoblinDamage>& out);

    /// @brief Living goblins (not Dead).
    uint32_t LivingGoblins(const GoblinSet& set);
}
