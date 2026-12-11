module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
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

// Puzzles ([pz-1], engine/docs/design/puzzles.md): devices are mechanisms (MechanismKind Rune and Seal) that sensors drive.
// A sensor is a test of a box of the world: voxel ids, zones or players' feet. The server (offline: the game) decides;
// nothing here reads a float that could differ between machines, and nothing draws (the glyphs are visibility flags of
// two visual-only voxel objects per rune). GPU-free.

export namespace vortex::sim {

    /// @brief What a sensor tests (puzzles.md "Devices", "Sensors"). [pz-1] builds these six; Wet, Weight and Solid come later.
    enum class SensorKind : uint8_t {
        Heat = 1,       ///< burning ids (fire stages, pitch) and hot ids (slag, hot metal): count >= threshold
        Cold = 2,       ///< ice, floe and every rimed id: count >= threshold
        Metal = 3,      ///< knit, hot knit, rimed knit and slag: count >= threshold
        Wind = 4,       ///< a zone of kind Impulse, Lift or Shove live at the tick meets the box
        Presence = 5,   ///< players' feet in the box: count >= threshold
        Clear = 6,      ///< no collidable voxel in the box
    };
    /// @brief "heat", "cold", "metal", "wind", "presence", "clear".
    const char* ToString(SensorKind kind);

    /// @brief The largest box a sensor may test, voxels per axis (32: one chunk, at most 2 x 2 x 2 chunks touched).
    inline constexpr int kSensorMaxExtent = 32;
    /// @brief Ticks between two tests of a Presence sensor.
    inline constexpr uint32_t kPresenceTestTicks = 6;
    /// @brief The default ticks a condition must hold before its device acts (a debounce).
    inline constexpr uint8_t kSensorArmTicks = 6;
    /// @brief A rune's travel: 0 dark .. kRuneLit lit (the glow; a partial count shows as p = 512 x count / threshold).
    inline constexpr int16_t kRuneLit = 1024;
    /// @brief The last ticks of a rune's hold, in which its glyph pulses (presentation).
    inline constexpr uint32_t kRunePulseTicks = 180;

    /// @brief A sensor: its kind and its box, world voxels [min, max).
    struct Sensor {
        SensorKind kind = SensorKind::Heat;
        glm::ivec3 min{0}, max{0};
        uint16_t threshold = 1;          ///< voxels or feet (Clear ignores it)
        uint16_t holdTicks = 1200;       ///< ticks the device stays lit after the condition stops (default 20 s)
        uint8_t armTicks = kSensorArmTicks;
    };

