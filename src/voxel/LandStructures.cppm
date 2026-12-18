module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

export module vortex.voxel:landstructures;

import :chunk;
import :material;
import :land;
import :fort;

// Small themed structures over the starter region (engine/docs/design/land.md "Wayside structures"): ruins of the
// Unmaking and outposts of setting.md 5.1 and 5.7, planned from the baked map and stamped inside chunk generation with
// the fort's records. Like the fort plan, the plan uses only +, -, *, /, sqrt and floor on floats and integer hashes, so
// every machine makes the same records.

export namespace vortex::voxel {

    /// @brief The structure types. The values name them in logs and tests only (nothing is sent).
    enum class LandStructureKind : uint8_t {
        Farmstead = 0,    ///< a burned farmstead: a stone ground floor, its upper storey left as charred post stumps
        BurnedRow = 1,    ///< a fragment of a burned timber quarter: 2-3 narrow plots side by side, facing a road
        TowerStump = 2,   ///< a felled stage tower: a hollow stone stump, its fallen stage lying in a rubble line
        ChimeTower = 3,   ///< a wayside log chime tower: 4 posts, braces, a platform, a pyramid roof and an iron bell
        Waystone = 4,     ///< a Ledgerwards waystone beside a road, sometimes under a small roofed shrine
        HillTower = 5,    ///< an open-backed hill-fort tower on a slope, with stubs of its curtain wall
        WallRun = 6,      ///< a breached border wall: a rubble-core run with a slumped breach and rubble mounds
        Well = 7,         ///< a roadside well: a stone curb, a shaft, posts, a crossbeam and a small roof
        RuinedHall = 8,   ///< a roofless stone hall: ragged walls, a tall gable front with a door, a tally block, a fallen corner
        WoodcutterCamp = 9,   ///< a woodcutter's camp: a roofed shelter on posts, a log pile, a chopping block, a fire ring
        ShepherdHut = 10, ///< a shepherd's stone hut with a thatched roof beside a dry-stone sheep pen
        StoneRing = 11,   ///< a ring of Ledgerwards marker stones round a tally slab, 2 of them fallen
        House = 12,       ///< a lived-in house in 3 sizes: a stone ground floor, a timber upper storey on the 2 larger, a pitched roof
        Garden = 13,      ///< a fenced kitchen garden: beds of plants, a gate gap, a scarecrow
        Field = 14,       ///< a field of crops in furrows that step with the ground, a low fence on 2 sides
        Pen = 15,         ///< a wattle pen with a gate gap and a water trough
        Longhouse = 16,   ///< the village's longhouse (its inn): one long hall with 2 hearths, a long table and a sign
        Smithy = 17,      ///< an open-fronted smithy: a forge and its chimney, an anvil, a trough
        Market = 18,      ///< the village plaza on the spawn: paving, a well, 3 roofed stalls, crates and barrels
        VillageGate = 19, ///< a timber gate over a road where it leaves the village, with palisades either side
        Barn = 20,        ///< a plank barn on a stone plinth with a wide door and hay at the back
        Chapel = 21,      ///< the Ledgerwards' chapter house: a stone hall with a tally block and a chime tower at its corner
        GoblinDungeon = 22,   ///< the goblins' mine in the starter cave (or dug under the ground off the map): goblin-mines.md
        VillageWall = 23, ///< an arc of the village ring: a dry-stone wall with gates, breaches and a shallow ditch outside
        SummitTower = 24, ///< the summit's tower with the movement course inside (summit-tower.md), planned at the landmark only
        TallyShrine = 25, ///< a Ledgerwards chapter shrine (structures.md): a stone hall with a bedrock core, device niches and a vault
        Footpath = 26,    ///< a piece of a footpath from a road to a puzzle site: a bed of gravel along a line on the ground
        SmugglersCamp = 27,   ///< a smugglers' camp in the eastern forest (enemies.md): a fire ring, a lean-to, a hand cart, crates
        FloodedCave = 28,     ///< the cave under water from Hollowkeep's cistern to the goblins' mine (castle-siege.md "The flooded cave way")
        RuinCellar = 29,  ///< a cellar beside a ruin (structures.md "The ruin's cellar"): an open stair down to a room of three runes and a vault
        MineMaze = 30,    ///< the Sealed Levels under the goblin mine (goblin-mines.md "The maze"): three districts, three locks, a way out
    };
    inline constexpr int kLandStructureKinds = 31;

