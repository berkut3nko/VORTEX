module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

export module vortex.voxel:fort;

import :chunk;
import :material;
import :land;

// Hollowkeep as stamped generator output (engine/docs/design/fortress.md, [fort-1]): a plan of records made from the
// baked land map's site, and a stamper that writes the records' voxels inside chunk generation. Like the bake, the
// plan uses only +, -, *, /, sqrt, floor and ceil on floats, so every machine makes the same records.

export namespace vortex::voxel {

    /// @brief What a fort record draws (fortress.md "Architectural grammar and module rules").
    enum class FortShape : uint8_t {
        Box = 0,      ///< a box of one material (0: air) in world metres
        Wall = 1,     ///< a wall run: foundation, batter, faces and core, buttresses, string courses, parapet, merlons
        Block = 2,    ///< a tower, a gate tower or the keep: batter, shell, floors, a flat top, parapet, merlons
        Trench = 3,   ///< the ditch: air down to a level floor with 1:1 sides, in the curtain's sectors at the gate
        Vault = 4,    ///< a barrel vault's air: a half circle over the footprint [a, b] from `lo`, along x (id 0) or z (id 1)
        Tunnel = 5,   ///< a lined passage from a to b, its floor rising from `lo` to `hi`: the culvert's crawl and room
        Spiral = 6,   ///< a lined spiral stair in a shaft of radius `half` around a, from `lo` up to the ground at `hi`; open below `lo + height`
        Roof = 7,     ///< a pitched roof from its eaves at `lo`: a cone or pyramid (`roof` Cone, the footprint of `block`) or a gable
        LeanTo = 8,   ///< a timber-framed building against the curtain's inner face from a to b, `half` deep, its floor at `lo`
        Scaffold = 9, ///< construction scaffolding along a face from a to b, standing out along `out`, decks every 2.5 m from `lo` up to `hi`; `height` the rise of a flight from the ground to `lo` (0: the lowest deck stands on the ground, solid under it; < 0: no flight from the ground)
        Beam = 10,    ///< an oriented box of `id` (0: air) from a to b, `half` either side, from `lo` to `hi`, rising `height` from a to b
        /// Terrain (castle-siege.md "What the stamper must learn"): a rock outline (`points`, x and z) cut or filled to a
        /// level top `hi`, its faces sheer (kFortRockFace) out to where they meet the ground; `id` the faces and
        /// the rim, `fill` the inside, `cover` the top's 0.25 m (0: `id`). A crag, a scarp, a ward's floor, the ditch; a
        /// land structure's pad (land.md "Foundations"), whose banks slope `height` (the cut) and `length` (the fill)
        /// metres up per metre out (0: sheer). A castle terrace's corners carry the cut bank's slope of the edge from each
        /// to the next in their third value (castle-siege.md "The castle on its hill" 8; 0: sheer, that edge meets
        /// another ward), in place of `height`.
        Crag = 11,
        /// Terrain: a bed `half` either side of the line `points` (x, z, height), cut or filled to the line's height, its
        /// banks sloping `height` (the cut) and `length` (the fill) metres up per metre out (0: sheer); `cover` its top,
        /// `fill` the rest, `id` a kerb 0.5 m high on its edge where it stands on fill.
        Road = 12,
        /// Letters cut into a face (castle-interiors.md "Data"): the voxels of one layer that the glyphs of
        /// `FortPlan::texts[text]` cover become `id`. The text starts at `a` (world x, z of its first column's near edge)
        /// and reads along `b`. On a wall (`out` zero) the layer is the voxels whose centres lie within 1 voxel on the
        /// right of `b`, (b.y, -b.x), and the rows fall from `hi` down; on a floor the layer is the row under `hi` and the
        /// rows run along `out` from `a`. `min`..`max` only bound the layer. Each glyph is 3 x 5 voxels with 1 voxel
        /// between glyphs (FortGlyph), or `half` metres for each voxel of the font (0: 1 voxel), for a sign read from afar.
        Carve = 13,
        /// A cavern's air: the box [a, b] from `lo` to `hi` with rough rock round it. Its walls and its roof step out by 0 to
        /// `half` metres and its upper edges are cut back by about `height` (a rough vault), the steps from an integer hash
        /// on 2 m and 0.5 m lattices of the world. The floor at `lo` is flat. Rock it leaves is never cut free. With `fill` set,
        /// the stone round the air (kCavernSkin voxels behind the deepest step) shows its layers: bands of `fill` and, under
        /// the vault, of `cover`, 1 to 2 m thick, that dip and step along the wall. Water stands
        /// `length` metres deep in the air (0: dry).
        Cavern = 14,
        /// A vein in a rock face: stone within `half` of the line a to b and between `lo` and `hi`, rising `height` from a to
        /// b, becomes `id`, in lumps of 0.25 m from an integer hash. It changes stone only: no air, no timber, no floor
        /// laid in another material.
        Vein = 15,
    };

