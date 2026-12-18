module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

export module vortex.sim:puzzle;

import vortex.voxel;
import vortex.scene;
import :simulation;
import :zones;
import :blast;
import :region;
import :spell;
import :worldop;
import :mechanism;

// Puzzles ([pz-1], [pz-2], [pz-4], engine/docs/design/puzzles.md): devices are mechanisms (MechanismKind Rune to Vane) that sensors
// drive. A sensor is a test of a box of the world: voxel ids, zones, weights or players' feet. The server (offline: the
// game) decides; a client only shows its mechanism copies (ShowPuzzleGlyphs, PuzzleHintLine). Nothing here decides by a
// float that could differ between machines. GPU-free.

export namespace vortex::sim {

    /// @brief What a sensor tests (puzzles.md "Devices", "Sensors"). Wet and Solid come later.
    enum class SensorKind : uint8_t {
        Heat = 1,       ///< burning ids (fire stages, pitch) and hot ids (slag, hot metal): count >= threshold
        Cold = 2,       ///< ice, floe and every rimed id: count >= threshold
        Metal = 3,      ///< knit, hot knit, rimed knit and slag: count >= threshold
        Wind = 4,       ///< a zone of kind Impulse, Lift or Shove live at the tick meets the box
        Presence = 5,   ///< players' feet in the box: count >= threshold
        Clear = 6,      ///< no collidable voxel in the box
        Weight = 7,     ///< kg in the box (players, bodies, conjured voxels): sum >= threshold
        Shatter = 8,    ///< frozen matter broken: rimed voxels that became air since the last test, count >= threshold
    };
    /// @brief "heat", "cold", "metal", "wind", "presence", "clear", "weight", "shatter".
    const char* ToString(SensorKind kind);

    /// @brief The largest box a sensor may test, voxels per axis (32: one chunk, at most 2 x 2 x 2 chunks touched).
    inline constexpr int kSensorMaxExtent = 32;
    /// @brief Ticks between two tests of a Presence or a Weight sensor.
    inline constexpr uint32_t kPresenceTestTicks = 6;
    /// @brief The default ticks a condition must hold before its device acts (a debounce).
    inline constexpr uint8_t kSensorArmTicks = 6;
    /// @brief [phys-1] The weight difference that moves a scale, kg: a quarter of a player.
    inline constexpr uint32_t kScaleDeadband = 20;
    /// @brief A player's weight on a Weight sensor, kg.
    inline constexpr uint32_t kPlayerWeight = 80;
    /// @brief Cold voxels in a brazier's bowl that put it out at once.
    inline constexpr uint32_t kDouseVoxels = 6;
    /// @brief Ticks without a change and without fire before a dark device gets its fuel box back.
    inline constexpr uint32_t kRefuelTicks = 120;
    /// @brief A rune's travel: 0 dark .. kRuneLit lit (the glow; a partial count shows as p = 512 x count / threshold).
    inline constexpr int16_t kRuneLit = 1024;
    /// @brief The last ticks of a device's hold: p goes down to ShownLitFrom, and a client lets its glyph pulse.
    inline constexpr uint32_t kRunePulseTicks = 180;
    /// @brief A device's glyph shows lit from this p on (7/8 of its travel).
    constexpr int16_t ShownLitFrom(int16_t maxPos) { return static_cast<int16_t>(maxPos - maxPos / 8); }

    /// @brief A sensor: its kind and its box, world voxels [min, max).
    struct Sensor {
        SensorKind kind = SensorKind::Heat;
        glm::ivec3 min{0}, max{0};
        uint16_t threshold = 1;          ///< voxels, feet or kg; Clear holds with fewer solid voxels than this (Wind ignores it)
        uint16_t holdTicks = 1200;       ///< ticks the device stays lit after the condition stops (default 20 s)
        uint8_t armTicks = kSensorArmTicks;
    };