    /// @brief The name of a kind in logs ("farmstead", "burned row", ...).
    const char* LandStructureName(LandStructureKind kind);

    /// @brief What a kind belongs to: the wayside fill of the starter region, the village, the cave's dungeon, a
    /// landmark's own structure (the summit tower), or a puzzle site and its footpath (structures.md).
    enum class LandStructureGroup : uint8_t { Wayside = 0, Village = 1, Dungeon = 2, Landmark = 3, Puzzle = 4 };
    LandStructureGroup LandStructureGroupOf(LandStructureKind kind);

    /// @brief Why a site stands where it stands (engine/docs/design/settlements.md "Roles"). Logs and tests only.
    enum class LandRole : uint8_t {
        Waypost = 0,      ///< a junction or a crossing of the routes
        Lookout = 1,      ///< a hill over a road
        Farm = 2,         ///< flat fertile ground near water and a road
        Hamlet = 3,       ///< a few houses round a well
        BurnedFarm = 4,   ///< a farm of the Unmaking's ruins
        Woodcutter = 5,   ///< a forest edge near a route
        Shepherd = 6,     ///< pasture slopes far from roads
        OldSite = 7,      ///< a rise far from every road
        Border = 8,       ///< a ridge far from roads
        Village = 9,      ///< the town round the village point
        Dungeon = 10,     ///< the goblins in the starter cave
        Summit = 11,      ///< the summit's tower at the landmark
        Shrine = 12,      ///< a tally shrine on high ground or a lake shore, away from the roads (structures.md "Placement")
        Smuggler = 13,    ///< a camp on the smugglers' trail (enemies.md "[foe-4] as built")
    };
    inline constexpr int kLandRoles = 14;
    const char* LandRoleName(LandRole role);

    /// @brief One placed structure: what it is, where, and its records (Box, Beam and Roof only).
    /// @brief [phys-6] A lift (interactions.md "Riding moving mechanisms"): a pad that goes up and down on a cycle and carries
    /// who stands on it. sim::PlanBuildingDoors makes it a rideable slide, sim::DoorSet drives it.
    struct LandLift {
        glm::vec3 min{0.0f}, max{0.0f};   ///< world metres of the pad at the bottom of its way
        float travel = 0.0f;              ///< metres up
        glm::ivec2 out{1, 0};             ///< the way on and off at the bottom: a unit step along x or z
        glm::ivec2 off{1, 0};             ///< the way to the floor at the top
    };
    struct LandStructureSite {
        LandStructureKind kind = LandStructureKind::Farmstead;
        LandStructureGroup group = LandStructureGroup::Wayside;   ///< what planned it (not in LandStructuresHash)
        LandRole role = LandRole::Waypost;                        ///< why it stands here (not in LandStructuresHash)
        int cluster = -1;                                         ///< the sites of one cluster share it (not in LandStructuresHash)
        glm::vec2 at{0.0f};       ///< world metres of the footprint's middle
        int turn = 0;             ///< quarter turns (0..3) of the front, which faces +x at turn 0 and turns towards +z
        float ground = 0.0f;      ///< the floor level in metres (the footprint's lowest ground)
        float radius = 0.0f;      ///< metres from `at` that hold every record's footprint
        FortPlan plan;            ///< `records` in stamp order; the other fields stay unset
        glm::ivec3 min{0}, max{0};   ///< voxel bounds of every record, [min, max)
        uint32_t hash = 0;        ///< the hash its choices came from (a shrine's layout and elements; not in LandStructuresHash)
        std::vector<glm::vec3> gates;   ///< a village ring arc's gates: the middle of each on its ground (not in LandStructuresHash)
        /// A village ring arc's gate openings, one per `gates` entry: the inner faces of its two posts (world metres, x and z),
        /// the lowest ground in it (the floor) and whether a road goes through (not in LandStructuresHash). The village's
        /// doors hang here (sim::VillageGateTemplate).
        struct GateSpan {
            glm::vec2 a{0.0f}, b{0.0f};
            float floor = 0.0f;
            bool road = false;
        };
        std::vector<GateSpan> gateSpans;
        /// A goblin mine's places (goblin-mines.md "The plan"; not in LandStructuresHash): where its goblins stand, the
        /// chief last, and a chain of points that a straight walk joins, from the yard to the last hall.
        std::vector<glm::vec3> homes;
        std::vector<glm::vec3> way;
        std::vector<LandLift> lifts;   ///< [phys-6] a hill tower's hoist (not in LandStructuresHash)
    };