    /// @brief The width and the height of a carved glyph, and the voxels from one glyph's start to the next.
    inline constexpr int kFortGlyphWidth = 3, kFortGlyphHeight = 5, kFortGlyphAdvance = 4;

    /// @brief How far behind a Cavern's deepest step its bands reach, voxels.
    inline constexpr int kCavernSkin = 2;

    /// @brief Bumped whenever a table of the stamper changes (the lean-to kits, the glyph font): FortPlanHash mixes it in,
    /// because it hashes the records and not the tables.
    inline constexpr uint32_t kFortStampRevision = 6;

    /// @brief A gate tower's shell (metres). Its stair's shaft fills the middle, so the ring between them is 0.75 m: a player
    /// (0.6 m) walks from the door to the stair's foot, and past the stair from one wall walk to the next.
    inline constexpr float kGateTowerShell = 0.75f;

    /// @brief Whether the glyph of `c` (A-Z, 0-9, the space, and the tally marks '|' (2 marks) and '!' (1 mark); any other
    /// is blank) covers its voxel (column, row), row 0 at the top.
    bool FortGlyph(char c, int column, int row);

    /// @brief A rock face of the terrain records: metres up per metre out, so steep that a face is a cliff. A sloped face is a
    /// stair for anyone who walks along it: where its edge runs a little askew to the grid, each voxel column rises less
    /// than the character's step of 0.35 m (the structure bench's siege checks found such walks up 70- and 83-degree faces).
    inline constexpr float kFortRockFace = 1000.0f;

    /// @brief The kinds of LeanTo records (fortress.md "Lean-to buildings").
    enum class FortBuilding : uint8_t { Stables = 0, Forge = 1, Barracks = 2, Kitchen = 3, Granary = 4, Workshop = 5, Armory = 6 };

    /// @brief The kinds of Roof records.
    enum class FortRoof : uint8_t {
        Cone = 0,     ///< rising `height` per metre in from the eave at `half` over the footprint of `block` around a, facing b
        Gable = 1,    ///< a ridge along b through a, `length` either side; the slopes fall `height` per metre to `half`
    };

    /// @brief Bits of FortRecord::trim.
    enum FortTrim : uint8_t {
        FortTrim_Machicolations = 1,   ///< Block: the parapet stands 0.75 m out on stepped corbels, with drop holes between
        FortTrim_Hoarding = 2,         ///< Wall: a timber gallery outside the parapet at the walk's level
        FortTrim_Unfinished = 4,       ///< Block: the top 2 m of the shell ragged, no crown and no roof (under construction)
        FortTrim_NoBackDoor = 8,       ///< Block (a tower): no door at its back (the keep or the inner wall stands behind it)
        FortTrim_Free = 16,            ///< Beam or thin box: meant to hang free of what lies under its ends (a collapse set piece, a bar out of a wall)
        FortTrim_Ivy = 32,             ///< Wall: ivy in strands on its outer face (an old face)
        FortTrim_Rooted = 128,         ///< Box: rock left standing, meant to end in the rock over it (a mine's pillar, the lining of a room cut into rock)
        FortTrim_Ward = 64,            ///< Crag: a ward's terrace (castle-siege.md "The castle on its hill"; no hill to bank a wall)
        FortTrim_EarthBank = 128,      ///< Crag, Road: its banks past its level part are earth (grass over dirt), not `id`
    };

