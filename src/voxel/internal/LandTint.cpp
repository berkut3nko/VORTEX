module;

#include <glm/glm.hpp>
#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

module vortex.voxel;

import vortex.math;

namespace vortex::voxel {

    namespace {
        constexpr float kSpacing = 2.0f;        // metres between ground samples: 2 x 2 in a 4 m cell
        constexpr int kBlurRadius = 2;          // samples: a 5-tap tent over 10 m, twice along each axis
        constexpr float kMoistReach = 36.0f;    // metres from fresh water at which the ground is no longer moist

        float SrgbToLinear(float c) { return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
        glm::vec3 Rgb(int r, int g, int b) {
            return {SrgbToLinear(float(r) / 255.0f), SrgbToLinear(float(g) / 255.0f), SrgbToLinear(float(b) / 255.0f)};
        }

        float Field(uint32_t seed, float x, float z, float metres) { return math::ValueNoise2(seed, 0x7a11, x / metres, z / metres); }
        float Unit(float v) { return std::clamp(v, 0.0f, 1.0f); }

        /// The gradients of one sample: `moist` 1 at fresh water .. 0 away from it.
        struct Gradients {
            float wide, middle;   // noise over 120 m and 34 m, 0..1
            float moist, height, slope, north;
        };

        glm::vec3 Shade(uint8_t id, const WorldMaterials& m, const glm::vec3& own, LandBiome biome, const Gradients& g) {
            const float patch = 0.6f * g.wide + 0.4f * g.middle;
            if (id == m.grass || id == m.moss || id == m.grassDry) {
                const bool forest = biome == LandBiome::Forest || biome == LandBiome::DarkForest;
                const glm::vec3 lush = forest ? Rgb(52, 92, 40) : Rgb(62, 118, 48);
                const glm::vec3 dry = id == m.grassDry ? Rgb(146, 138, 86) : (forest ? Rgb(112, 128, 58) : Rgb(142, 150, 70));
                // Dry on heights, steep ground and wide patches; lush near water and on slopes away from the sun.
                const float t = Unit(0.5f + 1.5f * (patch - 0.5f) + 0.35f * Unit(g.slope) + 0.3f * Unit((g.height - 12.0f) / 40.0f) - 0.55f * g.moist -
                                     0.25f * g.north);
                return glm::mix(glm::mix(lush, dry, t), own, id == m.moss ? 0.5f : 0.25f);
            }
            if (id == m.stone || id == m.gravel) {
                // Warm and cool rock in wide bands; lichen low down where the rock is gentle; pale heights.
                glm::vec3 c = glm::mix(Rgb(106, 112, 122), Rgb(146, 132, 112), Unit(0.5f + 1.8f * (g.wide - 0.5f)));
                const float lichen = Unit(1.2f - 1.3f * g.slope) * Unit(1.2f - g.height / 60.0f) * Unit(0.2f + 1.4f * (g.middle - 0.3f));
                c = glm::mix(c, Rgb(104, 114, 78), 0.55f * lichen);
                c *= 0.88f + 0.24f * g.middle + 0.12f * Unit((g.height - 50.0f) / 60.0f) - 0.14f * Unit(g.slope - 0.5f);
                return glm::mix(c, own, 0.2f);
            }
            if (id == m.sand) {
                const bool desert = biome == LandBiome::Desert;
                glm::vec3 c = glm::mix(Rgb(220, 204, 162), desert ? Rgb(200, 148, 96) : Rgb(198, 172, 122), Unit(0.45f + 1.6f * (patch - 0.5f)));
                if (!desert) c = glm::mix(c, Rgb(150, 134, 104), 0.7f * Unit(1.0f - g.height / 0.7f));   // wet by the sea
                return c;
            }
            if (id == m.dirt || id == m.litter || id == m.mud) return own * (1.12f - 0.35f * g.moist + 0.3f * (patch - 0.5f));
            return own * (0.95f + 0.1f * g.middle);
        }

        /// Metres from every cell to the nearest fresh water, up to kMoistReach: two passes of a chamfer.
        std::vector<float> FreshDistance(const LandMap& map) {
            const int w = map.width, h = map.height;
            std::vector<float> d(size_t(w) * size_t(h), 1.0e6f);
            for (size_t i = 0; i < d.size(); ++i)
                if (map.waterKind[i] == WaterKind::River || map.waterKind[i] == WaterKind::Lake) d[i] = 0.0f;
            const float side = map.cellSize, diagonal = 1.41421356f * map.cellSize;
            const auto relax = [&](int x, int z, int dx, int dz, float cost) {
                if (x + dx < 0 || x + dx >= w || z + dz < 0 || z + dz >= h) return;
                float& here = d[map.Index(x, z)];
                here = std::min(here, d[map.Index(x + dx, z + dz)] + cost);
            };
            for (int z = 0; z < h; ++z)
                for (int x = 0; x < w; ++x) {
                    relax(x, z, -1, 0, side);
                    relax(x, z, 0, -1, side);
                    relax(x, z, -1, -1, diagonal);
                    relax(x, z, 1, -1, diagonal);
                }
            for (int z = h - 1; z >= 0; --z)
                for (int x = w - 1; x >= 0; --x) {
                    relax(x, z, 1, 0, side);
                    relax(x, z, 0, 1, side);
                    relax(x, z, 1, 1, diagonal);
                    relax(x, z, -1, 1, diagonal);
                }
            return d;
        }

        /// A tent blur of every row into the transposed image: two calls blur both axes and turn the image back.
        std::vector<glm::vec3> BlurTransposed(const std::vector<glm::vec3>& in, int w, int h) {
            std::vector<glm::vec3> out(in.size());
            constexpr float kTotal = float((kBlurRadius + 1) * (kBlurRadius + 1));
            for (int z = 0; z < h; ++z)
                for (int x = 0; x < w; ++x) {
                    glm::vec3 sum(0.0f);
                    for (int k = -kBlurRadius; k <= kBlurRadius; ++k)
                        sum += in[size_t(std::clamp(x + k, 0, w - 1)) + size_t(z) * size_t(w)] * float(kBlurRadius + 1 - std::abs(k));
                    out[size_t(z) + size_t(x) * size_t(h)] = sum / kTotal;
                }
            return out;
        }

        /// Metres above and below the ground within which a record's voxels can take the map's colour: VxLandTintShare's 2 m, and
        /// the ground's own rise inside a texel.
        constexpr float kSurfaceReach = 4.0f;

        /// Marks the texels where a record puts a solid near the ground. Air, terrain and what stands wholly above or below
        /// the surface leave it: the rock round a cave mouth stays natural.
        void MarkBuilt(std::vector<uint8_t>& built, const LandTint& t, std::span<const float> heights, float texel, const FortRecord& r, float voxelSize) {
            const bool box = r.shape == FortShape::Box || r.shape == FortShape::Beam;
            if ((box && r.id == 0) || r.shape == FortShape::Vault || r.shape == FortShape::Trench || r.shape == FortShape::Road) return;
            const auto cell = [texel](float world, float corner) { return int(std::floor((world - corner) / texel)); };
            const int x0 = std::max(cell(float(r.min.x) * voxelSize, t.corner.x), 0), x1 = std::min(cell(float(r.max.x) * voxelSize, t.corner.x), t.width - 1);
            const int z0 = std::max(cell(float(r.min.z) * voxelSize, t.corner.y), 0), z1 = std::min(cell(float(r.max.z) * voxelSize, t.corner.y), t.height - 1);
            for (int z = z0; z <= z1; ++z)
                for (int x = x0; x <= x1; ++x) {
                    const size_t i = size_t(x) + size_t(z) * size_t(t.width);
                    if (float(r.min.y) * voxelSize < heights[i] + kSurfaceReach && float(r.max.y) * voxelSize > heights[i] - kSurfaceReach) built[i] = 1;
                }
        }
    }

