module;

#include <glm/glm.hpp>

#include <climits>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

export module vortex.voxel:map;

import vortex.core;
import :material;
import :chunk;
import :generator;
import :world;
import :land;
import :landstructures;

// The map image, its bake from the world, the explored mask, landmarks and hot zones (docs/design/map.md). Local
// display only: nothing here decides a voxel, a hit, a move or a byte on the wire.
export namespace vortex::voxel {

    inline constexpr uint32_t kMapHeaderWords = 64;
    inline constexpr uint32_t kMapPaletteWords = 256;
    inline constexpr uint32_t kMapTexelWord = kMapHeaderWords + 2 * kMapPaletteWords;   ///< 576: u_Map's first texel
    inline constexpr uint32_t kMapPageWords = 1024;                                    ///< 4 KiB upload pages
    inline constexpr int kMapMaxSide = 1024;                                           ///< texels (metres) per side
    inline constexpr int kMapCellMetres = 4;                                           ///< an explored cell
    inline constexpr int kMapRevealCells = 16;                                         ///< the reveal disc's radius (64 m)
    inline constexpr uint32_t kMapMaxHotZones = 8;
    inline constexpr int kBakeColumnsPerFrame = 24;
    inline constexpr double kBakeFrameMs = 1.0;                                        ///< no new column after this much bake time in a frame
    inline constexpr uint32_t kMapKnown = 1u << 24;
    inline constexpr uint32_t kMapExplored = 1u << 25;
    inline constexpr float kSurveyVoxel = 0.5f;                                        ///< the survey's voxels (metres; 1 / a whole number)
    inline constexpr double kSurveyTreeReach = 14.0;                                   ///< metres from a structure that a misplaced tree can cover
    inline constexpr int kMapContourDm = 40;                                           ///< a contour line every 4 m

    /// @brief The map covers world x in [origin.x, origin.x + size.x) metres and z likewise, one texel per metre.
    /// Origin and size are multiples of kMapCellMetres.
    struct MapExtent {
        glm::ivec2 originMetres{0};
        glm::ivec2 sizeMetres{0};
        float heightBaseMetres = -48.0f;   ///< height 0 of a texel's heightDm
        /// @brief Sizes in 4..kMapMaxSide, sizes and origin multiples of 4.
        bool Valid() const;
        friend bool operator==(const MapExtent&, const MapExtent&) = default;
    };
    /// @brief A square of `sideMetres` centred on `centre`: the origin floored to 4 m, the side rounded up to 4 m.
    MapExtent MapExtentAround(glm::dvec2 centre, int sideMetres, float heightBaseMetres);
    /// @brief The box [min, max) grown by `marginMetres` on each side, min floored and max ceiled to 4 m.
    MapExtent MapExtentOfBounds(glm::vec2 min, glm::vec2 max, int marginMetres, float heightBaseMetres);

    /// @brief The parchment look's ink class of a material (docs/design/map.md "Colour tables").
    enum class MapClass : uint8_t { Built = 0, Water = 1, Lava = 2, Rock = 3, Soil = 4, Green = 5, Snow = 6 };
    MapClass MapClassOf(const MaterialLibrary& library, const WorldMaterials& ids, uint8_t id);
    /// @brief The minimap colour of a material: display RGBA8 (red in the low byte), alpha 255.
    uint32_t MinimapColour(const Material& material);
    /// @brief The parchment ink of a class: display RGBA8, alpha = the mix weight (89 = 35 %, 153 = 60 %).
    uint32_t ParchmentInk(MapClass cls);

    enum class MapLandmarkKind : uint8_t { Castle = 1, Village = 2, Dungeon = 3, Tower = 4, Site = 5, Spawn = 6, Shrine = 7 };
    struct MapLandmark {
        MapLandmarkKind kind = MapLandmarkKind::Site;
        glm::ivec2 metres{0};   ///< world x, z
        std::string name;       ///< ASCII upper case, at most 16 characters
        friend bool operator==(const MapLandmark&, const MapLandmark&) = default;
    };

    /**
     * @brief The world map's points of interest inside `extent` as landmarks (docs/design/map.md "Landmarks"): the
     * castle site (HOLLOWKEEP), villages (VILLAGE), the cave of the goblin dungeon (GOBLIN CAVE), the landing
     * (LANDING) and the summit (SUMMIT TOWER); crossings are left out. In the order of LandMap::points; then, with
     * `structures` (the same map's PlanLandStructures), in plan order, each tally shrine (SHRINE, structures.md
     * "Placement") and the mine's maze: its entrance (MAZE) and its exit (MAZE EXIT, goblin-mines.md "The maze").
     */
    std::vector<MapLandmark> LandLandmarks(const LandMap& map, const LandGeneratorSettings& settings, const MapExtent& extent,
                                           const LandStructures* structures = nullptr);