    /// @brief The kinds of Block records.
    enum class FortBlock : uint8_t {
        Tower = 0,       ///< a D-shaped flank tower: square at the back, half an octagon outward
        Keep = 1,        ///< the keep: square, a granite lower shell, corner turrets, the sanctum's keel floor
        GateTower = 2,   ///< a round-fronted gate tower: as a flank tower, facing along the gate's axis
        /// The mage tower (castle-interiors.md "The mage tower"): a free-standing octagon of half `half` with a 1.25 m
        /// shell and no batter, plank floors every 4.4 m, a flat deck at `hi` with a parapet, its stair 1.75 m from its
        /// middle along -(-b.y, b.x); the door at its back, and a door on its front at the level of a walk (walkLeft or
        /// walkRight).
        MageTower = 3,
    };
    /// @brief The mage tower's shell, the height from one of its floors to the next, and its stair's offset from its middle.
    inline constexpr float kMageTowerShell = 1.25f, kMageTowerStorey = 4.4f, kMageTowerStairOffset = 1.75f;

    /// @brief The part of the castle a record belongs to (the plan's sections; the structure bench groups and filters by
    /// it). Not in FortPlanHash: it changes no voxel.
    enum class FortPart : uint8_t {
        None = 0, Ditch, Bridge, Curtain, InnerWall, Towers, GateTowers, Gatehouse, Culvert, LeanTos, Walkway, Keep, Scaffolds, Rooms,
        Site,        ///< the terrain records: the mound, the wards' floors, the crags, the road
        Barbican,    ///< the barbican's walls, the spur wall and the outer gate
        Ramp,        ///< the walled ramp from the outer ward to the inner gate
        Stairs,      ///< the keep's timber stair and rock stair
        WeakSpots,   ///< the filled-in gate, the shored bay, the drain, the chute, the well
        Tunnel,      ///< the secret stair tunnel, its plug and the cistern
        Interiors,   ///< the rooms' fit-out (castle-interiors.md): furniture, hangings, carved letters
        KeepWall,    ///< the shield wall: the curtain's high run on the uphill side
        Terraces,    ///< the terraces' retaining walls and streets
    };
    inline constexpr int kFortParts = 23;

    /// @brief The name of a part in logs and on the bench's command line ("curtain", "gate-towers", ...; "none").
    const char* FortPartName(FortPart part);

