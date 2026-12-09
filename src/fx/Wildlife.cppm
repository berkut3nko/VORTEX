module;

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <span>
#include <utility>
#include <vector>

export module vortex.fx:wildlife;

// Wildlife of docs/design/ambient.md "Wildlife" ([amb-4], [amb-5]): the brain of rabbits and deer, their herds and the
// butterflies. Presentation only and GPU-free: nothing in the simulation reads them. [amb-5] Every client of a session
// shows the same animals: a herd cell's animals come from the seed and the cell alone, and where one is comes from its
// plan at the session's time (HerdPoseAt); only a flight from a player or a blast is each client's own. The brain's
// random numbers are a hash of the animal's id and its step counter: no global state.
export namespace vortex::fx {

    enum class AnimalKind : uint8_t { Rabbit = 0, Deer = 1 };
    enum class AnimalState : uint8_t { Graze = 0, Walk = 1, Flee = 2, Dead = 3 };

    /// @brief How a kind moves and notices (ambient.md "Wildlife").
    struct AnimalSpec {
        float walkSpeed = 1.0f;      ///< m/s
        float fleeSpeed = 6.0f;      ///< m/s
        float notice = 9.0f;         ///< m: the player this near starts a flight
        float safe = 30.0f;          ///< m: a flight ends this far from its threat
        float turnRate = 6.0f;       ///< rad/s
        float maxFlee = 6.0f;        ///< s: the longest flight
        float maxStep = 0.6f;        ///< m of ground height a step of 0.5 m may climb or drop
    };
    AnimalSpec SpecOf(AnimalKind kind);

    /// @brief [amb-5] One animal of a herd cell: what it is and where it lives, from the seed and the cell alone.
    struct HerdAnimal {
        uint32_t id = 0;             ///< the top bit set (a free animal's id has it clear)
        AnimalKind kind = AnimalKind::Rabbit;
        glm::vec2 home{0.0f};        ///< x, z
    };

    /// @brief [amb-5] Where a herd animal's plan has it at one moment: its x, z, its facing, its pace (0 grazing).
    struct HerdPose {
        glm::vec2 at{0.0f};
        float yaw = 0.0f;
        float speed = 0.0f;
    };

    struct Animal {
        uint32_t id = 0;
        AnimalKind kind = AnimalKind::Rabbit;
        AnimalState state = AnimalState::Graze;
        glm::vec3 position{0.0f};    ///< world metres; y on the ground
        float yaw = 0.0f;            ///< as sim::YawRadians: 0 faces -z
        float speed = 0.0f;          ///< m/s, smoothed
        glm::vec2 target{0.0f};      ///< Walk: the x, z it walks to
        glm::vec2 threat{0.0f};      ///< Flee: the x, z it runs from
        float timer = 0.0f;          ///< s left in the state
        float deadAge = 0.0f;
        float groundAge = 0.0f;      ///< s since its ground height was last sampled (a still animal re-samples it)
        uint32_t step = 0;           ///< the random numbers' counter
        bool herd = false;           ///< [amb-5] it follows `plan` (HerdPoseAt); false: a free animal (scripts, tests)
        bool offPlan = false;        ///< [amb-5] after a flight: it walks back to where its plan is now
        HerdAnimal plan;
    };

    /// @brief What the ground is at x, z: walkable (land, not water), its height, and whether it is forest.
    struct GroundSample {
        bool walkable = false;
        float y = 0.0f;
        bool forest = false;
    };
    using GroundQuery = std::function<GroundSample(float x, float z)>;

    struct WildBlast {
        glm::vec3 center{0.0f};
        float radius = 0.0f;
    };

    /// @brief The threats of one step.
    struct WildlifeSenses {
        bool hasPlayer = false;
        glm::vec3 player{0.0f};              ///< the viewer: the herds round it are out
        std::span<const glm::vec3> others;   ///< [amb-5] the other players' feet: they scare animals too
        std::span<const WildBlast> blasts;   ///< the blasts since the last step
    };

    inline constexpr float kBlastScareDistance = 30.0f;   ///< m: a blast this near makes an animal flee
    inline constexpr float kGroundRecheck = 0.5f;          ///< s: a still animal samples the ground under it this often
    inline constexpr float kBlastKillMargin = 1.0f;       ///< m: inside the blast's radius plus this, an animal dies

    struct StepEvents {
        bool fled = false;     ///< it started a flight this step
        bool killed = false;   ///< a blast killed it this step
    };

    /// @brief One step of `dt` seconds (at most 0.25 s is taken).
    StepEvents StepAnimal(Animal& animal, float dt, const WildlifeSenses& senses, const GroundQuery& ground);
    /// @brief [amb-5] One step of a herd animal whose plan is at `plan` now: on its plan it stands where the plan says
    /// (on the ground the query finds there); it flees as StepAnimal; after a flight it walks back to its plan at twice
    /// its walking pace and is on it again within 0.5 m.
    StepEvents StepHerdAnimal(Animal& animal, const HerdPose& plan, float dt, const WildlifeSenses& senses, const GroundQuery& ground);

    /// @brief A uniform number in [0, 1) from the animal's id and counter (advances the counter).
    float AnimalRandom(Animal& animal);