    /// @brief A place where the smugglers' gang rests (engine/docs/design/enemies.md "[foe-4] as built").
    struct SmugglerStop {
        bool camp = true;         ///< a camp with its fire; false: a lookout at the forest's edge
        glm::vec3 at{0.0f};       ///< the trail's point where the gang's file halts, on the map's ground
        glm::vec3 middle{0.0f};   ///< a camp's fire on its ground; a lookout: `at`
        glm::vec2 facing{1.0f, 0.0f};   ///< x z, unit: a camp's from `at` to the fire, a lookout's out over the grassland
        uint32_t point = 0;       ///< `at`'s index in SmugglerRoute::points
        int site = -1;            ///< the camp's index in LandStructures::sites
    };

    /// @brief The smugglers' loop of forest trail and its stops (PlanSmugglers); empty on a map with no such forest.
    struct SmugglerRoute {
        glm::vec2 min{0.0f}, max{0.0f};   ///< the band it never leaves, world metres x z
        float step = 1.0f;                ///< metres between two points (about 1)
        std::vector<glm::vec3> points;    ///< a closed line on the map's ground: the last point joins the first
        std::vector<SmugglerStop> stops;  ///< in the trail's order; the first is a camp
        glm::ivec2 maskMin{0}, maskSize{0};   ///< the worn ground's bits, half metres
        std::vector<uint8_t> mask;
        bool Empty() const { return stops.empty(); }
        float Length() const { return step * static_cast<float>(points.size()); }
        /// The worn ground of the trail: the generator makes it as a footpath and keeps the trees and plants off it.
        bool OnTrail(float x, float z) const;
    };

    /// @brief Every structure of a map and a spatial index of their voxel bounds.
    struct LandStructures {
        SmugglerRoute smugglers;              ///< the gang's trail through the eastern forest
        std::vector<LandStructureSite> sites;
        int bucket = 256;                     ///< voxels per index cell along x and z
        glm::ivec2 cellMin{0}, cells{0};      ///< the index's first cell and size
        std::vector<std::vector<uint32_t>> index;   ///< site indexes per cell (x fastest)
    };

    /**
     * @brief Places the structures on the starter region's fine grid by reason (engine/docs/design/settlements.md
     * "The settlement planner"): the land's features every 10 m, then each role's clusters where the features give it a
     * reason, best score first, within a quota per region; the same kind 300 m from itself outside a cluster, clusters
     * 38 m apart, clear of water, routes, Hollowkeep's site and its approach, and the village, landing, cave and
     * landmark. None without a fine grid.
     */
    LandStructures PlanLandStructures(const LandMap& map, const LandGeneratorSettings& land);

    /// @brief Plans one structure of `kind` at world metres `at` on the map's ground, its front turned `turn` quarter turns,
    /// its hashed choices taken from `hash` (PlanLandStructures places each site with it; the structure bench calls it
    /// directly).
    LandStructureSite PlanLandStructureAt(const LandMap& map, const LandGeneratorSettings& land, LandStructureKind kind, glm::vec2 at, int turn,
                                          uint32_t hash);

    /// @brief Adds the smugglers' camps to `structures` and plans their trail: 3 or 4 camps and up to 2 lookouts in the
    /// forest band east of the village, joined in one loop. Nothing changes on a map whose band has no room for 3 camps.
    /// PlanLandStructures calls it last, so no other site moves for it.
    void PlanSmugglers(const LandMap& map, const LandGeneratorSettings& land, LandStructures& structures);