    /// @brief One record of the plan. All lengths are world metres; `min` / `max` bound the voxels it writes.
    struct FortRecord {
        FortPart part = FortPart::None;
        FortShape shape = FortShape::Box;
        FortBlock block = FortBlock::Tower;
        uint8_t id = 0;              ///< Box: the material (0 is air)
        glm::vec2 a{0.0f};           ///< Box: min (x, z). Wall: the run's start. Block: the centre. Trench: unused
        glm::vec2 b{0.0f};           ///< Box: max (x, z). Wall: the run's end. Block: the outward unit vector
        float lo = 0.0f;             ///< Box: the bottom. Wall: the walk at a. Block: the floor level. Trench: the floor
        float hi = 0.0f;             ///< Box: the top. Wall: the walk at b. Block: the top of the shell
        float half = 0.0f;           ///< Wall: half the thickness. Block: half the size. Spiral: the shaft's radius
        float gapLo = 0.0f;          ///< Wall: no wall where the distance along the run lies in [gapLo, gapHi]
        float gapHi = -1.0f;
        float walkLeft = -1.0e30f;   ///< Block: the wall walk on the tower's left (+side) and right; a door at each
        float walkRight = -1.0e30f;
        float walkLeftU = 0.0f;      ///< Block: each walk door's middle on the tower's face, along `b` (u) and its side (v):
        float walkRightU = 0.0f;     ///<        where the walk's centre line leaves the tower's D shape
        float walkLeftV = 0.0f;
        float walkRightV = 0.0f;
        glm::vec2 walkLeftDir{0.0f};  ///< Block: the walk's centre line out of the tower, a unit vector in (u, v); the door is
        glm::vec2 walkRightDir{0.0f}; ///<        1 m wide across it
        float clearAt = -1.0e30f;    ///< Wall: no buttress within 3 m of this distance along the run (the culvert)
        float flatA = 0.0f;          ///< Wall: the walk stays level this far from a and from b (beside a tower), ramping
        float flatB = 0.0f;          ///<       between
        uint8_t caps = 0;            ///< Tunnel: 1 a wall at a with a crawl-sized doorway, 2 a wall at b. Wall: 1 a plain
                                     ///<       face whose merlons step with the walk, 2 a plain parapet (a retaining wall).
                                     ///<       Block: 1 a plain face (no string courses)
        uint8_t trim = 0;            ///< FortTrim bits
        FortBuilding building = FortBuilding::Stables;   ///< LeanTo: its kind
        glm::vec2 out{0.0f};         ///< LeanTo: into the bailey (away from the wall). Scaffold: away from the face
        float patchLo = 0.0f;        ///< Wall: a brick repair patch and a gap in the parapet between these distances along
        float patchHi = -1.0f;       ///<       the run
        FortRoof roof = FortRoof::Cone;
        float length = 0.0f;         ///< Roof (Gable): half the ridge's length. Cavern: the depth of its water
        float height = 0.0f;         ///< Tunnel: the clear height over its floor
        float grateTo = 0.0f;        ///< Tunnel: an iron grate in its first metres from a; a granite frame to twice that
        float bulkheadAt = -1.0f;    ///< Tunnel: an iron-bound oak bulkhead 0.25 m thick at this distance from a
        /// Crag: the outline's corners (x, z; the third value unused). Road: the line's points (x, z, the bed's height).
        /// Wall: `out` (when not zero) is the outward side instead of away from the keep.
        std::vector<glm::vec3> points;
        /// Crag: per corner, how far out its flank runs for each metre it falls (0: sheer), blended along the edges; `half`
        /// is then the flank's relief. Empty: one fill bank of `length`.
        std::vector<float> runs;
        uint8_t corners = 0;         ///< Crag, Road: the size of `points`
        uint8_t fill = 0, cover = 0; ///< Crag, Road: the inside's material and the top's (0: `id`). Cavern: its bands (0: none)
        uint8_t text = 0;            ///< Carve: the index of its text in FortPlan::texts
        glm::ivec3 min{0};           ///< voxel bounds of what the record writes, [min, max)
        glm::ivec3 max{0};
    };

    /// @brief The movable props of the castle (fortress.md "Movable props").
    enum class FortProp : uint8_t { Plank = 0, Beam = 1, Ladder = 2, Crate = 3, Barrel = 4, Cart = 5, Table = 6, HayWagon = 7 };

    /// @brief Where a prop goes: the template drops it onto what stands under `at` (world metres), its long side along
    /// x or z.
    struct FortPropSpot {
        FortProp kind = FortProp::Crate;
        glm::vec3 at{0.0f};
        bool alongX = true;
    };

    /// @brief A point light of the castle: a torch, a brazier, a hearth (world metres; the colour is linear).
    struct FortLight {
        glm::vec3 at{0.0f};
        glm::vec3 color{1.0f};
        float intensity = 4.0f;
        float radius = 6.0f;
    };

