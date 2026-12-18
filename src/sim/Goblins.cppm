module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

export module vortex.sim:goblins;

import vortex.voxel;
import :player;
import :rules;
import :combat;
import :zones;
import :cast;
import :spell;

// The goblins of the dungeon (engine/docs/design/characters.md "Goblins"): health, a small brain and kinematic movement on
// the voxels. A session server steps them (net::Server, damage through DealDamage); the offline game steps the same code.
// Nothing here is replicated by the opSeq stream: a client draws the server's `Goblins` messages. A chief's slam pushes
// players through an Impulse zone (GoblinSlamZone), which the caller starts when the wind-up starts.

export namespace vortex::sim {

    enum class GoblinState : uint8_t { Idle = 0, Chase = 1, Attack = 2, Flee = 3, Return = 4, Dead = 5 };
    inline constexpr uint8_t kMaxGoblinState = 5;
    const char* ToString(GoblinState state);

    /// @brief A chief's special attack and its phase. Wire values (net::GoblinRecord::action).
    enum class GoblinAction : uint8_t {
        None = 0,
        SlamWindup = 1,    ///< it stands with the club raised; the slam lands at the phase's end
        Slam = 2,          ///< the slam landed; it stands and recovers
        ChargeWindup = 3,  ///< it crouches and turns to its target; the charge starts at the phase's end
        Charge = 4,        ///< it runs straight along the locked direction until it hits, is blocked or has run its length
        // [foe-3] The gang's attacks (enemies.md "[foe-3] and [foe-4]: the roving gang of smugglers"): a wind-up (the telegraph), then a recovery.
        ThrowWindup = 5,   ///< it raises its pot, bomb, sack or keg (the foe's kind says which)
        Throw = 6,         ///< it threw: the item flies (a FoeThrow); it recovers
        NetWindup = 7,     ///< the trapper spins its net overhead
        CleaveWindup = 8,  ///< the leader draws its blade back
        Cleave = 9,        ///< the cleave landed; it recovers
        HornWindup = 10,   ///< the leader blows its rally horn
        Horn = 11,         ///< the horn sounded: the gang's cooldowns run faster
    };
    inline constexpr uint8_t kMaxGoblinAction = 11;
    const char* ToString(GoblinAction action);

    /// @brief [foe-2] The kind of a foe. Wire values (net::GoblinRecord::kind). The goblins of the dungeon are Goblin and
    /// Chief; the roving gang's roles follow (enemies.md "[foe-3] and [foe-4]: the roving gang of smugglers").
    enum class FoeKind : uint8_t { Goblin = 0, Chief = 1, Potter = 2, Lookout = 3, Trapper = 4, Powderman = 5, Leader = 6 };
    inline constexpr uint8_t kMaxFoeKind = 6;
    const char* ToString(FoeKind kind);
    /// @brief A member of the smugglers' gang (Potter to Leader).
    constexpr bool IsGangKind(FoeKind kind) { return static_cast<uint8_t>(kind) >= static_cast<uint8_t>(FoeKind::Potter); }

    /// @brief [foe-3] What a gang member's attack is. Wire values (net::FoeThrow::item, sim::GoblinHit::item).
    enum class GangItem : uint8_t { None = 0, FirePot = 1, Smoke = 2, Caltrops = 3, Net = 4, Keg = 5, Cleave = 6, Horn = 7 };
    inline constexpr uint8_t kMaxGangItem = 7;
    const char* ToString(GangItem item);

