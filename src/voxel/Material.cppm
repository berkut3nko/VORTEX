module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

export module vortex.voxel:material;

export namespace vortex::voxel {

    /// @brief Bit flags describing how a material behaves.
    enum MaterialFlags : uint32_t {
        MaterialFlag_None           = 0,
        MaterialFlag_Indestructible = 1u << 0,   ///< Ignores carving / explosions (bedrock).
        MaterialFlag_Flammable      = 1u << 1,
        MaterialFlag_Liquid         = 1u << 2,   ///< Not a collider; shaded as an animated, reflecting surface.
        MaterialFlag_Foliage        = 1u << 3,   ///< Soft: no debris bodies, only particles.
        /// Made by a spell (knit iron): the absorb rule, the caps and the piece rule read it; the editor hides it.
        MaterialFlag_Conjured       = 1u << 4,
        /// Ice: a player standing on it keeps momentum (sim::StepPlayer's slick rule).
        MaterialFlag_Slick          = 1u << 5,
        /// Hot (slag, hot metal): the server's hazard scan burns a player whose capsule touches it.
        MaterialFlag_Hot            = 1u << 6,
        /// A film (pitch): not a collider, not in the cell graph and weightless, open for the spell operators and
        /// passed by the server's spell rays; drawn as a voxel.
        MaterialFlag_Film           = 1u << 7,
        /// Burning (fire stages of timber, foliage and pitch): presentation only (flicker, flame bursts); no rule reads it.
        MaterialFlag_Burning        = 1u << 8,
    };
    /// @brief Ids with any of these flags take no part in the structure: the island search and the load check ignore them.
    inline constexpr uint32_t kNonStructuralFlags = MaterialFlag_Liquid | MaterialFlag_Film;
    /// @brief Ids with any of these flags are no collider: terrain colliders leave them out (a player walks through them).
    inline constexpr uint32_t kNonColliderFlags = MaterialFlag_Liquid | MaterialFlag_Foliage | MaterialFlag_Film;

    /**
     * @brief Everything the engine knows about one voxel material.
     * @details Rendering and gameplay properties live side by side on the CPU; the GPU only
     * receives the compact GpuMaterial below.
     */
    struct Material {
        // --- rendering ---
        glm::vec3 color{1.0f};        ///< Linear RGB albedo.
        float emissive = 0.0f;        ///< Emitted radiance = color * emissive.
        float roughness = 0.9f;
        float metallic = 0.0f;
        float variation = 0.08f;      ///< Per-voxel brightness jitter (0 = flat colour).
        /// Share of the ground colour map the world's voxels of this material take (docs/design/land-detail.md): 0 none,
        /// (0, 1] anywhere, (1, 2] the share above 1 and only near the natural surface. Presentation: not in MaterialTableHash.
        float landTint = 0.0f;

        // --- physics / gameplay ---
        float density = 1000.0f;      ///< kg / m^3.
        float friction = 0.6f;
        float restitution = 0.05f;
        float hardness = 1.0f;        ///< Resistance to carving; damage must exceed it.
        uint32_t flags = MaterialFlag_None;
        /// Bond strengths for the load check (docs/design/shred.md Part 4b), kg/m^2, integers (no
        /// float to round on a server): compression (resting on what is below), shear (held
        /// sideways), tension (hanging from what is above). The default is stone's.
        uint32_t strength[3] = {100000, 40000, 15000};
    };

    /// @brief Values of `GpuMaterial::params.w`: how the composite pass shades the surface.
    /// Mirrored by `VX_MATERIAL_SOLID` / `VX_MATERIAL_LIQUID` / `VX_MATERIAL_BURNING` in shaders/include/common.glsl.
    /// A negative kind is solid ground that takes the ground colour map: -Material::landTint.
    constexpr float kGpuMaterialSolid = 0.0f;
    constexpr float kGpuMaterialLiquid = 1.0f;    ///< Set for materials with MaterialFlag_Liquid.
    constexpr float kGpuMaterialBurning = 2.0f;   ///< Set for solid materials with MaterialFlag_Burning: the emissive flickers.

    /// @brief GPU material record (std430, 32 bytes). Mirrors `VxMaterial` in the shaders.
    struct GpuMaterial {
        glm::vec4 colorEmissive{0.0f};   ///< rgb = albedo, a = emissive strength.
        glm::vec4 params{0.0f};          ///< x = roughness, y = metallic, z = variation, w = surface kind (kGpuMaterial*).
    };
    static_assert(sizeof(GpuMaterial) == 32);