    /// @brief Adds the flooded cave between Hollowkeep's cistern and the mine's pillar gallery. It is drawn for the hill of
    /// the world map: nothing changes on a map whose castle and mine stand otherwise. PlanLandStructures calls it last.
    void PlanFloodedCave(const LandMap& map, const LandGeneratorSettings& land, LandStructures& structures);

    /// @brief What a swimmer meets on the way between 2 places (FindSwimWay).
    struct SwimWay {
        bool reached = false;
        float longestDive = 0.0f;   ///< metres without air, the least that a way to the goal can have
        int dives = 0;              ///< the stretches of more than 2 m without air
    };

    /// @brief Looks for a way from `from` to `to` (feet, world metres, both with air) inside [lo, hi] for a body that stands,
    /// climbs 1.125 m and swims; `voxel` gives the material of a voxel. Steps of 0.25 m along the axes, so a slanting
    /// dive counts longer than it is.
    SwimWay FindSwimWay(const std::function<uint8_t(const glm::ivec3&)>& voxel, uint8_t water, float voxelSize, glm::vec3 lo, glm::vec3 hi, glm::vec3 from,
                        glm::vec3 to);

    /// @brief The rules of the smugglers' trail: inside the band and the forest, dry, 180 m or more from the village,
    /// outside the castle's event zone, through no structure, the camps 60 m or more apart. "" when they hold (or there
    /// is no trail), else the first broken rule.
    std::string CheckSmugglerRoute(const LandMap& map, const LandGeneratorSettings& land, const LandStructures& structures);

    /// @brief A hash of the trail's points and stops (part of LandStructuresHash).
    uint64_t SmugglerRouteHash(const SmugglerRoute& route);

    /// @brief A hash of every site and record (the kinds, the places, every record field's bits).
    uint64_t LandStructuresHash(const LandStructures& structures);

    /// @brief The sites whose voxel bounds meet columns [x0, x1) x [z0, z1), in plan order.
    void LandStructuresIn(const LandStructures& structures, int x0, int z0, int x1, int z1, std::vector<uint32_t>& out);

    /// @brief The lowest and highest voxel rows the structures write in columns [x0, x1) x [z0, z1); false if none.
    bool LandStructureRows(const LandStructures& structures, int x0, int z0, int x1, int z1, int& lo, int& hi);

    /// @brief True when world metres (x, z) lie within `margin` of a structure's voxel bounds. The flooded cave does not count:
    /// the land over it stays as it is.
    bool NearLandStructure(const LandStructures& structures, float voxelSize, float x, float z, float margin);

    /// @brief The colour of a kind on the structures' review picture (RGB).
    std::array<uint8_t, 3> LandStructureColour(LandStructureKind kind);

    /// @brief The starter picture (`land_starter.png`) with every site's voxel bounds drawn in its kind's colour: the
    /// review picture of the plan (`vortex_land` writes it as `land_structures.png`).
    bool WriteLandStructuresPicture(const LandMap& map, const LandGeneratorSettings& settings, const LandStructures& structures,
                                    const std::filesystem::path& path, std::string& error);

    /// @brief Writes the structures' voxels into one chunk (after the ground and the plants: they replace them).
    void StampLandStructures(const LandStructures& structures, const WorldMaterials& materials, float voxelSize, const glm::ivec3& coord,
                             const float* ground, Chunk& chunk);

    /// @brief Builds the spatial index of `structures.sites` (PlanLandStructures does it; a test that makes its own sites
    /// calls it before LandStructuresIn or StampLandStructures).
    void IndexLandStructures(LandStructures& structures, float voxelSize);

    /// @brief The first site of `kind`, or null.
    const LandStructureSite* FindLandStructure(const LandStructures& structures, LandStructureKind kind);

    // --- The summit tower's course (engine/docs/design/summit-tower.md) -------------------------------------------