    /// @brief A cauldron of pitch over murder holes (castle-siege.md "Other interactions"): it stands on the murder room's
    /// floor at `at`; tipped, it pours through the hole whose top is `hole` onto the passage's floor at `floor` (world
    /// metres). Not in FortPlanHash: it changes no voxel.
    struct FortCauldron {
        glm::vec3 at{0.0f}, hole{0.0f}, floor{0.0f};
    };

    /// @brief A walk-through opening a plan means to leave clear (a door), for the structure bench's checks. Not in
    /// FortPlanHash: it changes no voxel.
    struct FortOpening {
        glm::vec2 at{0.0f};          ///< world metres of its middle, halfway through the wall
        glm::vec2 across{1.0f, 0.0f};   ///< unit vector along its width; the way through is (across.y, -across.x)
        float half = 0.5f;           ///< half its width
        float depth = 0.5f;          ///< half its depth through the wall
        float sill = 0.0f;           ///< its floor and its head, metres
        float head = 2.25f;
        int record = -1;             ///< the record that makes it, or -1
    };

    /// @brief A floor the foundation rule set (land.md "Foundations", `[land-8]`): the building's outer faces (world metres,
    /// x and z), its floor, and the ground's lowest and highest point under them before the cut and the fill. The
    /// structure bench's footing check reads it. Not in FortPlanHash: it changes no voxel.
    struct FortFooting {
        glm::vec2 min{0.0f}, max{0.0f};
        float floor = 0.0f;
        float lo = 0.0f, hi = 0.0f;
    };

    /// @brief A portcullis the template makes ([mech-1]): its lattice in the plane from `a` to `b` (world metres, its bottom
    /// edge), `height` metres high, rising as high into its slot; the lever that runs it stands on the floor at `lever`.
    struct FortGate {
        glm::vec3 a{0.0f}, b{0.0f};
        float height = 4.0f;
        glm::vec3 lever{0.0f};
        const char* name = "";   ///< what a prompt calls it (not in FortPlanHash)
        const char* where = "";  ///< where its lever is, for the gate's prompt (not in FortPlanHash)
    };

    /// @brief An axis-aligned box of world metres that a structure bench check makes air or solid.
    struct FortBox {
        glm::vec3 min{0.0f}, max{0.0f};
    };

    /// @brief A sight line of the plan (world metres): what the line is to (a glyph's name) for the bench's report.
    struct FortSight {
        glm::vec3 from{0.0f}, to{0.0f};
        const char* name = "";
    };
    /// @brief The most solid a sight line may cross (puzzles.md "Readability" 5).
    inline constexpr float kFortSightSolid = 2.0f;

    /// @brief An attacker route (castle-siege.md "Attacker routes") as the bench walks it: its breaches made air, its
    /// build steps (spell stairs, a bridge) made solid, a walk from `from` that must reach `to`. Not in FortPlanHash.
    struct FortRoute {
        const char* name = "";
        std::vector<FortBox> open, build;
        glm::vec3 from{0.0f}, to{0.0f};
        glm::vec3 start{0.0f};             ///< where its attackers stand up (the height is the ground's there)
        std::vector<glm::vec3> via;        ///< points of a narrow way (1 m wide) to walk by
    };

    /// @brief A jamb beside a portcullis that the gate by force breaks: the attackers' way round the bars, and a point behind it.
    struct FortJamb {
        FortBox box;
        glm::vec3 behind{0.0f};
    };

    /// @brief A door leaf the template makes: hinged at `hinge`, its free end at `end` (world metres, both on the floor),
    /// standing open towards `inside`. A leaf with `barred` has its bar's lever on the floor at `bar`.
    struct FortLeaf {
        glm::vec3 hinge{0.0f}, end{0.0f};
        float height = 2.25f;
        glm::vec3 inside{0.0f};
        bool barred = false;
        glm::vec3 bar{0.0f};
        const char* name = "";   ///< what a report calls it (not in FortPlanHash)
    };

    /// @brief A spawn point of the castle event's defenders and the room that is lost with it.
    struct FortPost {
        glm::vec3 at{0.0f};
        FortBox room;
    };