    struct GoblinRules {
        float chaseSpeed = 3.8f;      ///< m/s (a player walks at 3.8, runs at 7)
        float walkSpeed = 1.8f;       ///< m/s, back home and idle steps
        float fleeSpeed = 4.2f;
        float sight = 16.0f;          ///< metres to notice a player with a clear line
        float lose = 22.0f;           ///< metres at which a chase gives up
        float reach = 1.4f;           ///< metres from feet to feet for a hit
        float leash = 30.0f;          ///< metres from home a goblin never passes
        int16_t hit = 9, chiefHit = 15;
        uint16_t attackTicks = 42;    ///< ticks between swings (one goblin: 12.9 health a second, a player of 100 lasts 7.8 s)
        int16_t health = 50, chiefHealth = 360;   ///< [foe-1] the chief: 3x its 120 of before
        uint16_t fleeTicks = 150;     ///< a retreat's length; then the goblin comes back to its target
        uint8_t retreatPercent = 40;  ///< a goblin (never the chief) retreats once per life at this health or less
        uint16_t retreatHealTicks = 15;   ///< +1 health per this many ticks of a retreat
        float coverDistance = 5.0f;   ///< metres to the cover points a retreat tests (7 rays at most, once)
        float flankRing = 2.5f;       ///< metres from the target to the flank points while farther than flankNear
        float flankNear = 4.0f;
        uint16_t sightEveryTicks = 10;
        uint16_t lostTicks = 180;     ///< no line of sight this long: back home
        uint32_t corpseTicks = 600;   ///< a dead goblin lies this long, then is gone
        uint32_t respawnTicks = 10800;   ///< no player within `emptyRadius` of the middle this long: the dead come back
        float emptyRadius = 60.0f;
        float stepUp = 0.6f, dropMax = 1.0f;
        float height = 1.1f, radius = 0.35f;
        float wadeDepth = 0.9f;       ///< metres: no step to a floor with water over it at this height (swimming.md "Foes")
        /// [foe-1] The chief is 1.5x larger: its collider and hit volume (GoblinSize), and its figure's scale on the client.
        float chiefHeight = 1.65f, chiefRadius = 0.53f, chiefScale = 1.5f;
        // The chief's slam: a wind-up, then damage and a push round its feet ([foe-1]: larger with the body).
        float slamTrigger = 3.0f;     ///< metres to the target to start it
        float slamRadius = 4.0f;      ///< metres (horizontal) round the feet, within slamHalfHeight up or down
        float slamHalfHeight = 1.5f;
        uint16_t slamWindupTicks = 48, slamRecoverTicks = 24, slamCooldownTicks = 300;
        int16_t slamDamage = 24, slamRimDamage = 8;   ///< at the centre and at the rim (linear between)
        int16_t slamPush = 1100, slamLift = 450;      ///< cm/s at the centre (the Impulse zone's strengths)
        // The chief's charge: a wind-up, then a straight run.
        float chargeMin = 5.0f, chargeMax = 13.0f;    ///< metres to the target to start it
        uint16_t chargeWindupTicks = 42, chargeMaxTicks = 54, chargeCooldownTicks = 420;
        uint16_t chargeLockTicks = 8;                 ///< the direction is locked this many ticks before the run
        float chargeSpeed = 10.0f;                    ///< m/s
        float chargeOvershoot = 2.5f;                 ///< metres past the target's place at the lock
        float chargeHitRadius = 1.1f;
        int16_t chargeDamage = 20;
    };

    struct Goblin {
        uint16_t id = 0;              ///< 1.., the index + 1
        glm::vec3 home{0.0f};
        glm::vec3 feet{0.0f};
        float yaw = 0.0f;             ///< radians, as sim::YawRadians
        int16_t health = 0, maxHealth = 0;
        bool chief = false;           ///< kind == FoeKind::Chief
        FoeKind kind = FoeKind::Goblin;   ///< [foe-2]
        /// [foe-2] Party scaling done in this life: the chief's and the leader's health grew with the players near at the
        /// first sight (PartyScaledHealth).
        bool scaled = false;
        GoblinState state = GoblinState::Idle;
        uint8_t target = 0;           ///< slot + 1 of the chased player; 0 = none
        uint32_t stateTick = 0;       ///< the tick the state began
        uint32_t seenTick = 0;        ///< the last tick it saw its target
        uint32_t nextAttack = 0;
        uint8_t attackSeq = 0, hitSeq = 0;   ///< +1 per swing, slam or charge, +1 per hit taken (the clients' animation)
        bool gone = false;            ///< dead and its corpse removed
        bool moving = false;          ///< moved on the last step (the clients' walk)
        bool retreated = false;       ///< it retreated in this life (a goblin retreats once)
        bool coverFound = false;      ///< the retreat's cover point is chosen
        glm::vec3 cover{0.0f};        ///< where the retreat goes
        uint32_t hurtTick = 0;        ///< the last tick it took damage
        GoblinAction action = GoblinAction::None;
        uint32_t actionEnd = 0;       ///< the tick the action's phase ends
        uint32_t nextSlam = 0, nextCharge = 0;
        glm::vec2 chargeDir{0.0f, -1.0f};
        float chargeLeft = 0.0f;      ///< metres the charge may still run
        int8_t detour = 0;            ///< the side (+1 left, -1 right) it follows a wall on; 0 when the way is open
        // [foe-3] A gang member's attacks: the tick each of its two attack rows is ready again, the row it winds up and
        // the point it aims at (a thrower's target's feet at the wind-up's start, the keg's cluster middle).
        std::array<uint32_t, 2> nextUse{};
        uint8_t attackRow = 0;
        glm::vec3 aim{0.0f};
        /// Sixteenths taken off every step while frosted (magic.md "Frost"); its owner sets it each tick (SlowFrostedFoes).
        uint8_t slowQ = 0;
    };

