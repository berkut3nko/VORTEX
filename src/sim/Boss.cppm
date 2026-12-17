module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <vector>

export module vortex.sim:boss;

import vortex.fx;
import vortex.voxel;
import :combat;
import :cast;
import :goblins;
import :zones;

// The dragon of the summit tower (engine/docs/design/summit-tower.md "The fight"): one large foe with a timetable instead
// of a body. Its place at a tick is a pure function of BossView (BossStanceAt), so the server finds its hit volumes and a
// client draws it from the same few numbers. The server owns the fight: StepBoss moves the timetable, picks the attacks
// and gives the hits; the offline game steps the same code. No randomness: every choice follows from the view, the
// counters and the players.

export namespace vortex::sim {

    /// @brief What the dragon does. Wire values (net::BossStatus).
    enum class BossState : uint8_t {
        Away = 0,       ///< no fight: the ambient dragon flies its route
        Arrive = 1,     ///< it comes down from the route to the perch
        Perch = 2,      ///< it lies on the perch and waits
        Wake = 3,       ///< somebody stands on the arena: it rises and roars
        Launch = 4,     ///< from `place` up to the lap (it joins it at `angle`)
        Lap = 5,        ///< round the tower from `angle`; it strafes
        Approach = 6,   ///< from the lap at `angle` to the cling place `place`
        Cling = 7,      ///< on the rim at `place`; it bites and breathes
        Land = 8,       ///< from the lap at `angle` to the middle; its landing pushes and hurts
        Charge = 9,     ///< in the middle, its throat glows: the warning of the fire
        Fire = 10,      ///< the fire covers the floor
        Fall = 11,      ///< slain: from `at` down to the middle
        Dead = 12,      ///< it lies in the middle
        Return = 13,    ///< the party lost: from `at` back to the perch
        Leave = 14,     ///< nobody came: from the perch back to its route
        Gone = 15,      ///< slain: no dragon in the sky until it comes again
    };
    inline constexpr uint8_t kMaxBossState = 15;
    const char* ToString(BossState state);

    /// @brief An attack. Wire values (BossAttack::kind, up to kMaxBossAttack).
    enum class BossAttackKind : uint8_t {
        None = 0,
        Strafe = 1,   ///< in the lap: a strip of fire from `from` to `to`
        Bite = 2,     ///< in the cling: the jaws close on `from`
        Breath = 3,   ///< in the cling: a cone that sweeps past `from`
        Stomp = 4,    ///< the landing (BossHit only: its tell is the Land state)
        Floor = 5,    ///< the fire over the floor and on a burning island (BossHit only)
    };
    inline constexpr uint8_t kMaxBossAttack = 3;
    const char* ToString(BossAttackKind kind);

    struct BossAttack {
        BossAttackKind kind = BossAttackKind::None;
        uint32_t start = 0;   ///< the wind-up begins: the tell shows
        uint32_t hit = 0;     ///< the first tick it hurts
        uint32_t end = 0;     ///< the tick after the last one
        glm::vec3 from{0.0f}, to{0.0f};
        friend bool operator==(const BossAttack&, const BossAttack&) = default;
    };

    inline constexpr int kBossIslands = 8;
    inline constexpr uint8_t kBossCentre = 4, kBossPerch = 5;   ///< BossView::place past the 4 cling places
    /// The boss's id in DamageEvent::goblin and SpellStopper::goblin, after the goblins' and the gang's.
    inline constexpr uint16_t kBossId = 3001;

    /// @brief All a client needs to draw the fight. Wire: net::BossStatus.
    struct BossView {
        BossState state = BossState::Away;
        uint32_t start = 0, end = 0;      ///< the state's ticks; `end` 0: until something happens
        uint8_t place = kBossPerch;       ///< the cling place 0-3, kBossCentre or kBossPerch
        float angle = 0.0f;               ///< radians round the middle (x = cos, z = sin): where it is on, leaves or joins the lap
        int8_t direction = 1;             ///< of the lap: +1 or -1 (the sign of the angle's change)
        uint8_t phase = 1;                ///< 1-3, by its health
        int16_t health = 0, maxHealth = 0;
        bool sealed = false;              ///< the way in is shut
        BossAttack attack;
        glm::vec3 at{0.0f};               ///< Fall and Return: where they begin
        std::array<uint32_t, kBossIslands> islandBurn{};   ///< the tick each island burns from in this fire; 0: nobody stood on it
        friend bool operator==(const BossView&, const BossView&) = default;
    };

