module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

module vortex.voxel;

import vortex.core;

namespace vortex::voxel {

    namespace {
        GpuMaterial Pack(const Material& m) {
            GpuMaterial g;
            g.colorEmissive = glm::vec4(m.color, m.emissive);
            const float kind = (m.flags & MaterialFlag_Liquid) != 0    ? kGpuMaterialLiquid
                               : (m.flags & MaterialFlag_Burning) != 0 ? kGpuMaterialBurning
                                                                       : kGpuMaterialSolid - std::clamp(m.landTint, 0.0f, 2.0f);
            g.params = glm::vec4(m.roughness, m.metallic, m.variation, kind);
            return g;
        }

        /// sRGB (0..255) to linear RGB, so materials can be authored with familiar colour values.
        glm::vec3 Srgb(int r, int g, int b) {
            auto toLinear = [](int c) {
                const float v = static_cast<float>(c) / 255.0f;
                return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
            };
            return {toLinear(r), toLinear(g), toLinear(b)};
        }
    }

    MaterialLibrary::MaterialLibrary() { CreatePalette("world"); }

    PaletteId MaterialLibrary::CreatePalette(std::string_view name) {
        const PaletteId id = static_cast<PaletteId>(m_PaletteNames.size());
        m_PaletteNames.emplace_back(name);
        const size_t newSize = (static_cast<size_t>(id) + 1) * kPaletteSize;
        m_Materials.resize(newSize);
        m_Names.resize(newSize);
        m_Used.resize(newSize, 0);
        m_Gpu.resize(newSize);

        // Entry 0 is "empty" in every palette.
        const size_t base = static_cast<size_t>(id) * kPaletteSize;
        Material air;
        air.color = glm::vec3(0.0f);
        air.density = 0.0f;
        air.hardness = 0.0f;
        m_Materials[base] = air;
        m_Names[base] = "air";
        m_Used[base] = 1;
        m_Gpu[base] = Pack(air);
        // Unused entries render as a loud magenta so a bad voxel id is obvious.
        for (size_t i = 1; i < kPaletteSize; ++i) {
            m_Materials[base + i].color = glm::vec3(1.0f, 0.0f, 1.0f);
            m_Gpu[base + i] = Pack(m_Materials[base + i]);
        }
        ++m_Revision;
        return id;
    }

    std::string_view MaterialLibrary::PaletteName(PaletteId palette) const {
        return palette < m_PaletteNames.size() ? std::string_view(m_PaletteNames[palette]) : std::string_view{};
    }

    void MaterialLibrary::Set(PaletteId palette, uint8_t index, const Material& material, std::string_view name) {
        if (palette >= PaletteCount() || index == 0) {
            Log::Error("MaterialLibrary::Set: invalid palette {} / index {}", palette, static_cast<int>(index));
            return;
        }
        const size_t i = static_cast<size_t>(palette) * kPaletteSize + index;
        m_Materials[i] = material;
        m_Names[i] = std::string(name);
        m_Used[i] = 1;
        m_Gpu[i] = Pack(material);
        ++m_Revision;
    }

    uint8_t MaterialLibrary::Add(PaletteId palette, const Material& material, std::string_view name) {
        if (palette >= PaletteCount()) {
            Log::Error("MaterialLibrary::Add: invalid palette {}", palette);
            return 0;
        }
        const size_t base = static_cast<size_t>(palette) * kPaletteSize;
        for (uint32_t i = 1; i < kPaletteSize; ++i) {
            if (!m_Used[base + i]) {
                Set(palette, static_cast<uint8_t>(i), material, name);
                return static_cast<uint8_t>(i);
            }
        }
        Log::Error("MaterialLibrary::Add: palette '{}' is full (255 materials)", PaletteName(palette));
        return 0;
    }

    uint8_t MaterialLibrary::Find(PaletteId palette, std::string_view name) const {
        if (palette >= PaletteCount()) return 0;
        const size_t base = static_cast<size_t>(palette) * kPaletteSize;
        for (uint32_t i = 1; i < kPaletteSize; ++i) {
            if (m_Used[base + i] && m_Names[base + i] == name) return static_cast<uint8_t>(i);
        }
        return 0;
    }