    /**
     * @brief The explored cells of the starter location (docs/design/map.md "The starter location is open"): the starter
     * region, every road and trail of the starter bake and every landmark (LandLandmarks), each with the reveal disc
     * (kMapRevealCells) round it. Only cells of `extent`, in z, then x order. Empty without a starter region.
     */
    std::vector<glm::ivec2> StarterCells(const LandMap& map, const LandGeneratorSettings& settings, const MapExtent& extent,
                                         const LandStructures* structures = nullptr);

    /// @brief An area where an event starts soon: drawn as a pulsing ring by the map shader.
    struct MapHotZone {
        glm::ivec2 metres{0};           ///< world x, z of the centre
        uint16_t radiusMetres = 0;
        uint16_t startsInSeconds = 0;
        uint8_t kind = 0;
        friend bool operator==(const MapHotZone&, const MapHotZone&) = default;
    };

    /// @brief One texel: bits 0-15 heightDm, 16-23 the top voxel's id, 24 Known, 25 Explored.
    struct MapTexel {
        uint16_t heightDm = 0;
        uint8_t id = 0;
        bool known = false;
        bool explored = false;
    };
    uint32_t PackMapTexel(const MapTexel& t);
    MapTexel UnpackMapTexel(uint32_t word);

    /// @brief The words u_Map holds (docs/design/map.md "The HUD contract change"), with a revision per 4 KiB page.
    class MapImage {
    public:
        /// @brief All texels and zones 0, palettes kept. False (and `why`) for an invalid extent: the image is empty.
        bool Reset(const MapExtent& extent, std::string* why = nullptr);
        const MapExtent& Extent() const { return m_Extent; }
        int Width() const { return m_Extent.sizeMetres.x; }
        int Height() const { return m_Extent.sizeMetres.y; }
        std::span<const uint32_t> Words() const { return m_Words; }
        std::span<const uint64_t> PageRevisions() const { return m_Pages; }
        /// @brief Changes with every write (the renderer re-reads the pages whose revision changed).
        uint64_t Revision() const { return m_Revision; }
        uint32_t Texel(int tx, int tz) const;                     ///< 0 outside
        void SetTexel(int tx, int tz, uint32_t word);             ///< ignored outside; bumps the page only on a change
        bool TexelOf(glm::dvec2 metres, glm::ivec2& texel) const; ///< floor; false outside
        void SetPalettes(std::span<const uint32_t, 256> minimap, std::span<const uint32_t, 256> inks);
        /// @brief The first kMapMaxHotZones zones into header words 6 and 8-39.
        void SetHotZones(std::span<const MapHotZone> zones);
        std::span<const MapHotZone> HotZones() const { return m_Zones; }

    private:
        void Touch(uint32_t word);
        MapExtent m_Extent;
        std::vector<uint32_t> m_Words;
        std::vector<uint64_t> m_Pages;
        std::vector<MapHotZone> m_Zones;
        uint64_t m_Revision = 0;
    };

    /// @brief One bit per 4 x 4 m cell of the extent (docs/design/map.md "Explored mask").
    class ExploredMask {
    public:
        void Reset(const MapExtent& extent);
        int CellsX() const { return m_CellsX; }
        int CellsZ() const { return m_CellsZ; }
        bool Test(int cx, int cz) const;                ///< false outside
        bool Set(int cx, int cz);                       ///< true when it was clear
        /// @brief Sets the disc of kMapRevealCells cells round the feet's cell when the feet entered a new cell;
        /// appends the newly set cells (z, then x order of the scan). Returns how many were set.
        uint32_t Reveal(glm::dvec2 feetMetres, std::vector<glm::ivec2>* newlySet = nullptr);
        uint32_t RevealAll(std::vector<glm::ivec2>* newlySet = nullptr);
        uint32_t Count() const;
        /// @brief 'VXEX', u16 version 1, u16 cells x, u16 cells z, i32 origin x, i32 origin z, then the bit bytes as
        /// runs (u8 count 1..255, u8 value). Little-endian.
        std::vector<uint8_t> Encode() const;
        /// @brief False and the mask unchanged on a wrong magic, version, size, origin, run or trailing byte.
        bool Decode(std::span<const uint8_t> bytes);