    /// @brief The fight's numbers (summit-tower.md "The fight's numbers").
    struct BossRules {
        int16_t health = 2000;                 ///< for one player (PartyScaledHealth)
        float lapRadius = 48.0f, lapHeight = 12.0f, lapSwell = 2.0f, lapSpeed = 22.0f;   ///< m over the floor, m/s
        uint16_t wakeTicks = 180, launchTicks = 100, approachTicks = 110, landTicks = 140, fallTicks = 90, returnTicks = 200;
        uint16_t chargeTicks = 180, fireTicks = 240;
        std::array<uint16_t, 3> lapTicks{720, 600, 480}, clingTicks{720, 600, 480};       ///< by phase
        std::array<uint16_t, 3> strafeEvery{240, 200, 160}, clingAttackEvery{150, 130, 110};
        std::array<uint16_t, 3> islandTicks{150, 130, 100};   ///< from the first foot on an island to its fire
        uint16_t minPerchTicks = 60;           ///< it lies at least this long before it wakes
        uint32_t deadTicks = 1800, goneTicks = 36000, leaveTicks = 3600;
        uint16_t lostTicks = 180;              ///< nobody alive on the arena this long: the party lost
        // The strafe.
        uint16_t strafeWindup = 60, strafeBurn = 120, strafePulse = 30;
        float strafeHalfLength = 7.0f, strafeHalfWidth = 2.0f;
        int16_t strafeHit = 14, strafeLinger = 5;
        // The bite.
        uint16_t biteWindup = 42, biteRecover = 24;
        float biteReach = 10.0f, biteRadius = 3.2f;   ///< m from the neck's root to the point; round the point
        int16_t biteDamage = 28;
        // The breath.
        uint16_t breathWindup = 60, breathTicks = 90, breathPulse = 15;
        float breathRange = 22.0f, breathHalfAngle = 0.25f, breathSweep = 0.61f;
        int16_t breathDamage = 6;
        // The landing.
        float stompRadius = 7.0f, stompPushRadius = 9.0f;
        int16_t stompDamage = 18, stompPush = 1000, stompLift = 450;
        uint16_t stompLead = 45;               ///< ticks before the landing that its push goes out (the zone lead)
        // The fire over the floor.
        float fireHeight = 2.0f;               ///< m over the floor and over a burning island
        uint16_t fireSpread = 45;              ///< ticks from the middle to the rim
        uint16_t firePulse = 20;
        int16_t fireDamage = 12;
        // The rules of the party.
        uint16_t respawnTicks = 600;           ///< a member's way back to the gallery
        uint16_t sealAfter = 600, sealOpenTicks = 300, sealShutTicks = 600;   ///< the seal shuts; a late player opens it this long, this rarely
        float leash = 90.0f;                   ///< m from the middle: farther, a player is no member any more
    };

    /// @brief The arena as the fight sees it, from the tower's course. World metres.
    struct BossArena {
        glm::vec3 centre{0.0f};                ///< the floor's middle
        float radius = 22.0f, clear = 12.0f, ledgeFloor = 0.0f, galleryFloor = 0.0f;
        glm::vec3 perch{0.0f};
        std::array<glm::vec3, 4> clings{};
        std::array<voxel::TowerBox, kBossIslands> islands{};   ///< the last: the perch
        voxel::TowerBox gallery, stair, portal, pocket;
        glm::vec3 gather{0.0f};
        bool OnArena(const glm::vec3& feet) const;      ///< on the floor, an island, a ledge or over them
        bool InGallery(const glm::vec3& feet) const;
        bool AtPortal(const glm::vec3& feet) const;     ///< in the gallery, within 6 m of the seal
        /// @brief The box the fight may change: 64 x 64 m round the middle from the gallery's floor up.
        voxel::TowerBox FightBox() const;
    };
    BossArena BossArenaOf(const voxel::SummitTowerCourse& course);

    /// @brief The ambient dragon's route over `land` (ambient.md "The dragon"): round Hollowkeep and the summit (round the
    /// keep alone without one). Not Valid() on a map without a keep. `used` receives what it was built from.
    fx::DragonRoute MakeDragonRoute(const voxel::LandMap& land, const voxel::LandGeneratorSettings& settings, uint32_t seed,
                                    fx::DragonRouteDesc* used = nullptr);

    /// @brief Where the dragon is at `tick` (a fraction between ticks for a picture): a pure function. `ambient` is where
    /// Arrive starts and Leave ends (null: a point 150 m out).
    fx::DragonStance BossStanceAt(const BossView& view, const BossArena& arena, double tick, const fx::DragonRoute* ambient = nullptr,
                                  const BossRules& rules = {});
    /// @brief Whether the fight shows a dragon (else the ambient one flies, or none: Gone).
    constexpr bool BossShown(BossState s) { return s != BossState::Away && s != BossState::Gone; }
    /// @brief Whether a fight runs: from the wake to the fall.
    constexpr bool BossFighting(BossState s) {
        return static_cast<uint8_t>(s) >= static_cast<uint8_t>(BossState::Wake) && static_cast<uint8_t>(s) <= static_cast<uint8_t>(BossState::Fire);
    }
    /// @brief Whether damage counts.
    constexpr bool BossVulnerable(BossState s) { return BossFighting(s) && s != BossState::Wake; }