    /// @brief What a section of the course asks for. The values name them in logs and the HUD only.
    enum class TowerMove : uint8_t {
        Updraft = 0,          ///< a tap on the floor under the feet: the Lift carries the caster up beside a ledge
        Dash = 1,             ///< a tap along the aim: 8 m across a gap in the stair
        // 2 was Permafrost Climb (its ledges): the spell no longer climbs (2026-12-10), so no section uses it.
        SpireStairs = 3,      ///< Rising Spire, a tap on a wall: knit stairs up to its top
        MeteorLeap = 4,       ///< a tap at the landing: the caster's own arc over a gap to a higher landing
        SpireBridge = 5,      ///< Rising Spire drawn across a gap (a Rise from `from` to `aim`): a knit deck
        SlidingSlabs = 6,     ///< no spell: stair slabs that slide into the wall and out again; cross while they are out
    };
    inline constexpr int kTowerMoves = 7;
    /// @brief The spell's name on the HUD ("Updraft", "Dash", "Rising Spire", "Meteor Leap"), or
    /// "Sliding Stair" for the slabs.
    const char* TowerMoveSpell(TowerMove move);

    /// @brief An axis-aligned box in world metres; `Contains` tests feet.
    struct TowerBox {
        glm::vec3 min{0.0f}, max{0.0f};
        bool Contains(const glm::vec3& p) const {
            return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y && p.z >= min.z && p.z <= max.z;
        }
    };

    /// @brief One cast of a section and where the feet go after it (world metres).
    struct TowerStep {
        TowerMove move = TowerMove::Updraft;
        glm::vec3 from{0.0f};   ///< the feet where the cast starts (a pad, an edge, the floor in front of a wall)
        /// the point to cast at; SpireBridge: the stroke's end (its start is `from`); SlidingSlabs: where to walk
        glm::vec3 aim{0.0f};
        glm::vec3 onto{0.0f};   ///< where the feet stand once the move is done; its height is that floor's
    };
    inline constexpr size_t kTowerStepsMax = 4;

    /// @brief One section of the spiral stair: a break in it that one spell (or the slabs' timing) crosses. The first
    /// turn teaches each move with room to spare; the second turn is the Ascent's trial line (puzzles.md "The Ascent"):
    /// the same moves at the edge of their reach, and no how-to line.
    struct SummitTowerStage {
        TowerMove move = TowerMove::Updraft;
        bool trial = false;     ///< the second turn
        TowerBox zone;          ///< the feet in it: the section's hint shows
        std::vector<TowerStep> steps;   ///< at most kTowerStepsMax, in order; the guide's cast starts at `steps[0].from`
        TowerBox goal;          ///< the feet on its floor in it: the section is passed
        float floor = 0.0f;     ///< the floor the section starts on
        float goalFloor = 0.0f; ///< the floor of its goal
        float gap = 0.0f;       ///< the widest gap (Dash, Meteor Leap, Rising Spire) or rise (Updraft, Rising Spire stairs), metres
    };

    /// @brief A slab of a sliding stair: out of the wall it is the stair, in the wall it leaves a gap over the shaft.
    /// sim::PlanBuildingDoors makes each a Portcullis-kind mechanism that slides along `in` (out at maxPos), and
    /// sim::DoorSet drives it on a cycle of kTowerSlabPeriod ticks: it starts to slide out at `phaseTicks + n *
    /// kTowerSlabPeriod` and starts to slide back in `outTicks` later.
    struct SummitTowerSlab {
        TowerBox box;            ///< the slab out (its top the stair's floor), world metres
        glm::ivec3 inward{0};    ///< the unit step (world voxels) toward the wall it slides into
        float travel = 0.0f;     ///< metres it slides in (its depth across the stair)
        uint16_t phaseTicks = 0; ///< its cycle's offset from tick 0
        uint16_t outTicks = 0;   ///< from the start of its slide out to the start of its slide in
    };
    inline constexpr uint16_t kTowerSlabPeriod = 300;   ///< ticks of one cycle (5 s)
    inline constexpr uint16_t kTowerSlabSlideOut = 45;  ///< ticks to slide out (0.75 s)
    inline constexpr uint16_t kTowerSlabSlideIn = 20;   ///< ticks to slide in (a third of a second)