    glm::vec4 LandTintTexel(const LandTint& tint, int x, int z) {
        return glm::unpackHalf4x16(tint.texels[size_t(x) + size_t(z) * size_t(tint.width)]);
    }

    LandTint BakeLandTint(const LandMap& map, const LandGeneratorSettings& settings, const MaterialLibrary& materials, const LandStructures* planned) {
        const auto start = std::chrono::steady_clock::now();
        LandTint out;
        if (map.width <= 0 || map.height <= 0) return out;
        out.width = map.width;
        out.height = map.height;
        out.corner = settings.origin;
        out.size = glm::vec2(float(map.width), float(map.height)) * map.cellSize;

        const int per = std::max(1, int(std::lround(map.cellSize / kSpacing)));
        const float spacing = map.cellSize / float(per);
        const int w = map.width * per, h = map.height * per;
        FortPlan fort;
        if (settings.fort) fort = PlanFort(map, settings);
        LandStructures own;
        if (settings.structures && !planned) own = PlanLandStructures(map, settings);
        const LandStructures& structures = settings.structures && planned ? *planned : own;
        const LandRelief relief = PlanLandRelief(map, settings, fort, structures);
        const std::vector<LandGroundSample> ground = SampleLandGround(map, settings, relief, settings.origin + glm::vec2(0.5f * spacing), spacing, w, h);
        const std::vector<float> fresh = FreshDistance(map);

        std::vector<glm::vec3> colour(ground.size());
        for (int z = 0; z < h; ++z)
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(x) + size_t(z) * size_t(w);
                const LandGroundSample& s = ground[i];
                const uint32_t cell = map.Index(x / per, z / per);
                const glm::vec3 own = materials.Get(kWorldPalette, s.material).color;
                if (s.underwater) {
                    colour[i] = own;
                    continue;
                }
                const glm::vec2 at = settings.origin + glm::vec2(float(x) + 0.5f, float(z) + 0.5f) * spacing;
                Gradients g;
                g.wide = Field(settings.seed + 60u, at.x, at.y, 120.0f);
                g.middle = Field(settings.seed + 61u, at.x, at.y, 34.0f);
                g.moist = Unit(1.0f - fresh[cell] / kMoistReach);
                g.height = s.height;
                g.slope = s.slope;
                const float south = ground[i + (z + 1 < h ? size_t(w) : 0)].height, north = ground[i - (z > 0 ? size_t(w) : 0)].height;
                g.north = Unit((south - north) / (2.0f * spacing));   // the ground falls towards -z
                colour[i] = Shade(s.material, settings.materials, own, LandBiome(map.biomes[cell]), g);
            }
        colour = BlurTransposed(BlurTransposed(colour, w, h), h, w);