    /// @brief A defence point a defender must reach from D1 within `seconds` (castle-siege.md "Defender routes").
    struct FortDefence {
        const char* name = "";
        glm::vec3 at{0.0f};
        float seconds = 0.0f;
    };

    /// @brief A room of the castle (castle-interiors.md "Data"), for the camera, the castle people and the tests. Not in
    /// FortPlanHash: it changes no voxel.
    struct FortRoom {
        const char* name = "";       ///< a short id: "hall", "market", "chapel", ...
        FortBox box;                 ///< world metres of the room's air
        glm::vec3 eye{0.0f}, look{0.0f};   ///< the camera's eye and the point it looks at (world metres)
        float floor = 0.0f;          ///< the walking height (world metres)
    };

    /// @brief A readable note (castle-interiors.md "Readable notes"): its id names `assets/lore/<id>.txt`. Not in
    /// FortPlanHash.
    struct FortReadable {
        const char* id = "";
        glm::vec3 at{0.0f};          ///< world metres
    };

    /// @brief A room's place on the hill (castle-siege.md "The castle on its hill" 10). Each room is drawn in its own design
    /// metres (castle-interiors.md); the pad sets the rectangle [lo, hi] of the design down as one rigid piece: the design
    /// point `from` stands at the plan point `to`, turned by `turn` quarters (x towards z), `lift` metres higher.
    struct FortPad {
        glm::vec2 lo{0.0f}, hi{0.0f};
        glm::vec2 from{0.0f}, to{0.0f};
        int turn = 0;
        float lift = 0.0f;
    };