    /// @brief Per world id: which voxel sensors count it (bit 0 Heat, 1 Cold, 2 Metal, 3 collidable for Clear).
    struct SensorIds {
        std::array<uint8_t, 256> bits{};
    };
    /// @brief The ids of the palette: Heat = Burning or Hot flag; Cold = ice, floe, the rimed ids; Metal = the knit ids and
    /// slag; collidable = not air, not Liquid, Film or Foliage.
    SensorIds MakeSensorIds(const voxel::MaterialLibrary& materials, const voxel::WorldMaterials& m);
    /// @brief The voxels of `kind` (Heat, Cold, Metal; Clear counts collidable voxels) in [min, max) (unloaded voxels are air).
    uint32_t CountSensorVoxels(const voxel::World& world, const SensorIds& ids, SensorKind kind, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief A Wind zone (Impulse, Lift, Shove) live at `tick` whose bounds meet the box.
    bool WindMeets(const ZoneSet& zones, uint32_t tick, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief The feet inside the box (each foot quantised to its voxel first, so every side agrees).
    uint32_t CountFeet(std::span<const glm::vec3> feet, float voxelSize, const glm::ivec3& min, const glm::ivec3& max);
    /// @brief The condition of `sensor` for a count: Clear holds at 0, Wind at 1 or more, the others at the threshold.
    bool SensorHolds(const Sensor& sensor, uint32_t count);

    /// @brief One device of a template, placed: its mechanism (an index into the template's region.mechanisms), its look
    /// and hint (element and form: read only by presentation), and its rule (Rune: the sensor; Seal: `requires`).
    struct PuzzleDeviceSpec {
        scene::MechanismKind kind = scene::MechanismKind::Rune;
        Element element = Element::Thermal;
        Form form = Form::Flow;
        uint32_t mechanism = 0;
        Sensor sensor;                                  ///< Rune only
        std::vector<uint8_t> inputs;                    ///< Seal only: its `requires` list, device indices that must be lit (mode All)
        std::shared_ptr<voxel::VoxelModel> glyphDark;   ///< Rune: the glyph voxels only, in the mechanism model's frame
        std::shared_ptr<voxel::VoxelModel> glyphLit;
        glm::dvec3 middle{0.0};                         ///< world metres: where the hint measures from
    };

    /// @brief One step of a template's solution: stand there, cast `spell` at `aim`, wait.
    struct PuzzleStep {
        glm::dvec3 stand{0.0};      ///< world metres: the feet
        SpellId spell = 0;
        glm::dvec3 aim{0.0};        ///< world metres: the point the cast aims at
        uint32_t waitTicks = 60;    ///< ticks after the cast before the next step
    };

    /// @brief A puzzle template placed in the world (puzzles.md "Authoring: templates as data").
    struct PuzzleTemplate {
        std::string name;
        RegionTemplate region;                  ///< the shrine's matter (ops) and its devices' mechanisms
        std::vector<PuzzleDeviceSpec> devices;
        std::vector<PuzzleStep> solution;
        uint32_t solveTicks = 0;                ///< the solution's ticks: the seal must be open within these + 10 %
        glm::ivec3 origin{0};                   ///< world voxel: the floor's middle (the first air voxel above it)
        glm::dvec3 view{0.0};                   ///< world metres: a camera spot that sees every device
        glm::dvec3 viewAt{0.0};                 ///< world metres: where that camera looks
    };

    /// @brief The template names, in order ("rune-pair").
    std::span<const std::string_view> PuzzleTemplateNames();
    /**
     * @brief Builds template `name` with its floor's middle at voxel `origin` (a level pad 14 x 15 m, cleared 7 m up and
     * founded 4 m down, so it stands anywhere). False for an unknown name.
     * @details `rune-pair`: a Thermal basin (Flow) with its rune in the west, a Frost face (Burst) with its rune in the
     * east, and a seal in the north wall in front of a vault; both runes lit at once open it. Solution: Pitchfall into
     * the basin, then Flash Freeze on the face.
     */
    bool BuildPuzzleTemplate(std::string_view name, const voxel::WorldMaterials& m, float voxelSize, const glm::ivec3& origin,
                             PuzzleTemplate& out);
    /// @brief "THERMAL BASIN", "FROST FACE", "METAL EYE", "PRESSURE CHIMNEY" (the element's word and the form's shape).
    std::string DeviceName(Element element, Form form);

    /// @brief Store flags of a device.
    enum PuzzleEntryFlag : uint8_t {
        PuzzleEntry_Lit = 1,    ///< a rune of a solved site: lit for good
        PuzzleEntry_Open = 2,   ///< a seal opened: open for good (until its cell resets)
    };

    /**
     * @brief Device state kept away from the devices' entities (puzzles.md "Where state lives"), by site key and device
     * index: what a re-built device starts with. A few bytes per device. Offline nothing resets it.
     */
    class PuzzleStore {
    public:
        struct Entry {
            int16_t pos = 0;
            uint8_t flags = 0;
            friend bool operator==(const Entry&, const Entry&) = default;
        };
        void Put(uint32_t site, uint32_t device, const Entry& entry);
        const Entry* Find(uint32_t site, uint32_t device) const;
        /// @brief Forgets every entry of `site` (its cell reset: [pz-2]).
        void ForgetSite(uint32_t site);
        size_t Size() const { return m_Entries.size(); }

    private:
        std::map<uint64_t, Entry> m_Entries;
    };

    /// @brief A device as one simulation holds it: its entities and the state of its rule.
    struct PuzzleDevice {
        PuzzleDeviceSpec spec;
        scene::Entity entity = scene::kNoEntity;
        scene::Entity glyphDark = scene::kNoEntity, glyphLit = scene::kNoEntity;
        uint64_t revisionKey = 0;   ///< the box's chunks' revisions at the last voxel test
        bool tested = false;        ///< tested at least once
        bool holds = false;         ///< the condition at the last test
        uint32_t count = 0;         ///< the count at the last test
        uint32_t holdSince = 0;     ///< tick the condition started to hold
        uint32_t lastHeld = 0;      ///< last tick the condition held
        uint32_t lastPresence = 0;  ///< last tick a Presence sensor was tested
        bool lit = false;           ///< a rune at kRuneLit (or going there); a seal open
        int16_t shown = -1;         ///< the target of the device's newest segment
    };

    /// @brief A placed template: its key (the store's) and its devices.
    struct PuzzleSite {
        uint32_t key = 0;
        std::string name;
        std::vector<PuzzleDevice> devices;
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

    /// @brief The puzzles one simulation holds (offline: the game's; [pz-2]: the world server's).
    struct Puzzles {
        std::vector<PuzzleSite> sites;
        PuzzleStore store;
        SensorIds ids;
        bool idsReady = false;
        PuzzleStats stats;
    };

    /// @brief What a step changed: a rune lit or went dark, a seal opened.
    struct PuzzleEvent {
        enum class Kind : uint8_t { Lit = 1, Dark = 2, Opened = 3, Solved = 4 };
        Kind kind = Kind::Lit;
        uint32_t site = 0;
        uint32_t device = 0;
        uint32_t tick = 0;
    };

    /**
     * @brief Places template `t` as site `key`: with `applyOps` its matter (ApplyTemplateOps), then its mechanisms
     * (CreateTemplateMechanisms) at the state the store keeps for the site, and with `glyphs` each rune's two glyph
     * objects (visual only). False when the key is taken or a mechanism could not be made (no device kept; the voxels stay when applied).
     */
    bool StampPuzzle(Simulation& simulation, Puzzles& puzzles, const PuzzleTemplate& t, uint32_t key, bool applyOps, bool glyphs = true);
    /// @brief Destroys the entities of site `key`; the store keeps its state (a device re-built later starts there).
    void RemovePuzzle(Simulation& simulation, Puzzles& puzzles, uint32_t key);
    /**
     * @brief One tick of the puzzles (after the spells and the spread step, before StepMechanisms): tests the sensors
     * that are due (a voxel sensor when a chunk under its box changed, Wind every tick, Presence every
     * kPresenceTestTicks), drives each rune toward its glow (lit after `armTicks` of the condition, dark `holdTicks`
     * after it stops), opens each seal whose `requires` are all lit, and keeps the store. Segments start at
     * `tick + leadTicks` and go to `changes` when given. `feet`: every player's feet.
     */
    std::vector<PuzzleEvent> StepPuzzles(Simulation& simulation, Puzzles& puzzles, uint32_t tick, std::span<const glm::vec3> feet,
                                         uint32_t leadTicks, std::vector<MechanismChange>* changes = nullptr);
    /// @brief Presentation: each rune's lit glyph shows while its p is at kRuneLit (pulsing in the last kRunePulseTicks of
    /// its hold), its dark glyph otherwise.
    void ShowPuzzleGlyphs(Simulation& simulation, const Puzzles& puzzles, uint32_t tick);
    /// @brief The HUD's top hint line (puzzles.md "Readability" 4): the nearest unsolved device within `radius` metres of
    /// `feet` ("THERMAL BASIN", "SEAL: 1 OF 2 RUNES LIT"); empty when there is none.
    std::string PuzzleHintLine(const Puzzles& puzzles, const glm::vec3& feet, double radius = 4.0);
}