    /// The launch joins the lap this far (radians) past the angle it leaves from.
    inline constexpr float kBossLaunchAhead = 0.9f;
    /// @brief Where the neck leaves the chest at `view.place`: the bite's reach is measured from it.
    glm::vec3 BossNeckRoot(const BossView& view, const BossArena& arena);
    /// @brief The breath's direction (x, z; unit) at `tick` of a Breath.
    glm::vec2 BossBreathDirection(const BossView& view, const BossArena& arena, double tick, const BossRules& rules = {});
    /// @brief The fire's front at `tick` of Fire: metres from the middle (0 outside the state).
    float BossFireFront(const BossView& view, double tick, const BossRules& rules = {});
    /// @brief Whether a player with feet at `feet` burns in the floor's fire at `tick`.
    bool BossFireHolds(const BossView& view, const BossArena& arena, const glm::vec3& feet, uint32_t tick, const BossRules& rules = {});
    /// @brief The island whose top is under `feet` (at most `over` metres), or -1.
    int BossIslandAt(const BossArena& arena, const glm::vec3& feet, float over);

    /// @brief The dragon's hit volumes: balls along the head, the neck and the body, all with the id kBossId, one after the
    /// other (a hit on several counts once). None once it is slain.
    std::vector<SpellStopper> BossStoppers(const BossView& view, const BossArena& arena, uint32_t tick, const fx::DragonRoute* ambient = nullptr,
                                           const BossRules& rules = {});
    /// @brief The most a blast at `centreQ` (1/16 voxel) deals to one of the volumes.
    int16_t BossBlastDamage(std::span<const SpellStopper> volumes, const BlastDamageRule& rule, const glm::ivec3& centreQ, float voxelSize);
    /// @brief Whether a ray meets a volume within `maxDistance`, and where.
    bool RayBoss(std::span<const SpellStopper> volumes, const glm::dvec3& eye, const glm::vec3& dir, double maxDistance, double& distance);

    /// @brief The fight's state on its owner.
    struct Boss {
        BossView view;
        uint32_t members = 0;             ///< bit: slot of a player who stood on the arena in this fight
        uint8_t cycle = 0;                ///< the next entry of the phase's list of cling and fire
        uint8_t aim = 0;                  ///< turns through the living players on the arena
        uint32_t nextAttack = 0;
        uint32_t emptySince = 0;          ///< nobody alive on the arena, or near the perch
        uint32_t fightStart = 0;
        uint32_t sealOpenUntil = 0, sealShutSince = 0;
        bool stompSent = false;
        bool dirty = false;               ///< a fight changed the arena and it is not made new yet
        glm::vec3 strafeMouth{0.0f};      ///< where the strafe's fire came from: cover is measured from it
        // Counters.
        uint32_t fights = 0, wins = 0, losses = 0, attacks = 0, fires = 0, hits = 0, damageTaken = 0;
        std::array<uint32_t, 6> hitsBy{};   ///< by BossAttackKind
        uint32_t lastWinTicks = 0;        ///< the length of the last won fight
        bool Member(uint8_t player) const { return player != 0 && player <= 32 && (members >> (player - 1) & 1u) != 0; }
    };

    struct BossHit {
        uint8_t player = 0;               ///< slot + 1
        int16_t amount = 0;
        BossAttackKind kind = BossAttackKind::None;
    };

    /// @brief What a step asks of its owner.
    struct BossEvents {
        std::vector<BossHit> hits;
        std::vector<Zone> zones;          ///< zoneId 0: the owner takes an id; each starts stompLead ticks on
        std::vector<uint8_t> rescues;     ///< members under the gallery's floor (slot + 1): back to BossArena::gather
        bool started = false, lost = false;
        bool reset = false;               ///< make the fight's box new again
    };

    /// @brief One tick. `players`: every player near, dead ones too. `world` answers for cover.
    void StepBoss(Boss& boss, const BossArena& arena, const voxel::World& world, std::span<const GoblinTarget> players, uint32_t tick,
                  BossEvents& events, const fx::DragonRoute* ambient = nullptr, const BossRules& rules = {});
    /// @brief Takes `amount` from the dragon when `source` (slot + 1) is a member and it is vulnerable: the health taken.
    /// `killed` is set when it died now.
    int16_t DamageBoss(Boss& boss, const BossArena& arena, int16_t amount, uint8_t source, uint32_t tick, bool& killed, const BossRules& rules = {});
}