    /// @brief A swinging trap (traps.md "Trap devices", kind Blade): a head on an arm that swings about a horizontal pivot
    /// on a cycle. sim::PlanBuildingDoors makes it a Blade-kind mechanism, and sim::DoorSet swings it from -swing to
    /// +swing in periodTicks / 2 ticks and back; the first swing starts at phaseTicks. It passes the bottom at
    /// phaseTicks + periodTicks / 4 + n * periodTicks / 2 (sim::BladeBottomTick): a Shove zone and the blade's damage
    /// strike there (sim::TrapSet).
    struct LandTrapBlade {
        glm::vec3 pivot{0.0f};       ///< world metres, on voxel edges across the axis
        glm::ivec3 axis{1, 0, 0};    ///< the pivot's world axis: a unit step along x or z
        float arm = 2.5f;            ///< metres from the pivot down to the head's top
        glm::vec3 head{1.25f, 0.75f, 0.25f};   ///< metres: along the axis, its height, across (along the swing)
        uint16_t swing = 364;        ///< the half swing in hinge units (4096 a turn)
        uint16_t periodTicks = 180;  ///< a whole cycle: two swings (a multiple of 4)
        uint16_t phaseTicks = 0;
        float floor = 0.0f;          ///< world metres: the floor under the bottom of the swing (the hazard's line)
        float spanHalf = 1.25f;      ///< metres: the hazard's line along the swing, each way from under the head
        float radius = 0.75f;        ///< metres: the hazard's reach round its line
        bool log = false;            ///< a timber log (else an iron blade)
    };
    /// @brief A crumbling block (traps.md "Trap devices", kind Drop): feet on it make it sag (the tell), then it falls
    /// `drop` metres and rises back into its place (sim::DoorSet).
    struct LandTrapCrumble {
        TowerBox box;                ///< the block in its place, world metres
        float drop = 3.0f;           ///< metres it falls
    };
    /// @brief The traps of one site.
    struct LandTraps {
        std::vector<LandTrapBlade> blades;
        std::vector<LandTrapCrumble> crumbles;
    };

    /// @brief [tower-5] The arena on the tower's top: a round floor over the gallery (summit-tower.md "The arena"). World
    /// metres.
    struct TowerArena {
        float floor = 0.0f;         ///< the fighting floor
        glm::vec3 centre{0.0f};     ///< its middle
        float radius = 0.0f;        ///< its rim
        float clear = 0.0f;         ///< the landing floor's radius: nothing on it stands over the floor
        glm::vec3 perch{0.0f};      ///< the middle of the perch's top, over the tower's door
        std::vector<glm::vec3> clings;   ///< the sills the dragon clings to, on the rim; k and k ^ 1 face each other
        std::vector<TowerBox> islands;   ///< the blocks out of a fire over the floor (the last: the gatehouse's roof)
        float ledgeFloor = 0.0f;    ///< the catch ledges' floor under the rim
        glm::vec3 entrance{0.0f};   ///< where the last stair comes out
        TowerBox portal;            ///< the stair's doorway in the gallery: a seal's place
        TowerBox pocket;            ///< the stone under the portal that a seal slides down into
        glm::vec3 gather{0.0f};     ///< the gallery's floor beside the portal: the party gathers, the dead come back
    };

    /// @brief The course of a summit tower site (SummitTowerCourseOf).
    struct SummitTowerCourse {
        bool placed = false;
        std::vector<SummitTowerStage> stages;   ///< the spiral's sections, bottom to top
        std::vector<SummitTowerSlab> slabs;     ///< the sliding stairs' slabs, bottom to top
        LandTraps traps;            ///< [trap-1] the swinging blades over the plain flights, the crumbling corners
        TowerBox top;               ///< the gallery's air over the walkway
        float topFloor = 0.0f;
        TowerArena arena;
        glm::vec3 door{0.0f};       ///< outside the door, on the step
        glm::vec3 centre{0.0f};     ///< the shaft's middle on its floor
        /// @brief The section whose zone holds `feet` (the later one where two meet), kTop on the top, -1 outside.
        int StageAt(const glm::vec3& feet) const;
        static constexpr int kTop = 1000;
    };

    /// @brief The course of `site` (a SummitTower; not placed for any other kind), from its place, turn and floor.
    SummitTowerCourse SummitTowerCourseOf(const LandStructureSite& site);