    /// @brief Per world id: which voxel sensors count it (bit 0 Heat, 1 Cold, 2 Metal, 3 collidable for Clear,
    /// 4 authored matter with rime on it, 5 authored matter that takes rime: Shatter).
    struct SensorIds {
        std::array<uint8_t, 256> bits{};
        std::array<uint16_t, 256> conjured{};   ///< density (kg/m^3) of a conjured id that is no film, else 0 (Weight)
    };
    /// @brief The ids of the palette: Heat = Burning or Hot flag; Cold = ice, floe, the rimed ids; Metal = the knit ids and
    /// slag; collidable = not air, not Liquid, Film or Foliage.
    SensorIds MakeSensorIds(const voxel::MaterialLibrary& materials, const voxel::WorldMaterials& m);
    /// @brief Every chunk under [min, max) is loaded. A Clear and a Shatter sensor wait for it: a chunk that is not there
    /// reads as air.
    bool VoxelBoxLoaded(const voxel::World& world, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief The voxels of `kind` (Heat, Cold, Metal; Clear counts collidable voxels) in [min, max) (unloaded voxels are air).
    uint32_t CountSensorVoxels(const voxel::World& world, const SensorIds& ids, SensorKind kind, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief The voxels of 1 m^3 (512 at 0.125 m): the divisor of the integer weights.
    uint32_t VoxelsPerCubicMetre(float voxelSize);
    /// @brief A voxel model's weight, kg: the sum of its voxels' densities over VoxelsPerCubicMetre (integers).
    uint32_t BodyWeight(const voxel::MaterialLibrary& materials, const voxel::VoxelModel& model, float voxelSize);
    /// @brief The weight of the conjured voxels (no film) in [min, max), kg: 1/8 of their density.
    uint32_t ConjuredWeight(const voxel::World& world, const SensorIds& ids, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief The weight of the free bodies whose middle lies in [min, max), kg (no mechanism, no held body).
    uint32_t BodiesWeight(const Simulation& simulation, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief The Wind zones that start at `tick` and whose bounds meet the box: each is one push of a vane.
    uint32_t WindStarts(const ZoneSet& zones, uint32_t tick, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief A Wind zone (Impulse, Lift, Shove) live at `tick` whose bounds meet the box.
    bool WindMeets(const ZoneSet& zones, uint32_t tick, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief The feet inside the box (each foot quantised to its voxel first, so every side agrees).
    uint32_t CountFeet(std::span<const glm::vec3> feet, float voxelSize, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief [phys-1] Where a scale goes for the loads of its two pans: 1 the first one sinks, -1 the second, 0 it stops.
    int ScaleSide(uint32_t first, uint32_t second);
    /// @brief The condition of `sensor` for a count: Clear holds at 0, Wind at 1 or more, the others at the threshold.
    bool SensorHolds(const Sensor& sensor, uint32_t count);

    /// @brief One device of a template, placed: its mechanism (an index into the template's region.mechanisms), its look
    /// and hint (element and form: read only by presentation), and its rule (a seal: `inputs`; every other kind: the sensor).
    struct PuzzleDeviceSpec {
        scene::MechanismKind kind = scene::MechanismKind::Rune;
        Element element = Element::Thermal;
        Form form = Form::Flow;
        uint32_t mechanism = 0;
        Sensor sensor;                                  ///< every kind but a seal (a scale's pan: Weight, or an empty box)
        int32_t pan = -1;                               ///< [phys-1] Scale only: the device index of the other pan
        uint16_t ownKg = 0;                             ///< [phys-1] Scale only: what the pan itself pulls with
        std::vector<uint8_t> inputs;                    ///< Seal only: its `requires` list, indices of devices that are no seal
        glm::ivec3 fuelMin{0}, fuelMax{0};              ///< matter that wears and comes back (a brazier's timber, a face's dais), world voxels [min, max)
        uint8_t fuel = 0;                               ///< its id; 0: none
        glm::dvec3 middle{0.0};                         ///< world metres: where the hint measures from
    };

    /// @brief One step of a template's solution: go to `stand`, cast `spell` at `aim` (with `cast`), wait.
    struct PuzzleStep {
        glm::dvec3 stand{0.0};      ///< world metres: the feet
        bool walk = false;          ///< the way there is part of the puzzle: walked in a straight line, never placed
        bool run = false;           ///< a walk at run speed
        bool cast = true;
        int32_t device = -1;        ///< the device this step lights (-1: none alone)
        SpellId spell = 0;
        glm::dvec3 aim{0.0};        ///< world metres: the point the cast aims at
        uint32_t waitTicks = 60;    ///< ticks after the cast (or the arrival) before the next step
    };

    /// @brief A crate hatch ([pz-4], puzzles.md "The crate hatch"): the place where a crate stands at the start and where a
    /// new one appears when the old one is gone. At most one live crate for each hatch.
    struct PuzzleHatchSpec {
        std::shared_ptr<voxel::VoxelModel> model;
        glm::ivec3 perch{0};          ///< world voxel of the crate's minimum corner
        uint32_t device = 0;          ///< the Clear device whose matter carries the crate
    };
    /// @brief A crate farther from its perch than this is replaced, metres.
    inline constexpr double kHatchLeashMetres = 8.0;
    /// @brief Ticks a crate lies off its perch, its carrier still whole, before it is replaced.
    inline constexpr uint32_t kHatchReturnTicks = 120;
    /// @brief The same once its carrier is gone and the crate lies somewhere near: time to lift it onto its plate.
    inline constexpr uint32_t kHatchIdleTicks = 600;
    /// @brief Ticks between two tries to make a crate.
    inline constexpr uint32_t kHatchRetryTicks = 60;

    /// @brief A puzzle template placed in the world (puzzles.md "Authoring: templates as data").
    struct PuzzleTemplate {
        std::string name;
        RegionTemplate region;                  ///< the shrine's matter (ops) and its devices' mechanisms
        std::vector<PuzzleDeviceSpec> devices;
        std::vector<PuzzleHatchSpec> hatches;
        std::vector<PuzzleStep> solution;
        uint32_t solveTicks = 0;                ///< the solution's ticks: the seal must be open within these + 10 %
        glm::ivec3 min{0}, max{0};              ///< world voxels: the box of its matter [min, max)
        glm::ivec3 origin{0};                   ///< world voxel: the floor's middle (the first air voxel above it)
        glm::dvec3 view{0.0};                   ///< world metres: a camera spot that sees every device
        glm::dvec3 viewAt{0.0};                 ///< world metres: where that camera looks
        glm::dvec3 approach{0.0};               ///< world metres: outside its matter, where a player comes from (the ground's height is the world's)
    };

    /// @brief The template names, in order ("rune-pair", "brazier-ring", "frozen-channel", "weight-plate", "vane-shaft",
    /// "vault-of-three", "timed-run", "mould", "shatter-seal", "burn-way", "old-ice-key", "pulley-gate").
    std::span<const std::string_view> PuzzleTemplateNames();
    /**
     * @brief Builds template `name` with its floor's middle at voxel `origin` (a level pad, cleared 7 m up and founded
     * 4 m down, so it stands anywhere; a seal in its north wall in front of a vault). False for an unknown name.
     * @details What each asks for, and its solution: puzzles.md "The templates".
     */
    bool BuildPuzzleTemplate(std::string_view name, const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin,
                             PuzzleTemplate& out);
    /**
     * @brief Turns a template by `steps` quarter turns round its origin, from +z towards -x, with integers: every box, every
     * mechanism's place and turn, every sensor. Nothing but boxes, lights, mechanisms, sensors, fuel and steps is turned: a
     * template with a hatch or a rope is refused (false, unchanged).
     */
    bool TurnPuzzle(PuzzleTemplate& t, int steps, float voxelSize);

    // ---- Puzzles in the world's structures ([pz-5], puzzles.md "Placed in the world") -------------------------------

    /// @brief The devices of a tally shrine of `layout` with the element pair `elements`, its hall's middle at voxel `origin`, its
    /// front turned `turn` quarter turns (as LandStructureSite::turn): runes in the niches, their targets on the floor in front
    /// of them, a thicket in the screen's arch, the seal in the vault's door. The hall itself is the land's.
    PuzzleTemplate BuildShrinePuzzle(voxel::ShrineLayout layout, const std::array<voxel::ShrineElement, 2>& elements, int turn,
                                     const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin);
    /// @brief The devices of a ruin's cellar: the runes of `vault-of-three` and its seal, the room's reference point at `origin`.
    PuzzleTemplate BuildCellarPuzzle(int turn, const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin);
    /// @brief The devices of lock `lock` (0 to 2) of the maze under the goblin mine: a pair of runes in niches, a thicket with a
    /// plate behind it, the Ledger's vault of three with a second seal in the vault's back.
    PuzzleTemplate BuildMazePuzzle(const voxel::MineMaze& maze, int lock, const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin);
    /// @brief The first store key of the shrines', of the cellars' and of the maze's puzzles (a key is also the tally quest's number and never
    /// means another site kind: 1 to 32 are for the pads).
    inline constexpr uint32_t kShrinePuzzleKey = 33, kCellarPuzzleKey = 41, kMazePuzzleKey = 49;
    inline constexpr uint32_t kPuzzleKeysOfAKind = 8;

    /// @brief A hash of every template (operations, devices, sensors, models, solutions) built at a fixed place: part of
    /// net::BuildHash, so a client with other puzzles cannot join. Computed once.
    uint64_t PuzzleTableHash();
    /// @brief "THERMAL BASIN", "FROST FACE", "METAL EYE", "PRESSURE CHIMNEY" (the element's word and the form's shape); a
    /// device that is no rune is named by its kind: "THERMAL BRAZIER", "METAL PLATE", "PRESSURE VANE", "SEAL".
    std::string DeviceName(Element element, Form form, scene::MechanismKind kind = scene::MechanismKind::Rune);
    /// @brief The glyph of a device alone, in its mechanism model's frame (`size` voxels): the form's shape on a rune's
    /// face, a band round a brazier, a ring on a plate, the pointing arm of a vane; in the element's dark or lit id. Null
    /// for a kind without one (a seal).
    std::shared_ptr<voxel::VoxelModel> MakeDeviceGlyph(const scene::MechanismDesc& desc, const glm::ivec3& size, bool lit,
                                                       const voxel::WorldMaterials& m);

    /// @brief Store flags of a device.
    enum PuzzleEntryFlag : uint8_t {
        PuzzleEntry_Lit = 1,     ///< lit
        PuzzleEntry_Open = 2,    ///< a seal opened: open for good (until its cell resets)
        PuzzleEntry_Spent = 4,   ///< put out by a wrong order: lights again only after its condition stopped once
    };

    /**
     * @brief Device state kept away from the devices' entities (puzzles.md "Where state lives"), by site key and device
     * index: what a re-built device starts with, so a half-solved puzzle moves between a server's zones. A server shares one between
     * its zones; a cell's reset forgets its sites. Offline nothing resets it.
     */
    class PuzzleStore {
    public:
        struct Entry {
            int16_t pos = 0;
            uint8_t flags = 0;
            uint32_t lastHeld = 0;   ///< the last tick its condition held: its hold runs on while nobody is near
            friend bool operator==(const Entry&, const Entry&) = default;
        };
        void Put(uint32_t site, uint32_t device, const Entry& entry);
        const Entry* Find(uint32_t site, uint32_t device) const;
        /// @brief Forgets every entry of `site` (its cell reset).
        void ForgetSite(uint32_t site);
        size_t Size() const { return m_Entries.size(); }

    private:
        std::map<uint64_t, Entry> m_Entries;
    };

    /// @brief A device as one simulation holds it: its entities and the state of its rule.
    struct PuzzleDevice {
        PuzzleDeviceSpec spec;
        scene::Entity entity = scene::kNoEntity;
        uint64_t revisionKey = 0;   ///< the box's chunks' revisions at the last voxel test
        bool tested = false;        ///< tested at least once
        bool holds = false;         ///< the condition at the last test
        uint32_t count = 0;         ///< the count at the last test
        uint32_t holdSince = 0;     ///< tick the condition started to hold
        uint32_t lastHeld = 0;      ///< last tick the condition held
        uint32_t lastPresence = 0;  ///< last tick a Presence or Weight sensor was tested
        uint32_t conjured = 0;      ///< Weight: the conjured matter's kg at the last voxel test
        uint32_t rimed = 0;         ///< Shatter: authored voxels with rime at the last test
        uint32_t matter = 0;        ///< Shatter: authored voxels that take rime, with and without it, at the last test
        uint32_t changed = 0;       ///< last tick a chunk under the box changed
        bool fuelDue = false;       ///< the fuel box may have lost matter since `changed`
        bool lit = false;           ///< at its end (or going there); a vane at its wanted quarter; a seal open
        bool spent = false;         ///< PuzzleEntry_Spent
        int16_t shown = -1;         ///< the target of the device's newest segment
    };

    /// @brief A crate hatch as one simulation holds it.
    struct PuzzleHatch {
        PuzzleHatchSpec spec;
        scene::Entity crate = scene::kNoEntity;
        uint32_t nextTry = 0;      ///< no crate is made before this tick
        uint32_t onPerch = 0;      ///< the last tick the crate stood on its perch or was in a hand
        uint32_t made = 0;         ///< crates made
        std::shared_ptr<const voxel::VoxelModel> weighed;   ///< the crate's model that `whole` was decided for
        bool whole = false;        ///< it has three quarters of its weight or more
    };

    /// @brief A placed template: its key (the store's) and its devices.
    struct PuzzleSite {
        uint32_t key = 0;
        std::string name;
        std::vector<PuzzleDevice> devices;
        std::vector<PuzzleHatch> hatches;
        std::vector<scene::Entity> lights;   ///< the template's lights (destroyed with the site)
        uint32_t stampedTick = 0;
        bool solved = false;        ///< every seal open
        uint32_t solvedTick = 0;
    };

    /// @brief Counters of the sensors (the `Puzzle:` exit line).
    struct PuzzleStats {
        uint64_t tests = 0;          ///< sensor tests run (voxel, wind and presence)
        uint64_t voxelTests = 0;     ///< of them, voxel box scans
        uint64_t skipped = 0;        ///< voxel tests skipped because no chunk under the box changed
        uint32_t maxScanVoxels = 0;  ///< the largest box scanned
    };

    /// @brief The puzzles one simulation holds (offline: the game's; a server: one per sim zone, over one shared store).
    struct Puzzles {
        std::vector<PuzzleSite> sites;
        PuzzleStore store;                 ///< used while `shared` is null
        PuzzleStore* shared = nullptr;
        PuzzleStore& Store() { return shared ? *shared : store; }
        SensorIds ids;
        bool idsReady = false;
        PuzzleStats stats;
        std::vector<scene::Entity> crates;   ///< the crates the last StepPuzzles made: a server sends their spawns
    };

    /// @brief What a step changed: a device lit or went dark, a seal opened, a wrong order put a seal's inputs out.
    struct PuzzleEvent {
        enum class Kind : uint8_t { Lit = 1, Dark = 2, Opened = 3, Solved = 4, Reset = 5 };
        Kind kind = Kind::Lit;
        uint32_t site = 0;
        uint32_t device = 0;
        uint32_t tick = 0;
    };

    /**
     * @brief Places template `t` as site `key`: with `applyOps` its matter (ApplyTemplateOps) and its lights, then its
     * mechanisms (CreateTemplateMechanisms) at the state the store keeps for the site, each seal with its inputs' entities.
     * False when the key is taken or a mechanism could not be made (no device kept; the voxels stay when applied).
     */
    bool StampPuzzle(Simulation& simulation, Puzzles& puzzles, const PuzzleTemplate& t, uint32_t key, bool applyOps);
    /// @brief Destroys the entities of site `key` (a replicated one with its despawn); the store keeps its state (a device
    /// re-built later starts there).
    void RemovePuzzle(Simulation& simulation, Puzzles& puzzles, uint32_t key);
    /// @brief Writes the state of every site to the store (before a simulation that holds them ends).
    void SavePuzzles(Puzzles& puzzles);
    /**
     * @brief One tick of the puzzles (after the spells and the spread step, before StepMechanisms): tests the sensors
     * that are due (a voxel sensor when a chunk under its box changed, Wind every tick, Presence and Weight every
     * kPresenceTestTicks), moves each scale toward its heavier pan ([phys-1]), drives each other device toward its end (lit after `armTicks` of the condition, dark `holdTicks`
     * after it stops; a vane by a quarter for a wind that starts while it stands), puts out the inputs of an ordered seal
     * lit in a wrong order, opens each seal whose inputs are all lit, lays the worn matter of a dark device again, makes the
     * crate of each hatch that has none (`Puzzles::crates`; with replication only when TakePieceSlot gives a slot), and keeps the
     * store. Segments start at `tick + leadTicks` and go to `changes` when given. Operations go to `ops` when given (a
     * server applies and emits them), else they are applied here. `feet`: every player's feet.
     */
    std::vector<PuzzleEvent> StepPuzzles(Simulation& simulation, Puzzles& puzzles, uint32_t tick, std::span<const glm::vec3> feet,
                                         uint32_t leadTicks, std::vector<MechanismChange>* changes = nullptr,
                                         std::vector<WorldOp>* ops = nullptr);

    // ---- A server's sites near its players (puzzles.md "Where state lives") ----------------------------------------

    /// @brief A site of a server's plan. `matter`: its template's operations lie in the world (the owner of the plan sets it
    /// when it laid them, and clears it when a reset took them away).
    struct PuzzlePlacement {
        uint32_t key = 0;
        PuzzleTemplate t;
        bool matter = false;
        bool tally = true;   ///< its seal is a tally quest; false: only a lock on the way to one
    };
    /// @brief The puzzles of the land's structures, in the plan's order: one for each tally shrine and each ruin's cellar, three for the mine's maze. The same on a
    /// server, offline and on a client (which only reads where the seals stand).
    std::vector<PuzzlePlacement> PlanLandPuzzles(const voxel::LandStructures& structures, const voxel::WorldMaterials& m, float voxelSize);
    /// @brief A player at `feet` is within a metre of a box of `t`'s matter: laying it now could bury them.
    bool NearPuzzleMatter(const PuzzleTemplate& t, const glm::dvec3& feet, float voxelSize);
    struct DeviceBudget {
        double buildMetres = 48.0, dropMetres = 64.0;
        uint32_t maxLive = 48;   ///< devices
    };
    /// @brief What DeviceSet::Step did.
    struct DeviceStepResult {
        std::vector<uint32_t> built;    ///< keys of the sites built (at most one a step)
        std::vector<uint32_t> removed;  ///< keys of the sites taken away
    };
    /**
     * @brief The puzzle sites one simulation holds now: built near its players once their chunks are loaded, taken away
     * when every player is far, another simulation claims them (`claimed(key)`) or the plan no longer holds them, never more
     * than the budget.
     * @details A whole site at a time (a seal needs its inputs). The distance is from the feet to the site's origin on x
     * and z. `taken(key)`: another simulation holds the site (it is not built here). `lay(placement)` is called once for a
     * site whose matter is not laid; false: not built in this step.
     */
    class DeviceSet {
    public:
        DeviceStepResult Remove(Simulation& simulation, std::span<const PuzzlePlacement> plan, std::span<const glm::dvec3> players,
                                const std::function<bool(uint32_t)>& claimed = {}, const DeviceBudget& budget = {});
        DeviceStepResult Build(Simulation& simulation, std::span<const PuzzlePlacement> plan, std::span<const glm::dvec3> players,
                               const std::function<bool(uint32_t)>& taken, const std::function<bool(const PuzzlePlacement&)>& lay,
                               const DeviceBudget& budget = {});
        bool Holds(uint32_t key) const;
        size_t Live() const;   ///< devices
        Puzzles puzzles;
    };

    // ---- Presentation, from the mechanisms alone (offline and a session client alike) ------------------------------

    /// @brief The two visual-only glyph objects of a device (on the mechanism's entity; made by ShowPuzzleGlyphs).
    struct PuzzleGlyphs {
        scene::Entity dark = scene::kNoEntity, lit = scene::kNoEntity;
    };
    /// @brief On a glyph object: the device it belongs to.
    struct GlyphOf {
        scene::Entity device = scene::kNoEntity;
    };
    /// @brief The device at `tick` shows lit: p at ShownLitFrom or more (a vane: at rest at its wanted quarter).
    bool DeviceShownLit(const scene::Mechanism& m, uint32_t tick);
    /// @brief Makes the glyph objects of every puzzle device that has none, destroys those whose device is gone, puts each
    /// at its device's pose and shows the lit one while DeviceShownLit (pulsing while the device runs out), else the dark.
    void ShowPuzzleGlyphs(Simulation& simulation, uint32_t tick);
    /// @brief The HUD's top hint line (puzzles.md "Readability" 4): the nearest device that is not lit within `radius`
    /// metres of `feet` ("THERMAL BASIN", "SEAL: 1 OF 2 LIT", "SEAL: 1 OF 3 LIT, IN ORDER"); empty when there is none.
    std::string PuzzleHintLine(const Simulation& simulation, const glm::vec3& feet, uint32_t tick, double radius = 4.0);
    /// @brief How near to a device's middle a spell must land to count as a try at it, metres.
    inline constexpr double kFizzleMetres = 3.5;
    /**
     * @brief The cue for a try that does nothing (puzzles.md "Readability" 3): `spell` landed at `hit` (world metres) within
     * kFizzleMetres of an unlit device, and no device that near answers its element.
     * @details Slag is hot, so Molten Pour answers a Thermal device too. Read from the mechanisms alone, so it is the same
     * offline and on a session client. A seal and a lit device are no targets.
     */
    bool SpellFizzles(const Simulation& simulation, SpellId spell, const glm::dvec3& hit, uint32_t tick);
}