        // The texels: the mean of their samples.
        const size_t texels = size_t(out.width) * size_t(out.height);
        std::vector<glm::vec3> mean(texels);
        std::vector<float> heights(texels);
        const float share = 1.0f / float(per * per);
        for (int z = 0; z < h; ++z)
            for (int x = 0; x < w; ++x) {
                const size_t i = size_t(x) + size_t(z) * size_t(w), texel = size_t(x / per) + size_t(z / per) * size_t(out.width);
                mean[texel] += colour[i] * share;
                heights[texel] += ground[i].height * share;
            }

        std::vector<uint8_t> built(texels, 0);
        for (const FortRecord& r : fort.records) MarkBuilt(built, out, heights, map.cellSize, r, settings.voxelSize);
        for (const LandStructureSite& site : structures.sites)
            for (const FortRecord& r : site.plan.records)
                if (r.shape != FortShape::Crag) MarkBuilt(built, out, heights, map.cellSize, r, settings.voxelSize);   // a site's pad is ground

        out.texels.resize(texels);
        const auto besideBuilt = [&](int x, int z) {
            for (int dz = std::max(z - 1, 0); dz <= std::min(z + 1, out.height - 1); ++dz)
                for (int dx = std::max(x - 1, 0); dx <= std::min(x + 1, out.width - 1); ++dx)
                    if (built[size_t(dx) + size_t(dz) * size_t(out.width)]) return true;
            return false;
        };
        for (int z = 0; z < out.height; ++z)
            for (int x = 0; x < out.width; ++x) {
                const size_t i = size_t(x) + size_t(z) * size_t(out.width);
                const float height = built[i] ? kLandTintBuilt : heights[i] + (besideBuilt(x, z) ? kLandTintFade : 0.0f);
                out.texels[i] = glm::packHalf4x16(glm::vec4(mean[i], height));
            }
        out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        return out;
    }
}