    /// @brief [trap-1] The traps of `site`: a summit tower's (SummitTowerCourse::traps), a goblin mine's (the log in
    /// the low drift) and its maze's (a log and two blades); none for any other kind.
    LandTraps LandTrapsOf(const LandStructureSite& site);

    /// @brief The farthest a mine's light is drawn from the camera (goblin-mines.md "The visual style"), metres: the halls behind the
    /// rock cost nothing.
    inline constexpr float kMineLightReach = 35.0f;
    /// @brief The same for the lights of the mine's maze, metres: its ways are short and its walls are thick, and from the mine over it
    /// none of them shows.
    inline constexpr float kMazeLightReach = 12.0f;
    /// @brief The least rock over the halls of a goblin mine (goblin-mines.md "What stands today, and the space there is").
    inline constexpr float kMineRockCover = 8.0f;
    /// @brief The longest way without air in the flooded cave, metres (swimming.md "Limits for level design").
    inline constexpr float kCaveLongestDive = 35.0f;

    /// @brief The rock over one hall of a goblin mine or of the flooded cave: the least vertical distance from its roof, the rough steps of 1 m
    /// included, to the ground over it, and where.
    struct MineCover {
        const char* hall = "";
        float cover = 0.0f;
        glm::vec2 at{0.0f};
    };
    /// @brief The cover of each hall of `site` (FortPlan::rooms but the yard, the adit and the scaffold), every metre; empty
    /// for any other kind.
    std::vector<MineCover> MineRockCoverOf(const LandMap& map, const LandGeneratorSettings& land, const LandStructureSite& site);

    /// @brief The summit tower on any ground: `floor` is its ground floor's level and `footing` the bottom of its
    /// foundation (metres). PlanLandStructures takes both from the map's ground; tests build one on flat ground.
    LandStructureSite PlanSummitTower(const WorldMaterials& materials, float voxelSize, glm::vec2 at, int turn, float floor, float footing);
    // --- The tally shrine (engine/docs/design/structures.md "The tally shrine") ----------------------------------------

    /// @brief A shrine's layout, from its hash: the hall's size, its niches and the stone screen.
    enum class ShrineLayout : uint8_t {
        Pair = 0,     ///< a hall of 12 m, one niche in the middle of each side wall
        Cross = 1,    ///< a hall of 14 m, two niches in each side wall
        Screen = 2,   ///< a hall of 14 m, a niche in each side wall at the front, a stone screen with an arch across the back half and a third niche behind it
    };
    inline constexpr int kShrineLayouts = 3;
    const char* ShrineLayoutName(ShrineLayout layout);

    /// @brief The element of a device place (magic.md's elements; [pz-5] puts a device of it there). Logs and tests only.
    enum class ShrineElement : uint8_t { Metal = 0, Thermal = 1, Pressure = 2, Frost = 3 };
    const char* ShrineElementName(ShrineElement element);

    /// @brief One device niche: a recess in a side wall with the bedrock core behind it (world metres).
    struct ShrineNiche {
        TowerBox box;            ///< the niche's air: a device stands in it
        glm::vec3 glyph{0.0f};   ///< the middle of its back face, 1.5 m over the floor: where a glyph shows
        glm::vec3 stand{0.0f};   ///< the floor in front of it where a player works it
        TowerBox core;           ///< the bedrock behind its back face (the structure bench's core check)
        ShrineElement element = ShrineElement::Metal;
    };

    /// @brief The places of a tally shrine (TallyShrineOf): what [pz-5] fills with devices, and what the bench checks.
    struct TallyShrine {
        bool placed = false;
        ShrineLayout layout = ShrineLayout::Pair;
        std::array<ShrineElement, 2> elements{};   ///< the element pair; the niches take them in turn
        float floor = 0.0f;           ///< the hall's floor (the plinth's top)
        glm::vec3 door{0.0f};         ///< outside the door on the pad, in front of the plinth's steps
        glm::vec3 eye{0.0f};          ///< the doorway's inner end, 1.6 m over the sill: the sight lines' start
        TowerBox hall;                ///< the hall's air
        TowerBox vaultDoor;           ///< the opening in the back wall: [pz-5]'s Seal stands in it
        glm::vec3 vaultGlyph{0.0f};   ///< the middle of the vault door's hall side, 1.25 m over the floor
        TowerBox vault;               ///< the vault's air behind it
        glm::vec3 tally{0.0f};        ///< the top of the tally slab at the vault's back
        TowerBox screen;              ///< Screen: the stone screen's arch (its opening); else empty
        std::vector<ShrineNiche> niches;
    };