    using PaletteId = uint32_t;
    constexpr uint32_t kPaletteSize = 256;
    constexpr PaletteId kWorldPalette = 0;

    /**
     * @brief All material palettes of the game.
     * @details A voxel stores one byte: an index into the palette of the volume it belongs to
     * (0 is always "empty"). Palette 0 is the world palette used by terrain; imported models
     * usually bring their own palette (a MagicaVoxel file has 255 colours each), so the engine
     * supports any number of palettes instead of one global 255-material limit.
     *
     * On the GPU the palettes form one array: material index = palette * 256 + voxel id.
     */
    class MaterialLibrary {
    public:
        MaterialLibrary();

        /// @brief Adds an empty palette and returns its id.
        PaletteId CreatePalette(std::string_view name = {});
        uint32_t PaletteCount() const { return static_cast<uint32_t>(m_PaletteNames.size()); }
        std::string_view PaletteName(PaletteId palette) const;

        /// @brief Sets entry `index` (1..255) of a palette.
        void Set(PaletteId palette, uint8_t index, const Material& material, std::string_view name = {});
        /// @brief Adds a material to the first free entry. Returns 0 when the palette is full.
        uint8_t Add(PaletteId palette, const Material& material, std::string_view name = {});
        /// @brief Finds a material by name. Returns 0 if not found.
        uint8_t Find(PaletteId palette, std::string_view name) const;

        const Material& Get(PaletteId palette, uint8_t index) const;
        std::string_view Name(PaletteId palette, uint8_t index) const;

        static constexpr uint32_t GlobalIndex(PaletteId palette, uint8_t index) { return palette * kPaletteSize + index; }

        /// @brief Packed materials for the GPU, `PaletteCount() * 256` entries.
        std::span<const GpuMaterial> GpuData() const { return m_Gpu; }
        /// @brief Changes whenever GpuData() changes, so the renderer knows when to re-upload.
        uint64_t Revision() const { return m_Revision; }

    private:
        std::vector<Material> m_Materials;       // PaletteCount * 256
        std::vector<std::string> m_Names;        // PaletteCount * 256
        std::vector<uint8_t> m_Used;             // PaletteCount * 256
        std::vector<GpuMaterial> m_Gpu;          // PaletteCount * 256
        std::vector<std::string> m_PaletteNames;
        uint64_t m_Revision = 1;
    };