    /// @brief A goblin's capsule (feet up): the collider of its step, its hit volume for rays, blasts and spells.
    struct GoblinBody {
        float height = 1.1f, radius = 0.35f;
    };
    /// @brief [foe-3] A gang member's capsule: people, not goblins (the leader a little larger).
    inline constexpr GoblinBody kGangBody{1.75f, 0.35f};
    inline constexpr GoblinBody kLeaderBody{1.85f, 0.4f};
    /// @brief [foe-1] The capsule of `goblin`: the chief's pair (chiefHeight, chiefRadius) for the chief, kGangBody or
    /// kLeaderBody for a gang member, else height, radius.
    GoblinBody GoblinSize(const GoblinRules& rules, const Goblin& goblin);
    /// @brief A living player as the goblins see it.
    struct GoblinTarget {
        uint8_t player = 0;           ///< slot + 1
        glm::vec3 feet{0.0f};
        bool alive = true;
    };

    /// @brief A goblin's swing, slam or charge that met a player.
    struct GoblinHit {
        uint16_t goblin = 0;
        uint8_t player = 0;           ///< slot + 1
        int16_t amount = 0;
        GoblinAction kind = GoblinAction::None;   ///< None for a swing, Slam or Charge
        GangItem item = GangItem::None;           ///< [foe-3] a gang member's attack (kind None then)
        uint8_t by = 0;                           ///< [foe-7] slot + 1 of the player who shoved or set off the keg; 0 the gang's own
    };

    /// @brief A slam's wind-up started: it lands at `landTick` round `centre` (the chief's feet, which do not move).
    struct GoblinSlam {
        uint16_t goblin = 0;
        uint32_t landTick = 0;
        glm::vec3 centre{0.0f};
    };

    struct GoblinSet {
        std::vector<Goblin> goblins;
        /// [foe-3] The id of goblins[0]: ids are firstId.. in order. The dungeon's set starts at 1, a gang's after it, so
        /// one id names one foe in DamageEvent::goblin, the stoppers and the wire.
        uint16_t firstId = 1;
        glm::vec3 middle{0.0f};
        uint32_t emptySince = 0;      ///< the tick no player was near the middle any more; 0 = a player is near
        uint32_t respawns = 0;
        uint32_t kills = 0;
        uint32_t sightChecks = 0;     ///< world rays cast for lines of sight and cover (the per-tick cost)
        uint32_t slams = 0, charges = 0, retreats = 0;
    };

    /// @brief The spell stoppers of the living goblins (CastSpell's `stoppers`, RunScheduled's goblin targets), each
    /// with its GoblinSize.
    std::vector<SpellStopper> GoblinStoppers(const GoblinSet& set, const GoblinRules& rules = {});

    /// @brief One goblin per home, full health, idle (ids 1..N in the homes' order).
    GoblinSet MakeGoblins(std::span<const voxel::GoblinHome> homes, const glm::vec3& middle, const GoblinRules& rules = {});

    /// @brief One tick of every goblin: sight, the brain, movement, swings and specials (`hits`, in goblin order),
    /// corpses and the respawn. `players` are the players that may be seen (dead ones are ignored). A slam whose wind-up
    /// starts in this tick is added to `slams` (when not null): the caller starts its GoblinSlamZone.
    void StepGoblins(GoblinSet& set, const voxel::World& world, std::span<const GoblinTarget> players, uint32_t tick, float dt,
                     std::vector<GoblinHit>& hits, const GoblinRules& rules = {}, std::vector<GoblinSlam>* slams = nullptr);