    /// @brief The places of `site` (a TallyShrine; not placed for any other kind), from its place, turn, floor and hash.
    TallyShrine TallyShrineOf(const LandStructureSite& site);

    // --- The ruin's cellar (engine/docs/design/structures.md "The ruin's cellar") --------------------------------------

    /// @brief The places of a ruin's cellar (RuinCellarOf): what the `vault-of-three` devices fill (world metres).
    struct RuinCellar {
        bool placed = false;
        glm::vec3 middle{0.0f};   ///< the room's reference point on its floor: the devices' origin
        glm::vec3 door{0.0f};     ///< on the ground at the top of the stair
        TowerBox room;            ///< the room's air
        TowerBox vaultDoor;       ///< the opening in the back wall: the seal stands in it
        TowerBox vault;           ///< the vault's air behind it
    };
    /// @brief The places of `site` (a RuinCellar; not placed for any other kind), from its place, turn and floor.
    RuinCellar RuinCellarOf(const LandStructureSite& site);
    /// @brief The deepest floor of a cellar under the top of its stair, metres (32 steps of 0.25 m).
    inline constexpr float kCellarStair = 8.0f;

    // --- The maze under the goblin mine (engine/docs/design/goblin-mines.md "The maze") --------------------------------

    inline constexpr int kMineMazeWide = 8, kMineMazeDeep = 7;   ///< its cells along the mine's u and v
    /// @brief The layout of the maze: which cells join, which doors its districts use, the elements of its first lock.
    struct MineMazePlan {
        std::array<uint8_t, size_t(kMineMazeWide * kMineMazeDeep)> open{};   ///< cell (i, j) at i + j * kMineMazeWide; bit 0: open to +u, bit 1: to +v
        int door1 = 2;   ///< the column (2 or 3) where the miners' drifts meet the first lock; it opens to the warren in the other one
        int door2 = 0;   ///< the row (0 or 1) of the log's narrow place; the second lock is entered from the other one
        int door3 = 0;   ///< the row (0 or 1) where the second lock opens
        std::array<ShrineElement, 2> elements{};
        std::vector<glm::ivec2> way;   ///< the shortest way of each district in turn, cell by cell
        /// @brief Two neighbours are joined.
        bool Open(glm::ivec2 a, glm::ivec2 b) const;
    };
    /// @brief The layout from a hash, in integers only: every district is a tree of its cells with one loop.
    MineMazePlan PlanMineMaze(uint32_t hash);

    /// @brief A locked room of the maze (world metres).
    struct MineMazeLock {
        glm::vec3 middle{0.0f};     ///< the devices' origin, on the floor
        int turn = 0;               ///< the quarter turns of its template (sim::TurnPuzzle)
        float doorX = 0.0f;         ///< the seal's door along the template's x
        glm::vec3 approach{0.0f};   ///< on the floor before its way in
        TowerBox door;              ///< the opening that its seal stands in
    };
    /// @brief The places of the maze (MineMazeOf).
    struct MineMaze {
        bool placed = false;
        glm::vec3 entrance{0.0f};   ///< the shaft's head, at the smelter's floor
        glm::vec3 exit{0.0f};       ///< the head of the way out, at the Mother Lode's floor
        std::array<ShrineElement, 2> elements{};
        std::array<MineMazeLock, 3> locks;   ///< the pair of runes, the thicket, the vault of three
        TowerBox vault;             ///< the Ledger's vault behind the third lock
        TowerBox back;              ///< the opening from the vault to the way out: a second seal of the third lock stands in it
    };
    /// @brief The places of `site` (a MineMaze; not placed for any other kind), from its place, turn, floor and hash.
    MineMaze MineMazeOf(const LandStructureSite& site);
}