    const Material& MaterialLibrary::Get(PaletteId palette, uint8_t index) const {
        static const Material fallback{};
        if (palette >= PaletteCount()) return fallback;
        return m_Materials[static_cast<size_t>(palette) * kPaletteSize + index];
    }

    std::string_view MaterialLibrary::Name(PaletteId palette, uint8_t index) const {
        if (palette >= PaletteCount()) return {};
        return m_Names[static_cast<size_t>(palette) * kPaletteSize + index];
    }

    WorldMaterials RegisterDefaultWorldMaterials(MaterialLibrary& lib) {
        WorldMaterials ids;
        auto add = [&lib](std::string_view name, glm::vec3 color, float roughness, float density, float hardness,
                          float variation = 0.08f, uint32_t flags = 0, float emissive = 0.0f, float metallic = 0.0f) {
            Material m;
            m.color = color;
            m.roughness = roughness;
            m.density = density;
            m.hardness = hardness;
            m.variation = variation;
            m.flags = flags;
            m.emissive = emissive;
            m.metallic = metallic;
            return lib.Add(kWorldPalette, m, name);
        };

        //                          name            colour                 rough  density  hard   var
        ids.grass        = add("grass",        Srgb(96, 148, 62),     0.95f, 1300.0f,  0.6f, 0.14f, MaterialFlag_Flammable);
        ids.grassDry     = add("grass_dry",    Srgb(150, 152, 74),    0.95f, 1300.0f,  0.6f, 0.14f, MaterialFlag_Flammable);
        ids.dirt         = add("dirt",         Srgb(112, 82, 56),     0.95f, 1500.0f,  0.8f, 0.12f);
        ids.stone        = add("stone",        Srgb(128, 128, 126),   0.85f, 2600.0f,  3.0f, 0.10f);
        ids.stoneDark    = add("stone_dark",   Srgb(84, 86, 92),      0.85f, 2800.0f,  4.0f, 0.10f);
        ids.sand         = add("sand",         Srgb(214, 196, 148),   0.90f, 1600.0f,  0.4f, 0.07f);
        ids.snow         = add("snow",         Srgb(236, 240, 246),   0.80f,  400.0f,  0.2f, 0.03f);
        ids.water        = add("water",        Srgb(44, 104, 160),    0.08f, 1000.0f,  0.0f, 0.02f, MaterialFlag_Liquid | MaterialFlag_Indestructible);
        ids.wood         = add("wood",         Srgb(104, 74, 46),     0.85f,  700.0f,  1.5f, 0.12f, MaterialFlag_Flammable);
        ids.leaves       = add("leaves",       Srgb(58, 120, 48),     0.90f,  200.0f,  0.2f, 0.20f, MaterialFlag_Flammable | MaterialFlag_Foliage);
        ids.leavesAutumn = add("leaves_autumn", Srgb(196, 112, 40),   0.90f,  200.0f,  0.2f, 0.20f, MaterialFlag_Flammable | MaterialFlag_Foliage);
        ids.planks       = add("planks",       Srgb(170, 130, 84),    0.80f,  600.0f,  1.2f, 0.08f, MaterialFlag_Flammable);
        ids.brick        = add("brick",        Srgb(158, 78, 62),     0.85f, 1900.0f,  2.5f, 0.12f);
        ids.iron         = add("iron",         Srgb(150, 152, 158),   0.35f, 7800.0f,  8.0f, 0.04f, 0, 0.0f, 1.0f);
        ids.gold         = add("gold",         Srgb(255, 200, 70),    0.25f, 19300.0f, 2.5f, 0.03f, 0, 0.0f, 1.0f);
        ids.crystal      = add("crystal",      Srgb(120, 210, 255),   0.15f, 2600.0f,  3.0f, 0.05f, 0, 4.0f);
        ids.lava         = add("lava",         Srgb(255, 110, 30),    0.60f, 3000.0f,  0.0f, 0.25f, MaterialFlag_Liquid | MaterialFlag_Indestructible, 6.0f);
        ids.torch        = add("torch",        Srgb(255, 190, 110),   0.60f,  500.0f,  0.3f, 0.10f, 0, 12.0f);
        ids.glass        = add("glass",        Srgb(200, 230, 235),   0.05f, 2500.0f,  0.5f, 0.01f);
        ids.bedrock      = add("bedrock",      Srgb(40, 40, 44),      0.90f, 3000.0f, 1.0e9f, 0.10f, MaterialFlag_Indestructible);
        // Nature (land.md "Nature"). Foliage has no collision (TerrainColliders skip it): a player walks through it.
        constexpr uint32_t kSoft = MaterialFlag_Flammable | MaterialFlag_Foliage;
        ids.moss         = add("moss",         Srgb(70, 108, 46),     0.95f, 1200.0f,  0.6f, 0.18f, MaterialFlag_Flammable);
        ids.litter       = add("litter",       Srgb(86, 64, 42),      0.95f, 1300.0f,  0.6f, 0.20f, MaterialFlag_Flammable);
        ids.mud          = add("mud",          Srgb(74, 60, 46),      0.55f, 1700.0f,  0.5f, 0.10f);
        ids.gravel       = add("gravel",       Srgb(140, 136, 128),   0.90f, 1800.0f,  1.0f, 0.28f);
        ids.deadwood     = add("deadwood",     Srgb(122, 108, 90),    0.90f,  550.0f,  1.0f, 0.14f, MaterialFlag_Flammable);
        ids.needles      = add("needles",      Srgb(36, 80, 50),      0.90f,  200.0f,  0.2f, 0.16f, kSoft);
        ids.reed         = add("reed",         Srgb(150, 158, 82),    0.90f,  150.0f,  0.1f, 0.18f, kSoft);
        ids.fern         = add("fern",         Srgb(66, 128, 56),     0.90f,  150.0f,  0.1f, 0.18f, kSoft);
        ids.flowerYellow = add("flower_yellow", Srgb(232, 196, 58),   0.90f,  100.0f,  0.1f, 0.12f, kSoft);
        ids.flowerViolet = add("flower_violet", Srgb(150, 92, 192),   0.90f,  100.0f,  0.1f, 0.12f, kSoft);
        ids.mushroom     = add("mushroom",     Srgb(204, 172, 140),   0.90f,  300.0f,  0.1f, 0.10f, kSoft);
        ids.barkPale     = add("bark_pale",    Srgb(214, 208, 194),   0.85f,  650.0f,  1.4f, 0.16f, MaterialFlag_Flammable);
        // Castle masonry: granite resists the basic blast (power 6.0); ashlar breaks as stone; the core slumps.
        ids.granite      = add("granite",      Srgb(78, 82, 92),      0.85f, 2700.0f,  7.5f, 0.12f);
        ids.graniteQuoin = add("granite_quoin", Srgb(58, 61, 70),     0.85f, 2700.0f,  7.5f, 0.08f);
        ids.ashlar       = add("ashlar",       Srgb(196, 186, 164),   0.85f, 2400.0f,  3.0f, 0.06f);
        ids.rubbleCore   = add("rubble_core",  Srgb(120, 108, 92),    0.90f, 2000.0f,  2.0f, 0.22f);
        ids.oakIron      = add("oak_iron",     Srgb(84, 60, 40),      0.80f,  900.0f,  6.5f, 0.10f, MaterialFlag_Flammable);
        // Roof covers: a voxel is 0.125 m of solid cover, about 10 times a real roof's weight, so the density is an
        // effective one (worldgen.md C5).
        ids.slate        = add("slate",        Srgb(74, 80, 92),      0.70f,  600.0f,  0.8f, 0.10f);
        ids.roofTile     = add("roof_tile",    Srgb(176, 92, 60),     0.75f,  600.0f,  0.8f, 0.12f);
        ids.thatch       = add("thatch",       Srgb(196, 164, 92),    0.95f,  250.0f,  0.3f, 0.18f, MaterialFlag_Flammable);
        ids.wattleDaub   = add("wattle_daub",  Srgb(222, 212, 186),   0.95f,  900.0f,  0.6f, 0.08f, MaterialFlag_Flammable);
        ids.soot         = add("soot",         Srgb(66, 60, 56),      0.95f, 2400.0f,  3.0f, 0.10f);
        ids.graniteDamp  = add("granite_damp", Srgb(62, 74, 66),      0.9f,  2700.0f,  7.5f, 0.14f);
        // Conjured matter: light (a knit wall does not overload a floor), with stone's bonds; the basic blast does not carve it.
        ids.knitIron     = add("knit_iron",    Srgb(92, 84, 112),     0.55f, 2000.0f,  7.0f, 0.10f, MaterialFlag_Conjured, 0.0f, 0.6f);
        // Frost: conjured ice and floe, then the rimed ids at half their base's hardness (multiples of 1/16, so the
        // carve's compare stays exact).
        constexpr uint32_t kIce = MaterialFlag_Conjured | MaterialFlag_Slick;
        ids.ice          = add("ice",          Srgb(188, 228, 238),   0.10f,  900.0f,  1.0f, 0.04f, kIce);
        ids.floe         = add("floe",         Srgb(164, 206, 236),   0.10f,  900.0f,  1.0f, 0.04f, kIce | MaterialFlag_Indestructible);
        ids.knitIronRimed = add("knit_iron_rimed", Srgb(150, 148, 176), 0.50f, 2000.0f, 3.5f, 0.12f, MaterialFlag_Conjured, 0.0f, 0.5f);
        ids.stoneRimed   = add("stone_rimed",  Srgb(168, 176, 184),   0.80f, 2600.0f,  1.5f, 0.14f);
        ids.stoneDarkRimed = add("stone_dark_rimed", Srgb(124, 132, 146), 0.80f, 2800.0f, 2.0f, 0.14f);
        ids.brickRimed   = add("brick_rimed",  Srgb(188, 140, 138),   0.80f, 1900.0f,  1.25f, 0.14f);
        ids.ironRimed    = add("iron_rimed",   Srgb(184, 190, 202),   0.35f, 7800.0f,  4.0f, 0.06f, 0, 0.0f, 1.0f);
        ids.slag         = add("slag",         Srgb(255, 132, 40),    0.60f, 2000.0f,  7.0f, 0.12f, MaterialFlag_Conjured | MaterialFlag_Hot, 5.0f, 0.4f);
        // Thermal: hot metal at half its base's hardness (3.5 and 4.0: a basic blast carves it), and pitch, a burning film.
        ids.knitIronHot  = add("knit_iron_hot", Srgb(236, 110, 46),   0.55f, 2000.0f,  3.5f, 0.12f, MaterialFlag_Conjured | MaterialFlag_Hot, 3.0f, 0.5f);
        ids.ironHot      = add("iron_hot",     Srgb(240, 120, 60),    0.35f, 7800.0f,  4.0f, 0.06f, MaterialFlag_Hot, 3.0f, 1.0f);
        // Pitch: four burn stages of one fire class (spread.md), darker and dimmer as they burn down. The Pitch map lays
        // b1; offline the fire rule advances it, in a session it goes with its spell's expiry.
        for (int j = 1; j <= 4; ++j) {
            const float burnt = static_cast<float>(j - 1) / 3.0f;
            const uint8_t id = add(std::string("pitch_b") + static_cast<char>('0' + j), Srgb(52, 30, 20) * (1.0f - 0.4f * burnt), 0.95f, 900.0f, 0.0f,
                                   0.30f, MaterialFlag_Conjured | MaterialFlag_Film | MaterialFlag_Burning, 2.0f - 1.2f * burnt);
            if (j == 1) ids.pitch = id;
            ids.pitchLast = id;
        }

        // Fire (spread.md "New world-palette ids", "Material table values"): per class the kindle stages k1..kK (the
        // base, glowing brighter, no longer flammable) and the burn stages b1..bB (darker, weaker, 0.6 of the base's
        // hardness); then charred wood and scorched ground cover. The bonds are set below with the others.
        const auto fireStages = [&](uint8_t base, const char* name, int K, int B, uint8_t& firstKindle, uint8_t& firstBurn) {
            const Material b = lib.Get(kWorldPalette, base);
            const uint32_t keep = b.flags & MaterialFlag_Foliage;
            for (int i = 1; i <= K; ++i) {
                const float emissive = 1.0f + 3.0f * static_cast<float>(i - 1) / static_cast<float>(K - 1);
                const uint8_t id = add(std::string(name) + "_k" + std::to_string(i), b.color, b.roughness, b.density, b.hardness, b.variation,
                                       keep | MaterialFlag_Burning, emissive);
                if (i == 1) firstKindle = id;
            }
            for (int j = 1; j <= B; ++j) {
                const float emissive = 5.0f - 3.5f * static_cast<float>(j - 1) / static_cast<float>(B - 1);
                const glm::vec3 color = b.color * (1.0f - 0.6f * static_cast<float>(j) / static_cast<float>(B));
                const uint8_t id = add(std::string(name) + "_b" + std::to_string(j), color, b.roughness, b.density, 0.6f * b.hardness, b.variation,
                                       keep | MaterialFlag_Burning, emissive);
                if (j == 1) firstBurn = id;
            }
        };
        fireStages(ids.planks, "planks", 6, 6, ids.planksK1, ids.planksB1);
        fireStages(ids.wood, "wood", 8, 8, ids.woodK1, ids.woodB1);
        fireStages(ids.leaves, "foliage", 3, 2, ids.foliageK1, ids.foliageB1);
        ids.charredWood  = add("charred_wood", Srgb(28, 24, 22),      0.95f,  280.0f,  0.6f, 0.10f);
        ids.scorched     = add("scorched",     Srgb(58, 44, 34),      0.95f, 1500.0f,  0.8f, 0.12f);
        // Hollowkeep's rock: basalt resists the basic blast as granite does; tuff digs fast.
        ids.basalt       = add("basalt",       Srgb(62, 62, 68),      0.90f, 2900.0f,  7.5f, 0.10f);
        ids.tuff         = add("tuff",         Srgb(190, 180, 146),   0.95f, 1400.0f,  1.5f, 0.12f);
        ids.ashlarDark   = add("ashlar_dark",  Srgb(150, 142, 124),   0.85f, 2400.0f,  3.0f, 0.06f);
        ids.ashlarWarm   = add("ashlar_warm",  Srgb(212, 190, 152),   0.85f, 2400.0f,  3.0f, 0.06f);
        // Blood for the figures of wounded goblins: wet (low roughness), dark red.
        ids.blood        = add("blood",        Srgb(138, 10, 14),     0.35f, 1050.0f,  0.2f, 0.10f);
        // Cloth: as light and soft as leaves, at fixed ids (Set, not Add) after the ids other branches append.
        const auto at = [&lib](uint8_t id, std::string_view name, glm::vec3 color) {
            Material m;
            m.color = color;
            m.roughness = 0.95f;
            m.density = 200.0f;
            m.hardness = 0.2f;
            m.variation = 0.10f;
            m.flags = MaterialFlag_Flammable | MaterialFlag_Foliage;
            lib.Set(kWorldPalette, id, m, name);
            return id;
        };
        ids.clothCrimson = at(kClothFirstId, "cloth_crimson", Srgb(150, 28, 36));
        ids.clothOchre   = at(static_cast<uint8_t>(kClothFirstId + 1), "cloth_ochre", Srgb(196, 150, 52));
        ids.clothIndigo  = at(static_cast<uint8_t>(kClothFirstId + 2), "cloth_indigo", Srgb(52, 56, 120));
        // [spread-S2] Thatch burns fast and sideways (spread.md "Materials of S2"); appended after the cloth ids.
        fireStages(ids.thatch, "thatch", 2, 3, ids.thatchK1, ids.thatchB1);
        // [pz-1] Puzzle glyphs at fixed ids: the element's colour, dull while the device waits, emissive once lit. As hard
        // as granite (a device is Warded: no blast reaches it; the value only matters if one is freed one day).
        const std::array<glm::vec3, 4> glyphColour = {Srgb(150, 132, 196), Srgb(255, 138, 40), Srgb(236, 240, 250), Srgb(96, 214, 236)};
        const std::array<const char*, 4> glyphName = {"metal", "thermal", "pressure", "frost"};
        for (size_t e = 0; e < 4; ++e) {
            Material dark;
            dark.color = glyphColour[e] * 0.38f + glm::vec3(0.06f);
            dark.roughness = 0.8f;
            dark.density = 2700.0f;
            dark.hardness = 7.5f;
            dark.variation = 0.06f;
            const uint8_t darkId = static_cast<uint8_t>(kGlyphFirstId + e);
            lib.Set(kWorldPalette, darkId, dark, std::string("glyph_") + glyphName[e] + "_dark");
            ids.glyphDark[e] = darkId;
            Material lit = dark;
            lit.color = glyphColour[e];
            lit.roughness = 0.4f;
            lit.emissive = 4.0f;
            const uint8_t litId = static_cast<uint8_t>(kGlyphFirstId + 4 + e);
            lib.Set(kWorldPalette, litId, lit, std::string("glyph_") + glyphName[e] + "_lit");
            ids.glyphLit[e] = litId;
        }
        {
            Material ice;
            ice.color = Srgb(116, 178, 222);
            ice.roughness = 0.08f;
            ice.density = 900.0f;
            ice.hardness = 7.5f;
            ice.variation = 0.10f;
            ice.flags = MaterialFlag_Slick;
            lib.Set(kWorldPalette, kIceOldId, ice, "ice_old");
            ids.iceOld = kIceOldId;
        }
        ids.frostSpike   = add("frost_spike",  Srgb(206, 238, 250),   0.15f,  900.0f,  1.0f, 0.06f, MaterialFlag_Conjured | MaterialFlag_Foliage);

        // Bond strengths, kg/m^2: compression / shear / tension (docs/design/shred.md Part 4b,
        // "Material strengths"). A free column of height h holds while density x h <= C, a
        // cantilever of length L at its root while density x L <= S, a hanging piece while
        // density x h <= T. Rock keeps a 3x margin in natural shapes; soil less, sand slumps.
        // Leaves weigh nothing for the check and rate a node only when it holds nothing else
        // (GraphMaterials); bedrock is an anchor (Indestructible).
        auto strength = [&lib](uint8_t id, uint32_t c, uint32_t s, uint32_t t) {
            Material m = lib.Get(kWorldPalette, id);
            m.strength[0] = c;
            m.strength[1] = s;
            m.strength[2] = t;
            lib.Set(kWorldPalette, id, m, lib.Name(kWorldPalette, id));
        };
        strength(ids.stone, 100000, 40000, 15000);
        strength(ids.crystal, 100000, 40000, 15000);
        strength(ids.stoneDark, 150000, 60000, 20000);
        strength(ids.brick, 80000, 30000, 8000);
        strength(ids.wood, 80000, 30000, 30000);
        strength(ids.planks, 50000, 25000, 25000);
        strength(ids.dirt, 50000, 8000, 2000);
        strength(ids.grass, 50000, 8000, 2000);
        strength(ids.grassDry, 50000, 8000, 2000);
        strength(ids.sand, 40000, 3000, 500);
        // Packed snow over frozen ground: compression like dirt, so a wall or the tower on the
        // generator's 0.4 m snow cover stands (review); shear and tension stay soft (cornices slump).
        strength(ids.snow, 50000, 2000, 500);
        strength(ids.glass, 60000, 10000, 4000);
        strength(ids.iron, 1000000, 600000, 600000);
        strength(ids.gold, 150000, 80000, 80000);
        strength(ids.torch, 20000, 8000, 8000);
        strength(ids.leaves, 10000, 5000, 5000);
        strength(ids.leavesAutumn, 10000, 5000, 5000);
        strength(ids.frostSpike, 10000, 5000, 5000);
        strength(ids.iceOld, 100000, 40000, 15000);
        strength(ids.moss, 50000, 8000, 2000);
        strength(ids.litter, 50000, 8000, 2000);
        strength(ids.mud, 40000, 4000, 800);
        strength(ids.gravel, 40000, 5000, 800);
        strength(ids.deadwood, 50000, 20000, 20000);
        strength(ids.barkPale, 80000, 30000, 30000);
        strength(ids.granite, 200000, 80000, 25000);
        strength(ids.graniteQuoin, 200000, 80000, 25000);
        strength(ids.ashlar, 100000, 40000, 15000);
        strength(ids.rubbleCore, 40000, 6000, 1500);
        strength(ids.oakIron, 100000, 40000, 40000);
        strength(ids.slate, 30000, 10000, 8000);
        strength(ids.roofTile, 25000, 8000, 6000);
        strength(ids.thatch, 2000, 1000, 1000);
        strength(ids.wattleDaub, 10000, 4000, 3000);
        strength(ids.soot, 100000, 40000, 15000);
        strength(ids.graniteDamp, 200000, 80000, 25000);
        strength(ids.knitIron, 100000, 40000, 15000);
        strength(ids.ice, 40000, 8000, 3000);
        strength(ids.floe, 40000, 8000, 3000);
        strength(ids.knitIronRimed, 100000, 40000, 15000);
        // Rime is hardness only: the bonds stay the base's.
        strength(ids.stoneRimed, 100000, 40000, 15000);
        strength(ids.stoneDarkRimed, 150000, 60000, 20000);
        strength(ids.brickRimed, 80000, 30000, 8000);
        strength(ids.ironRimed, 1000000, 600000, 600000);
        strength(ids.slag, 100000, 40000, 15000);
        strength(ids.knitIronHot, 100000, 40000, 15000);
        strength(ids.ironHot, 1000000, 600000, 600000);
        // A kindle stage keeps its base's bonds; burn stage j of B keeps (B + 1 - j) / B of them (integers, floor).
        const auto fireBonds = [&](uint8_t base, uint8_t firstKindle, int K, uint8_t firstBurn, int B) {
            const Material b = lib.Get(kWorldPalette, base);
            for (int i = 0; i < K; ++i) strength(static_cast<uint8_t>(firstKindle + i), b.strength[0], b.strength[1], b.strength[2]);
            for (int j = 1; j <= B; ++j) {
                const auto part = [&](uint32_t s) { return static_cast<uint32_t>(uint64_t{s} * static_cast<uint64_t>(B + 1 - j) / static_cast<uint64_t>(B)); };
                strength(static_cast<uint8_t>(firstBurn + j - 1), part(b.strength[0]), part(b.strength[1]), part(b.strength[2]));
            }
        };
        fireBonds(ids.planks, ids.planksK1, 6, ids.planksB1, 6);
        fireBonds(ids.wood, ids.woodK1, 8, ids.woodB1, 8);
        fireBonds(ids.leaves, ids.foliageK1, 3, ids.foliageB1, 2);
        fireBonds(ids.thatch, ids.thatchK1, 2, ids.thatchB1, 3);
        strength(ids.charredWood, 80000 / 4, 30000 / 4, 30000 / 4);
        strength(ids.scorched, 50000, 8000, 2000);
        strength(ids.basalt, 200000, 80000, 25000);
        strength(ids.tuff, 20000, 5000, 1000);
        strength(ids.ashlarDark, 100000, 40000, 15000);
        strength(ids.ashlarWarm, 100000, 40000, 15000);
        for (const uint8_t cloth : {ids.clothCrimson, ids.clothOchre, ids.clothIndigo}) strength(cloth, 10000, 5000, 5000);
        for (const uint8_t soft : {ids.needles, ids.reed, ids.fern, ids.flowerYellow, ids.flowerViolet, ids.mushroom}) strength(soft, 10000, 5000, 5000);
        // The land's ground covers take the ground colour map (land-detail.md); stone and dirt only near the natural
        // surface, so a cellar, a cave or a crater's wall keeps its own colour.
        const auto tint = [&lib](uint8_t id, float amount) {
            Material m = lib.Get(kWorldPalette, id);
            m.landTint = amount;
            lib.Set(kWorldPalette, id, m, std::string(lib.Name(kWorldPalette, id)));
        };
        tint(ids.grass, 0.70f);
        tint(ids.fern, 0.45f);
        tint(ids.reed, 0.40f);
        tint(ids.grassDry, 0.75f);
        tint(ids.moss, 0.60f);
        tint(ids.litter, 0.50f);
        tint(ids.mud, 0.50f);
        tint(ids.gravel, 1.60f);
        tint(ids.sand, 0.65f);
        tint(ids.snow, 0.40f);
        tint(ids.dirt, 1.0f + 0.35f);
        tint(ids.stone, 1.0f + 0.65f);

        return ids;
    }
}