    /// @brief [foe-3] The foe of id `id` in `set` (nullptr when the set holds none).
    Goblin* FindFoe(GoblinSet& set, uint16_t id);
    const Goblin* FindFoe(const GoblinSet& set, uint16_t id);

    /// @brief [foe-2] Party scaling (enemies.md open question 3): `base` x (1 + 0.75 x (players - 1)), players counted up to
    /// 4 (x 3.25 at most). Integers: base x (4 + 3 (n - 1)) / 4.
    int16_t PartyScaledHealth(int16_t base, uint32_t players);
    /// @brief [foe-2] Scales a chief's or a leader's health once per life by the living players within `radius` of it
    /// (health keeps its fraction). True if it changed.
    bool ScaleForParty(Goblin& goblin, std::span<const GoblinTarget> players, float radius = 30.0f);

    /// @brief [foe-3] Kinematic footing on the voxels for any foe (the goblins' own movement, shared with the gang): the
    /// walkable ids are read once.
    class FoeGround {
    public:
        explicit FoeGround(const voxel::World& world);
        /// The chunk under the feet and 2 chunks below are loaded (an unloaded chunk reads as air).
        bool Loaded(const glm::vec3& feet) const;
        /// Falls when the floor went (a blast under it): 0.5 m a tick at most.
        void Settle(Goblin& goblin) const;
        /// Moves by `delta` (x, z metres) on the floor with `body`'s capsule, sliding and following walls. True if it moved.
        bool Move(Goblin& goblin, glm::vec2 delta, const GoblinBody& body, bool slide = true) const;
        /// A clear line from `a` to `b` (0.3 m of slack at the end).
        bool Sight(const glm::vec3& a, const glm::vec3& b) const;
        /// No solid voxel on the whole line from `a` to `b` (leaves, films and liquids let it pass).
        bool Clear(const glm::vec3& a, const glm::vec3& b) const;
        /// The floor in the column at `xz` from `top` down to `bottom` metres.
        bool Floor(glm::vec2 xz, float top, float bottom, float& floor) const;
    private:
        const voxel::World& m_World;
        std::array<bool, 256> m_Walkable{};
        GoblinRules m_Rules;
    };

    /// @brief Sets each foe's slowQ: SpellTable::frostSlowQ while `ctx` holds its Frost, else 0. Call it before the foes' step.
    void SlowFrostedFoes(GoblinSet& set, const CastContext& ctx, const SpellTable& table);

    /// @brief Takes `amount` from goblin `id` (a living one); `source` (slot + 1) becomes its target. True if it died now.
    bool DamageGoblin(GoblinSet& set, uint16_t id, int16_t amount, uint8_t source, uint32_t tick, const GoblinRules& rules = {});

    /// @brief The ticks left in the goblin's action phase at `tick` (0 without an action).
    uint32_t ActionTicksLeft(const Goblin& goblin, uint32_t tick);

    /// @brief The slam's damage to a player with feet at `feet`: slamDamage at the centre to slamRimDamage at slamRadius
    /// (horizontal), 0 outside the radius or past slamHalfHeight up or down.
    int16_t GoblinSlamDamageAt(const glm::vec3& centre, const glm::vec3& feet, const GoblinRules& rules = {});

    /// @brief The slam's push as an Impulse zone (a y-cylinder of slamRadius and slamHalfHeight round the centre, on
    /// `landTick` only, every team), zoneId 0: the caller takes an id. Integers in q = 1/16 voxel.
    Zone GoblinSlamZone(const GoblinSlam& slam, float voxelSize, const GoblinRules& rules = {});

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
    /// @brief Damage round a point: `centre` damage at the point, 0 at `radius` metres from the goblin's middle (feet + half
    /// its GoblinSize height).
    void GoblinsNear(const GoblinSet& set, const glm::vec3& point, float radius, int16_t centre, std::vector<GoblinDamage>& out,
                     const GoblinRules& rules = {});

    /// @brief Living goblins (not Dead).
    uint32_t LivingGoblins(const GoblinSet& set);

    /// @brief The blood stage of a goblin's figure: 0 above 3/4 of its health, 1 above 1/2, 2 above 1/4, else 3.
    uint8_t GoblinBloodStage(int health, int maxHealth);
}