    /// @brief The castle's plan: its records in stamp order and what the template needs (the gate, the keep).
    struct FortPlan {
        bool placed = false;
        std::vector<FortRecord> records;
        LandSite site;                       ///< the bake's site (map metres)
        glm::vec2 origin{0.0f};              ///< the land generator's origin (world metres of the map's corner)
        glm::vec2 keep{0.0f};                ///< world metres
        glm::vec2 gatePoint{0.0f};           ///< the gate's point on the curtain, world metres
        glm::vec2 axis{0.0f}, across{0.0f};  ///< the gate's axis (outward) and the direction across it
        glm::vec2 innerGate{0.0f};
        float keepGround = 0.0f, gateGround = 0.0f, bridgeSpan = 0.0f;
        bool culvert = false;                ///< the low route (fortress.md L1) found a place: its 3 Tunnel records
        glm::vec3 caveMouth{0.0f};           ///< the middle of the cistern's broken wall, on the floor: the flooded cave starts there
        std::vector<glm::vec3> below;        ///< places under the ground that attackers can come from (the sealed check walks from each). Not in FortPlanHash
        glm::vec2 culvertMouth{0.0f};        ///< world metres of the grate, on the curtain's outer face
        float culvertFloor = 0.0f;           ///< the crawl's floor at the grate
        glm::vec2 culvertExit{0.0f};         ///< where its way out reaches the bailey (the spiral's middle or the ramp's end)
        float culvertExitHeight = 0.0f;      ///< the floor there
        bool walkway = false;                ///< the walkway set piece (fortress.md "Collapse-to-ramp set pieces") was placed
        glm::vec2 walkwayStrut{0.0f};        ///< the middle between its 2 struts (world metres)
        float walkwayGround = 0.0f;          ///< the struts' foot
        float walkwayDeck = 0.0f;            ///< the deck's top over the struts
        /// The layout's frame (castle-siege.md "Plan (top view)"): plan metres (x down the hill, z along it, heights over
        /// the lowest terrace) to world metres. `east` and `south` are world unit vectors along the 4 axes.
        glm::vec2 east{1.0f, 0.0f}, south{0.0f, 1.0f};
        glm::vec2 frameOrigin{0.0f};         ///< world metres of the frame's (0, 0)
        float base = 0.0f;                   ///< world height of the frame's 0 (the lowest terrace)
        /// The terraces' floors over `base`, downhill to uphill (castle-siege.md "The castle on its hill").
        std::vector<float> levels;
        std::vector<FortPad> pads;           ///< the rooms' places (the last that holds a design point wins)
        glm::vec3 defenderSpawn{0.0f};       ///< D1, the hall's floor (world metres)
        glm::vec3 fallbackSpawn{0.0f};       ///< D2, the keep's upper hall
        glm::vec3 camp{0.0f};                ///< the attackers' camp at the road's foot
        glm::vec3 arrive{0.0f};              ///< the road's end before the drawbridge
        glm::vec3 guardLever{0.0f};          ///< the floor where the lever of G2's outer portcullis stands (its middle)
        std::vector<FortGate> gates;         ///< G2's outer and inner portcullis, G3's (castle-siege.md "Gates and doors")
        std::vector<FortJamb> jambs;         ///< one per gate. Not in FortPlanHash, as the leaves and the posts
        std::vector<FortLeaf> leaves;        ///< the doors: G1's and G2's double leaves, the postern, the kitchen's, the mage tower's
        /// The compass's wards: the gate yard, the second terrace and the middle ward, the upper ward, the keep, the tunnel.
        std::vector<FortBox> wardBoxes;
        std::vector<FortPost> defenders;     ///< D1-D4 of the castle event
        std::vector<glm::vec3> attackers;    ///< A1-A5, on the land round the castle
        FortBox hall, bailey;                ///< the hall's ground floor (the claim's room) and everything inside the curtain
        glm::vec3 shoredBay{0.0f};           ///< the shored bay's cellar between its 2 props (castle-siege.md "Weak spots on walls" m)
        glm::vec3 chuteSeat{0.0f};           ///< the latrine chute's seat
        glm::vec3 tunnelMouth{0.0f};         ///< the secret tunnel's floor at its tuff plug
        glm::vec3 cleftTop{0.0f};            ///< the top of the steps cut from the tunnel's mouth up to the land
        /// The siege checks (castle-siege.md "Static checks first (the structure bench)"): with `closed` made solid (the gates, doors and
        /// grates shut) no walk from the camp or from a point of `outside` reaches a point of `wards`; each route opens; each
        /// defence point is near.
        std::vector<FortBox> closed;
        /// The lower ward (the second terrace), the gate yard, the upper ward, the sanctum, the middle ward.
        std::vector<glm::vec3> wards;
        /// Points on the land round the castle on every side (x, z; the walk starts on the highest standing place of the
        /// column): the sealed check walks from each, so the land on any side, not only the road, is checked.
        std::vector<glm::vec3> outside;
        std::vector<FortRoute> routes;
        std::vector<FortDefence> defences;
        std::vector<FortLight> lights;       ///< torches, braziers and hearths
        /// The lights a blast or a spell puts out (an op within 1 m of the flame): indices into `lights`, the tunnel's torches.
        std::vector<uint32_t> fragileLights;
        std::vector<FortCauldron> cauldrons; ///< 2 in G2's murder room, 1 in G3's
        glm::vec3 bellRope{0.0f};            ///< the bell's rope under it, on the core's floor (world metres; not in FortPlanHash)
        std::vector<FortPropSpot> props;     ///< the movable props, at most 48
        std::vector<FortOpening> openings;   ///< doors the plan names (the wayside structures'; the bench adds the blocks')
        std::vector<FortFooting> footings;   ///< the floors the foundation rule set (the land structures' buildings)
        /// Floors a player must reach on foot from `walkFrom` (the structure bench's reach check: the goblin dungeon's rooms
        /// from its entrance), world metres. Not in FortPlanHash: it changes no voxel.
        std::vector<glm::vec3> walkTargets;
        glm::vec3 walkFrom{0.0f};
        /// Sight lines the structure bench checks (puzzles.md "Readability" 5): at most kFortSightSolid metres of solid
        /// from `from` to `to` (a shrine's door to each device's glyph). Not in FortPlanHash.
        std::vector<FortSight> sights;
        /// Boxes that must hold only bedrock (structures.md "The tally shrine": behind each device niche, the vault's walls and
        /// the roof). Not in FortPlanHash.
        std::vector<FortBox> cores;
        /// The texts of the Carve records, in capitals (in FortPlanHash: a changed word changes the hash).
        std::vector<std::string> texts;
        std::vector<FortRoom> rooms;
        std::vector<FortReadable> readables;
    };

