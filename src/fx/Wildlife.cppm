module;

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

export module vortex.fx:wildlife;

// Wildlife of docs/design/ambient.md "Wildlife" ([amb-4]): the brain of rabbits and deer, their spawner and the
// butterflies' flutter. Presentation only and GPU-free: each client keeps its own animals, nothing in the simulation
// reads them. The brain's random numbers are a hash of the animal's id and its step counter: no global state.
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
        glm::vec3 player{0.0f};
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

    /// @brief A uniform number in [0, 1) from the animal's id and counter (advances the counter).
    float AnimalRandom(Animal& animal);

    struct WildlifeConfig {
        int maxRabbits = 6;
        int maxDeer = 3;
        float ringMin = 25.0f;       ///< m from the player
        float ringMax = 60.0f;
        float despawn = 80.0f;       ///< m: farther animals are removed
        float spawnInterval = 0.5f;  ///< s between spawn tries
        uint32_t seed = 1;
    };

    /// @brief What happened to an animal in an Update (the game makes, moves or removes its figure).
    struct WildlifeEvent {
        enum class Kind : uint8_t { Spawned, Fled, Killed, Removed } kind = Kind::Spawned;
        uint32_t id = 0;
        AnimalKind animal = AnimalKind::Rabbit;
        glm::vec3 position{0.0f};
    };

    /**
     * @brief Keeps the animals near the player: spawns groups on forest ground in a ring around them, steps every
     * animal, removes the far and the dead (a dead animal is removed in the same Update that killed it, after its
     * Killed event). The events of the last Update say what the game must make or remove.
     */
    class WildlifeSpawner {
    public:
        explicit WildlifeSpawner(const WildlifeConfig& config = {});
        /// @brief `spawn` false stops new animals (night, a script); the others still move, flee and die.
        void Update(float dt, const WildlifeSenses& senses, const GroundQuery& ground, bool spawn = true);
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
        float m_SpawnTimer = 0.0f;
        uint32_t m_NextId = 1;
        uint32_t m_Tries = 0;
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
}