    private:
        MapExtent m_Extent;
        int m_CellsX = 0, m_CellsZ = 0;
        std::vector<uint8_t> m_Bits;                    ///< bit (cx + cz * cellsX), LSB first
        glm::ivec2 m_LastCell{INT32_MIN};
    };

    struct MapBakeStats {
        uint64_t columnsBaked = 0;
        uint64_t incomplete = 0;          ///< bakes stopped at an Unloaded / Loading chunk
        uint32_t maxColumnsInFrame = 0;
        double maxFrameMs = 0.0;          ///< Update's own time, the largest of the run
        double totalMs = 0.0;             ///< Update's time, summed over the run
        uint64_t updates = 0;
        double maxScanMs = 0.0;           ///< the dirty scan's time, the largest of the run
        uint32_t KnownTexels(const MapImage& image) const;
    };

    /// @brief What one MapBaker::OpenStarterArea did.
    struct MapSurveyStats {
        uint32_t starterCells = 0;        ///< StarterCells inside the extent
        uint32_t texels = 0;              ///< explored texels that the survey filled
        uint32_t builtColumns = 0;        ///< chunk columns made at the world's voxel size: Hollowkeep, the structures and trees near them
        uint32_t unknown = 0;             ///< texels of the starter cells that are still not known or not explored
        double ms = 0.0;
    };

    /// @brief Keeps a MapImage current from a World: a chunk column is baked again when its ColumnRevision changed.
    class MapBaker {
    public:
        MapBaker();
        bool Start(const MapExtent& extent, const MaterialLibrary& library, const WorldMaterials& ids, std::string* why = nullptr);
        bool Running() const { return m_Running; }
        /// @brief The dirty scan and at most kBakeColumnsPerFrame bakes, nearest the focus first; no new bake after kBakeFrameMs.
        void Update(const World& world, glm::dvec2 focusMetres);
        /// @brief Bakes chunk column (cx, cz). False: no texel of the extent in it, not in the window, or incomplete.
        bool BakeColumn(const World& world, int cx, int cz);
        uint32_t Reveal(glm::dvec2 feetMetres);   ///< ExploredMask::Reveal and the texels' Explored bits
        uint32_t RevealAll();
        /**
         * @brief Opens the starter location: marks StarterCells explored, then surveys every explored texel the bake does
         * not know yet from the land generator. Call it once, after ExploredMask::Decode and before the first frame.
         * @param generator the world's own generator of `map` (with `land` its settings).
         * @param jobs runs the survey; the call returns when it is done.
         */
        MapSurveyStats OpenStarterArea(const std::shared_ptr<const LandMap>& map, const LandGeneratorSettings& land,
                                       const LandStructures& structures, const IWorldGenerator& generator, JobSystem& jobs);
        /// @brief Copies the mask's bits into the texels (after ExploredMask::Decode).
        void ApplyExplored();
        void SetLandmarks(std::vector<MapLandmark> landmarks) { m_Landmarks = std::move(landmarks); }
        std::span<const MapLandmark> Landmarks() const { return m_Landmarks; }
        MapImage& Image() { return m_Image; }
        const MapImage& Image() const { return m_Image; }
        ExploredMask& Explored() { return m_Explored; }
        const ExploredMask& Explored() const { return m_Explored; }
        const MapBakeStats& Stats() const { return m_Stats; }

    private:
        void BuildPalettes();
        void MarkExplored(std::span<const glm::ivec2> cells);
        void Survey(const std::shared_ptr<const LandMap>& map, const LandGeneratorSettings& land, const LandStructures& structures,
                    const IWorldGenerator& generator, JobSystem& jobs, MapSurveyStats& stats);
        bool m_Running = false;
        MapImage m_Image;
        ExploredMask m_Explored;
        const MaterialLibrary* m_Library = nullptr;
        WorldMaterials m_Ids;
        uint64_t m_PaletteRevision = 0;
        float m_VoxelSize = 0.0f;                  ///< of the World m_Baked was sized for
        glm::ivec2 m_ChunkMin{0}, m_ChunkCount{0}; ///< the chunk columns that hold a texel of the extent
        std::vector<uint64_t> m_Baked;             ///< per chunk column: the ColumnRevision baked (or found incomplete)
        std::vector<MapLandmark> m_Landmarks;
        MapBakeStats m_Stats;
        Chunk m_Scratch;                           ///< ReadChunk target for Packed chunks
        struct Dirty {
            int d2, cz, cx;
            uint64_t revision;
        };
        std::vector<Dirty> m_Dirty;
        std::vector<glm::ivec2> m_NewCells;
    };
}