    /// @brief The room named `name`, or nullptr.
    const FortRoom* FindFortRoom(const FortPlan& plan, std::string_view name);

    /// @brief Plans the castle on the map's site (none when the bake placed no site).
    FortPlan PlanFort(const LandMap& map, const LandGeneratorSettings& land);

    /// @brief A Wall record's walk height at `t` metres along it from a (level beside towers, a ramp between).
    float FortWalk(const FortRecord& wall, float t);

    /// @brief A spiral stair (fortress.md "Towers"): its middle (world x, z), the shaft's radius, its foot and its top. The
    /// sector k (kTurn's 30 degrees from the record's u axis) has its lowest step's top at foot + 0.25 ((k + phase) mod 12 + 1),
    /// and each turn rises 3 m.
    struct FortStair {
        glm::vec2 centre{0.0f};
        float radius = 0.0f;
        float foot = 0.0f, top = 0.0f;
        int phase = 0;
    };

    /// @brief The stair of a Spiral record or a Block's shaft; radius 0 for any other record.
    FortStair FortStairOf(const FortRecord& record);

    /// @brief The plan point of a design point on `pad` (x and z; the height takes the pad's lift).
    glm::vec2 FortPadPoint(const FortPad& pad, glm::vec2 design);

    /// @brief World metres of a point of the plan (x down the hill, the height over the lowest terrace, z along the hill).
    glm::vec3 FortPlanPoint(const FortPlan& plan, glm::vec3 point);

    /// @brief World metres of a room's design point (castle-interiors.md), by the last pad that holds it; a point that no
    /// pad holds is a plan point.
    glm::vec3 FortFramePoint(const FortPlan& plan, glm::vec3 design);

    /// @brief The ground after the plan's terrain records (Crag, Road) at world (x, z), over the land's `natural` ground there.
    float FortGroundAt(const FortPlan& plan, float x, float z, float natural);

    /// @brief One terrain record's surface over a chunk's 32 x 32 columns: `ground` (voxels, x fastest, the columns from voxel
    /// (x0, z0)) becomes the ground after the record. Other records leave it as it is. StampFort chains it record by record.
    void ShapeFortGround(const FortRecord& record, float voxelSize, int x0, int z0, float* ground);

    /// @brief A hash of the plan's records (every field's bits, in order).
    uint64_t FortPlanHash(const FortPlan& plan);
    /// @brief FortPlanHash with another stamp revision than kFortStampRevision (the tests show that a bump changes it).
    uint64_t FortPlanHashAt(const FortPlan& plan, uint32_t stampRevision);

    /// @brief The lowest and highest voxel rows the plan writes in voxel columns [x0, x1) x [z0, z1); false if none. With
    /// `ground` (one chunk's 32 x 32 columns from (x0, z0), voxels, x fastest: the land's ground there) the terrain records
    /// count only the rows they cut or fill there, not their whole bounds.
    bool FortRows(const FortPlan& plan, int x0, int z0, int x1, int z1, int& lo, int& hi, const float* ground = nullptr, float voxelSize = 0.0f);

    /// @brief Writes the plan's voxels into one chunk. `ground` holds the 32 x 32 columns' ground in voxels (x fastest),
    /// the same heights the land generator filled the chunk with. Each record stands on the ground the terrain records
    /// before it made (ShapeFortGround).
    void StampFort(const FortPlan& plan, const WorldMaterials& materials, float voxelSize, const glm::ivec3& coord, const float* ground,
                   Chunk& chunk);

}