    /// @brief Voxel ids of the built-in world palette (see RegisterDefaultWorldMaterials).
    struct WorldMaterials {
        uint8_t grass = 0, grassDry = 0, dirt = 0, stone = 0, stoneDark = 0, sand = 0, snow = 0, water = 0;
        uint8_t wood = 0, leaves = 0, leavesAutumn = 0, planks = 0, brick = 0, iron = 0, gold = 0;
        uint8_t crystal = 0, lava = 0, torch = 0, glass = 0, bedrock = 0;
        /// Nature (land.md "Nature"): ground cover (moss, litter, mud, gravel), deadwood, and foliage (needles, reed,
        /// fern, flowers, mushroom). Appended after the ids above, so those keep their values; not in a session's
        /// Welcome (the material table is part of the build hash).
        uint8_t moss = 0, litter = 0, mud = 0, gravel = 0, deadwood = 0;
        uint8_t needles = 0, reed = 0, fern = 0, flowerYellow = 0, flowerViolet = 0, mushroom = 0;
        uint8_t barkPale = 0;   ///< a birch-like trunk
        // Castle masonry (fortress.md "Material and structural integrity matrix"): Tier 1 granite, Tier 2 ashlar over a
        // rubble core.
        uint8_t granite = 0, graniteQuoin = 0, ashlar = 0, rubbleCore = 0;
        uint8_t oakIron = 0;    ///< iron-bound oak: bulkheads and gate leaves, holds against the basic blast
        uint8_t slate = 0, roofTile = 0, thatch = 0;   ///< roof covers (Tier 3), at an effective density
        uint8_t wattleDaub = 0;   ///< plastered wattle infill of timber frames (Tier 3)
        uint8_t soot = 0, graniteDamp = 0;   ///< weathering: ashlar blackened by smoke, granite stained by damp (their stone's strength)
        uint8_t knitIron = 0;   ///< conjured matter (magic.md "Conjured matter"): Barricade Wave's walls
        /// Frost (magic.md "New world-palette ids"): ice and floe (conjured and slick; floe is an anchor, as water
        /// is), and the rimed ids: their base at half the hardness with the same bonds, until a Thaw turns them back.
        uint8_t ice = 0, floe = 0, knitIronRimed = 0;
        uint8_t stoneRimed = 0, stoneDarkRimed = 0, brickRimed = 0, ironRimed = 0;
        /// Molten Pour's slag: conjured and hot, as hard as knit; it sets into knit after a second (magic.md).
        uint8_t slag = 0;
        /// Thermal (magic.md "New world-palette ids"): hot knit and hot iron at half their hardness (a blast carves them)
        /// until a Cool, and pitch, a burning film that a Freeze turns into ice: the burn stages pitch_b1..b4 of spread.md's
        /// fire class (K 0, B 4), consecutive ids from `pitch` (b1, what the Pitch map lays) to `pitchLast` (b4).
        uint8_t knitIronHot = 0, ironHot = 0, pitch = 0, pitchLast = 0;
        /// Fire (spread.md "New world-palette ids"): the first id of each run of consecutive stages (planks k1..k6 and
        /// b1..b6, wood k1..k8 and b1..b8, foliage k1..k3 and b1..b2), then the residues: charred wood and burnt ground cover.
        uint8_t planksK1 = 0, planksB1 = 0, woodK1 = 0, woodB1 = 0, foliageK1 = 0, foliageB1 = 0, charredWood = 0, scorched = 0;
        /// Hollowkeep's rock (castle-siege.md "Materials"): basalt for the crags and the scarps (as hard as granite), tuff for
        /// the mine band and the tunnel's plug (soft, and weak under load).
        uint8_t basalt = 0, tuff = 0;
        /// Hollowkeep's coursed masonry (fortress.md "Material and structural integrity matrix"): ashlar blocks of a darker and a
        /// warmer tone, as strong as ashlar, so a face is not one flat colour.
        uint8_t ashlarDark = 0, ashlarWarm = 0;
        /// Blood: the red of a wounded goblin's figure (characters.md "Goblins"). No terrain holds it.
        uint8_t blood = 0;
        /// Cloth (castle-interiors.md "Materials (appended ids)"): banners, awnings, curtains and book spines. Foliage
        /// flags (no collider, weightless, in the foliage fire class). Set at ids kClothFirstId.. so that an id appended
        /// before them on another branch keeps its value.
        uint8_t clothCrimson = 0, clothOchre = 0, clothIndigo = 0;
        /// [spread-S2] The thatch fire class (spread.md "Materials of S2"): kindle stages thatch_k1..k2 and burn stages
        /// thatch_b1..b3, appended after the cloth ids.
        uint8_t thatchK1 = 0, thatchB1 = 0;
        /// [pz-1] Puzzle glyphs (puzzles.md "Readability"): per element (Metal, Thermal, Pressure, Frost: sim::Element's
        /// order) a dark id (waiting) and a lit id (emissive). Only puzzle devices' models hold them. Set at ids
        /// kGlyphFirstId.. (dark 0-3, then lit 0-3), so an id appended before them on another branch keeps its value.
        std::array<uint8_t, 4> glyphDark{}, glyphLit{};
        /// Ice Peaks' spikes (magic.md spell 14): conjured ice with foliage flags (no collider, weightless), so players and
        /// foes walk through them as through leaves. Appended after the glyphs; no land map holds it.
        uint8_t frostSpike = 0;
        /// Old ice ([pz-4]): authored ice that never melts by itself. As hard as granite, so no blast and no bore takes it;
        /// only Heat does. Not conjured, and no cold for a sensor. At the fixed id kIceOldId.
        uint8_t iceOld = 0;
    };

    /// @brief The world palette id of the first cloth material (crimson, then ochre and indigo).
    inline constexpr uint8_t kClothFirstId = 99;
    /// @brief [pz-1] The world palette id of the first glyph material (the four dark glyphs, then the four lit ones).
    inline constexpr uint8_t kGlyphFirstId = 120;
    /// @brief Old ice's id, after the glyphs'.
    inline constexpr uint8_t kIceOldId = 128;

    /// @brief Fills the world palette with a starter set of natural and building materials.
    WorldMaterials RegisterDefaultWorldMaterials(MaterialLibrary& library);
}