    struct WildlifeConfig {
        float cell = 48.0f;          ///< [amb-5] m: the side of a herd cell
        float groupChance = 0.55f;   ///< a forest cell's chance of a group
        float deerChance = 0.35f;    ///< a group's chance of being deer (1-3) and not rabbits (1-2)
        float active = 70.0f;        ///< m: a cell whose middle is this near the viewer has its animals out
        float leave = 84.0f;         ///< m: an animal whose cell's middle is farther goes
        float despawn = 80.0f;       ///< m: a free animal farther from the viewer goes
        float gone = 180.0f;         ///< s: a herd animal a blast killed stays away this long on this client
        uint32_t seed = 1;           ///< the session's: the region seed
    };

    /// @brief [amb-5] The animals of herd cell `cell` (x, z in cells of `config.cell` m): none, 1-2 rabbits or 1-3 deer
    /// round a home on walkable forest ground. From the seed, the cell and `site` alone: give it a query that is the same
    /// on every client (the land map, not the voxels a client has loaded).
    void HerdOfCell(const WildlifeConfig& config, glm::ivec2 cell, const GroundQuery& site, std::vector<HerdAnimal>& out);
    /// @brief [amb-5] Where the plan of `animal` has it at `time` (s; the session's tick time): it grazes at a spot near
    /// its home for 3-8 s, walks to the next spot at its walking pace and grazes there until the next period (a rabbit's
    /// 20 s, a deer's 24 s; each animal's periods start at its own offset). Spots lie within 5 m (a rabbit) or 9 m (a
    /// deer) of the home on ground `site` calls walkable, else at the home.
    HerdPose HerdPoseAt(const HerdAnimal& animal, double time, const GroundQuery& site);

    /// @brief What happened to an animal in an Update (the game makes, moves or removes its figure).
    struct WildlifeEvent {
        enum class Kind : uint8_t { Spawned, Fled, Killed, Removed } kind = Kind::Spawned;
        uint32_t id = 0;
        AnimalKind animal = AnimalKind::Rabbit;
        glm::vec3 position{0.0f};
    };

    /**
     * @brief Keeps the animals near the viewer: [amb-5] the herds of the cells round it (HerdOfCell), each animal where
     * its plan has it at the session's time, so every client shows the same ones; steps every animal, removes the far
     * and the dead (a dead animal is removed in the same Update that killed it, after its Killed event; a killed herd
     * animal stays away for `gone` s). The events of the last Update say what the game must make or remove.
     */
    class WildlifeSpawner {
    public:
        explicit WildlifeSpawner(const WildlifeConfig& config = {});
        /// @brief One frame at `time` (s, the session's tick time). `ground` is the voxels' ground (where an animal stands);
        /// `site` the query the herds are planned on (HerdOfCell). `herds` false brings out no new herd (a script).
        void Update(double time, float dt, const WildlifeSenses& senses, const GroundQuery& ground, const GroundQuery& site,
                    bool herds = true);
        /// @brief Places one animal now (scripts and tests), on the ground under x, z if it is walkable. Returns its id
        /// (0: not walkable). Its Spawned event comes with the next Update's events.
        uint32_t Spawn(AnimalKind kind, float x, float z, const GroundQuery& ground);
        /// @brief Sends every animal on a flight from x, z (scripts).
        void Scare(glm::vec2 from);

        std::span<const Animal> Animals() const { return m_Animals; }
        std::span<const WildlifeEvent> Events() const { return m_Events; }
        const Animal* Find(uint32_t id) const;
        int Count(AnimalKind kind) const;

        uint32_t Spawned() const { return m_Spawned; }
        uint32_t Fled() const { return m_Fled; }
        uint32_t Killed() const { return m_Killed; }
        uint32_t MaxAlive() const { return m_MaxAlive; }

    private:
        WildlifeConfig m_Config;
        std::vector<Animal> m_Animals;
        std::vector<WildlifeEvent> m_Events;
        std::vector<WildlifeEvent> m_Pending;   ///< Spawn's events, handed out by the next Update
        std::vector<HerdAnimal> m_Cell;                    ///< HerdOfCell's scratch
        std::vector<std::pair<uint32_t, double>> m_Gone;   ///< killed herd animals and the time they may come back
        uint32_t m_NextId = 1;
        double m_NextScan = -1.0e300;                      ///< the time of the next look at the cells round the viewer
        uint32_t m_Spawned = 0, m_Fled = 0, m_Killed = 0, m_MaxAlive = 0;
    };

    /// @brief A butterfly's place (relative to its anchor) and wing beat at `time` seconds: a closed-form flutter that
    /// stays within 1.6 m sideways and 0.2-1.3 m over the anchor. `flap` in [-1, 1] opens and closes the wings.
    struct ButterflyPose {
        glm::vec3 offset{0.0f};
        float flap = 0.0f;
        float heading = 0.0f;   ///< radians about y of its flight
    };
    ButterflyPose ButterflyAt(uint32_t id, double time);

    /// @brief [amb-5] A butterfly's anchor: its id and x, z (the game puts it on the flower or grass voxel under it).
    struct ButterflySpot {
        uint32_t id = 0;
        glm::vec2 at{0.0f};
    };
    inline constexpr float kButterflyCell = 12.0f;   ///< m: the side of a butterfly cell
    /// @brief [amb-5] The butterflies of butterfly cell `cell` in the minute that holds `time` (each cell's minutes start
    /// at its own offset): 0-2, from the seed, the cell and the minute alone, the same on every client.
    void ButterfliesOfCell(uint32_t seed, glm::ivec2 cell, double time, std::vector<ButterflySpot>& out);
}
