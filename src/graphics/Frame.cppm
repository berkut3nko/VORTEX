module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <span>
#include <vector>

export module vortex.graphics:frame;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.fx;

export namespace vortex::graphics {

    /**
     * @brief Per-frame uniform block. Mirrors `FrameUniforms` in shaders/include/common.glsl
     * member for member (std140). It only contains mat4 / vec4 / ivec4 so that the C++ layout
     * and the std140 layout are identical; a unit test compares the offsets with the SPIR-V.
     * See common.glsl for the meaning of every field.
     */
    struct FrameUniforms {
        glm::mat4 viewProj{1.0f};
        glm::mat4 viewProjNoJitter{1.0f};
        glm::mat4 prevViewProjNoJitter{1.0f};
        glm::vec4 cameraPos{0.0f};
        glm::vec4 cameraRight{0.0f};
        glm::vec4 cameraUp{0.0f};
        glm::vec4 cameraForward{0.0f};
        glm::vec4 cameraPosVoxel{0.0f};
        glm::vec4 renderSize{0.0f};
        glm::vec4 outputSize{0.0f};
        glm::vec4 jitter{0.0f};
        glm::vec4 sunDirection{0.0f};
        glm::vec4 sunRadiance{0.0f};
        glm::vec4 skyZenith{0.0f};
        glm::vec4 skyHorizon{0.0f};
        glm::vec4 skyGround{0.0f};
        glm::vec4 fogColor{0.0f};
        glm::vec4 fogParams{0.0f};
        glm::vec4 ambientParams{0.0f};
        glm::vec4 temporalParams{0.0f};
        glm::ivec4 gridSize{0};
        glm::ivec4 gridMinChunk{0};
        glm::ivec4 counts{0};
        glm::ivec4 settings{0};          ///< x features, y debug view, z front-face draw count, w HUD backdrop dim 0..255
        glm::vec4 playBounds{0.0f};      ///< min x, min z, max x, max z of the session's play bounds (render space, m); max <= min: none
        glm::ivec4 effectLights{0};      ///< x effect light count (<= 8), y first record in u_Lights (= counts.z), z water glow count (<= 8), w its first record
        glm::vec4 edgeVignette{0.0f};    ///< x damage edge strength 0..1, yz its direction (screen, y down), w direction share
        glm::vec4 edgeColour{0.0f};      ///< rgb the edge's colour, w 0
        glm::vec4 fogSun{0.0f};          ///< x phase g, y sun in-scatter scale, z ambient scale, w fog top (zw: stage 2)
        glm::vec4 fogMist{0.0f};         ///< x d0 (1/m), y k (1/m), z base (render space y), w start (m)
        glm::vec4 fogLocal{0.0f};        ///< x layer, y dust, z cave (stage 2), w largest added density (1/m)
        glm::vec4 fogMap{0.0f};          ///< stage 2: window min xz (render space), size xz (m)
        glm::vec4 fogWind{0.0f};         ///< stage 3: wind xy (m/s), z sim blend, w noise scale
        glm::ivec4 fogCounts{0};         ///< x puffs, y segments (stage 2), z preset (0 off .. 3 high), w 0
        glm::vec4 motionSpheres[16]{};   ///< MotionVolumes in render space: xyz centre, w radius (m)
        glm::ivec4 motionPairs[8]{};     ///< PairMotionWithLights: pair i in [i / 4][i % 4], light | sphere << 8
        glm::ivec4 motionCounts{0};      ///< x spheres, y pairs, z the history kept where they touch (frames), w 0
        /// Distance budgets of the lighting pass (lod.md "Distance budgets"): x the distance beyond which a settled pixel
        /// traces every 4th frame (m; 0 = off), y D: AO, emissive and point-light shadow rays fade out from z * D and stop
        /// at D (m; 0 = off), z the fade start (fraction of D), w 0.
        glm::vec4 lodParams{0.0f};
        glm::vec4 skyLayer{0.0f};        ///< ambient.md: x stars 0..1, y star turn (rad), z cloud cover 0..1, w cloud darkness
        glm::vec4 skyClouds{0.0f};       ///< xy the cloud layer's offset (m, wrapped to the noise period), zw cos and sin of the star turn
        glm::vec4 lightFloor{0.0f};      ///< exposure.md: rgb the light floor (linear irradiance), w its scale (1; [eye-3] dark chambers)
        glm::vec4 landTintMap{0.0f};     ///< land-detail.md: xy the map's corner in x / z (render space, m), zw 1 / its size (1/m)
        glm::vec4 landTintParams{0.0f};  ///< x strength 0..1 (0 = no map), y the render origin's world height (m), zw 0
        glm::vec4 underwater{0.0f};      ///< water.md: x id of the liquid the camera is in (0 none), y metres up to its level, z daylight share, w metres down to its bed
    };
    static_assert(sizeof(FrameUniforms) == 3 * 64 + 30 * 16 + 16 * 16 + 8 * 16 + 16 + 16 + 7 * 16);

    /// @brief Feature bits of FrameUniforms::settings.x (VX_FEATURE_* in common.glsl).
    enum FeatureFlags : int {
        Feature_SunShadows       = 1,
        Feature_AmbientOcclusion = 2,
        Feature_EmissiveLight    = 4,
        Feature_LightShadows     = 8,
        Feature_Taa              = 16,
        Feature_Fog              = 32,
        Feature_SpatialFilter    = 64,
        Feature_Checkerboard     = 128,
        Feature_SkyDetail        = 256,   ///< ambient.md "Rendering": the second cloud octave (off: the cheap sky)
        Feature_WaterDepth       = 512,   ///< water.md: the G-buffer's water column probe (off: opaque water, the cheap path)
        Feature_LandTint         = 1024,  ///< land-detail.md: natural ground takes the ground colour map (off: one colour a material)
    };

    /// @brief FrameUniforms::settings.y (VX_DEBUG_* in common.glsl).
    enum class DebugView : int { None = 0, Albedo, Normal, Depth, Lighting, Steps, Motion, Material };

    /// @brief Point light as stored on the GPU (std430, 32 bytes). Mirrors `VxLight`.
    struct GpuLight {
        glm::vec4 positionRadius{0.0f};
        glm::vec4 colorSize{0.0f};
    };
    static_assert(sizeof(GpuLight) == 32);

    // ---------------------------------------------------------------------------------------------
    //  Scene description handed to the renderer every frame (world space, metres)
    // ---------------------------------------------------------------------------------------------

    /// @brief A camera. Right-handed, Y up, looking along its forward axis.
    struct Camera {
        glm::dvec3 position{0.0, 2.0, 5.0};
        float yaw = 0.0f;             ///< Radians around +Y; 0 looks down -Z.
        float pitch = 0.0f;           ///< Radians, positive looks up; clamp to about +-1.55.
        float fovY = 1.0472f;         ///< Vertical field of view in radians (60 degrees).
        float nearPlane = 0.05f;

        glm::vec3 Forward() const {
            return {-glm::sin(yaw) * glm::cos(pitch), glm::sin(pitch), -glm::cos(yaw) * glm::cos(pitch)};
        }
        glm::vec3 Right() const { return {glm::cos(yaw), 0.0f, -glm::sin(yaw)}; }
        glm::vec3 Up() const { return glm::cross(Right(), Forward()); }
    };

    struct SunLight {
        glm::vec3 direction{0.4f, 0.8f, 0.3f};   ///< Towards the sun (normalised by the renderer).
        glm::vec3 color{1.0f, 0.96f, 0.88f};
        float intensity = 3.0f;
        float angularRadius = 0.02f;             ///< Radians; larger = softer shadows.
    };

    struct SkySettings {
        glm::vec3 zenith{0.18f, 0.36f, 0.72f};
        glm::vec3 horizon{0.62f, 0.74f, 0.86f};
        glm::vec3 ground{0.20f, 0.19f, 0.18f};
        // ambient.md "Rendering" ([amb-2]): the night sky and the cloud layer, drawn only in sky pixels; 0 = none.
        float stars = 0.0f;                      ///< 0..1
        float starTurn = 0.0f;                   ///< radians: the star field's turn about the pole
        float cloudCover = 0.0f;                 ///< 0..1 (0 draws no clouds)
        float cloudDarkness = 0.0f;              ///< 0 white .. 1 storm grey
        glm::dvec2 cloudOffset{0.0};             ///< world metres of the cloud layer under the camera (x, z): position plus drift
        float exposureScale = 1.0f;              ///< multiplies RenderSettings::exposure (ambient.md "Decision" 4)
    };

    struct FogSettings {
        glm::vec3 color{0.62f, 0.74f, 0.86f};
        float density = 0.006f;                  ///< Per metre.
        float heightFalloff = 0.03f;             ///< Per metre above baseHeight.
        float baseHeight = 0.0f;                 ///< World Y where the fog is densest.
        float startDistance = 8.0f;
        float maxOpacity = 1.0f;
        // fog.md stage 1: drawn by composite_fog and the particles; the `off` preset draws none of them.
        float mistDensity = 0.0f;                ///< Ground mist d0 per metre below mistBase (0 = none).
        float mistFalloff = 0.3f;                ///< Per metre above mistBase.
        float mistBase = 1.0f;                   ///< World Y of the mist base.
        float phaseG = 0.6f;                     ///< Henyey-Greenstein g of the sun lobe.
        float sunScatter = 0.0f;                 ///< Sun in-scatter scale of the lobe (0 = the flat fog colour).
        float addMax = 0.0f;                     ///< The style's largest added density per metre (caps the mist).
    };

    struct PointLight {
        glm::dvec3 position{0.0};
        glm::vec3 color{1.0f, 0.8f, 0.6f};
        float intensity = 5.0f;
        float radius = 8.0f;                     ///< Range of influence in metres.
        float sourceRadius = 0.1f;               ///< Size of the emitter (soft shadows).
        /// Drawn only while the camera is this near, metres (0: at any distance): a light behind rock costs nothing. It fades
        /// in over the last kLightReachFade metres.
        float reach = 0.0f;
        bool effect = false;                     ///< Unshadowed effect light: composite pass only ([wp-8]).
        glm::dvec3 clipMin{0.0}, clipMax{0.0};   ///< effect only: world box the light reaches
    };

    inline constexpr float kLightReachFade = 6.0f;

    /// @brief At most this many shadowed point lights reach the lighting pass in one frame (RenderSettings::maxLights).
    inline constexpr uint32_t kMaxShadowedLights = 32;

    /**
     * @brief Picks the shadowed point lights that the lighting pass loops over (lighting.frag "Point lights").
     * @details Effect lights are left out. A light whose sphere (its radius plus 0.5 m and 1 % of its distance from
     * the camera, for the TAA jitter) lies outside one plane of `frustum` lights no pixel on screen and is left out.
     * Of the rest, the `maxLights` lights nearest to the camera (distance to the sphere, ties by index) stay. `out`
     * gets their indices into `lights` in increasing order. `frustum` is relative to `origin` (the render origin),
     * as the renderer builds it. Deterministic; no allocation once `out` and `scratch` have grown.
     */
    void SelectShadowedLights(std::span<const PointLight> lights, const glm::dvec3& origin, const glm::dvec3& camera,
                              const math::Frustum& frustum, uint32_t maxLights, std::vector<uint32_t>& out,
                              std::vector<float>& scratch);

    /// @name Distance budgets of the instance lists (lod.md "Distance budgets", perf.md L1)
    /// @details `pixelAngle` is the angle of one render pixel (radians: 2 tan(fovY / 2) / render height); a box's size is
    /// half its diagonal, its distance that of its centre from `camera` (all in one space, metres). Not finite: kept.
    /// @{
    inline constexpr float kCasterNearDistance = 15.0f;   ///< metres: every instance this near casts shadows
    inline constexpr float kCasterPixels = 3.0f;          ///< farther, an instance casts while it is this many pixels wide
    inline constexpr float kSubPixelPixels = 0.5f;        ///< an instance under this many pixels wide is not drawn

    /// @brief Whether the box is in the shadow BVH: within kCasterNearDistance, or at least kCasterPixels wide.
    bool CastsShadow(const math::AABB& box, const glm::vec3& camera, float pixelAngle);
    /// @brief Whether the box is narrower than kSubPixelPixels on screen (left out of the draw list).
    bool IsSubPixel(const math::AABB& box, const glm::vec3& camera, float pixelAngle);
    /**
     * @brief The order that puts the shadow casters first: `order` gets every index of `bounds` once, the casters
     * (CastsShadow) first, each part in input order; returns the caster count. The renderer builds the BVH over that
     * prefix only, so a leaf index stays an instance index. With `budget` false (or no pixel size) every instance casts
     * and the order is the input order. Deterministic; no allocation once `order` has grown.
     */
    uint32_t OrderShadowCastersFirst(std::span<const math::AABB> bounds, const glm::vec3& camera, float pixelAngle, bool budget,
                                     std::vector<uint32_t>& order);
    /// @}

    /// @brief A sphere (world metres) where something moved in the last frames (lighting.frag "Motion").
    struct MotionSphere {
        glm::dvec3 centre{0.0};
        float radius = 0.0f;
    };

    /**
     * @brief The places where objects moved in the last kFrames frames, as at most kMaxSpheres spheres
     * (docs/design/perf.md "Lighting history"). The lighting pass keeps a short history where these spheres may have
     * changed the light (their shadows, their occlusion, their own surfaces), so a moving body leaves no ghost.
     * @details Each frame: BeginFrame, AddMoved for every box that moved (its place now and last frame), then
     * Spheres. A new sphere merges with the sphere it grows least (ties: the first) when the merge stays within
     * kGroupRadius (the bones of one figure: fewer spheres to test per pixel). A frame keeps at most kMaxSpheres
     * spheres: when full, the merge may grow to kMaxMergedRadius; otherwise the sphere farthest from the camera (the
     * new one or a kept one) is dropped: a far ghost is small on screen, and a giant merged sphere would cut the history
     * of half the view. Spheres() merges the last kFrames frames the same way, oldest first. Deterministic; no
     * allocation once the vectors have grown.
     */
    class MotionVolumes {
    public:
        static constexpr uint32_t kFrames = 12;
        static constexpr uint32_t kMaxSpheres = 16;
        static constexpr float kGroupRadius = 1.0f;       ///< metres: merged at once while the merge stays this small (a figure)
        static constexpr float kMaxMergedRadius = 1.5f;   ///< metres: a walking figure over kFrames frames

        /// @brief Starts a frame seen from `camera` (world metres): the oldest frame's spheres leave.
        void BeginFrame(const glm::dvec3& camera);
        /// @brief A box (world metres) that moved this frame; give its place now and last frame as one box.
        void AddMoved(const glm::dvec3& boxMin, const glm::dvec3& boxMax);
        /// @brief The spheres of the last kFrames frames, merged (valid until the next BeginFrame or AddMoved).
        std::span<const MotionSphere> Spheres();
        /// @brief Spheres dropped (far from the camera, when merging would grow one past kMaxMergedRadius) since Clear.
        uint64_t Dropped() const { return m_Dropped; }
        void Clear();

    private:
        std::vector<MotionSphere> m_Frames[kFrames];
        uint32_t m_Head = 0;
        std::vector<MotionSphere> m_Merged;
        glm::dvec3 m_Camera{0.0};
        uint64_t m_Dropped = 0;
        bool m_Dirty = true;
    };

    /// @brief The smallest sphere holding both `a` and `b`.
    MotionSphere MergeSpheres(const MotionSphere& a, const MotionSphere& b);

    /// @brief At most this many (light, motion sphere) pairs reach the lighting pass (FrameUniforms::motionPairs).
    inline constexpr uint32_t kMaxMotionPairs = 32;

    /**
     * @brief The (light, sphere) pairs whose shadow can change: the sphere meets the light's range. `lights` are the
     * shadowed lights in the lighting pass's order (render space); `spheres` in render space (centre, radius). `out`
     * gets `light | sphere << 8`, by sphere then by light; at most kMaxMotionPairs (the rest are dropped). Returns the
     * pairs that met, kept or not.
     */
    uint32_t PairMotionWithLights(std::span<const glm::vec4> spheres, std::span<const GpuLight> lights, std::vector<int32_t>& out);

    /// @brief One chunk of a dynamic voxel object to draw this frame.
    struct InstanceDesc {
        glm::mat4 localToWorld{1.0f};            ///< Chunk-local voxel units -> world metres.
        glm::mat4 prevLocalToWorld{1.0f};        ///< The same transform as rendered last frame.
        uint32_t slot = 0;                       ///< Chunk slot in the ChunkStore.
        glm::ivec3 boundsMin{0};                 ///< Tight voxel bounds inside the chunk, [min, max).
        glm::ivec3 boundsMax{32};
        voxel::PaletteId palette = 0;
    };

    /// @brief A lamp that glows through the water around the camera (water.md): composite's closed-form glow.
    struct WaterGlow {
        glm::dvec3 position{0.0};
        glm::vec3 radiance{0.0f};                ///< colour x intensity x the share of it the camera sees
        float radius = 8.0f;
    };
    inline constexpr uint32_t kMaxWaterGlows = 8;
    /// @brief The lamps (no effect lights) nearest to `camera` of those whose sphere comes within `reach` metres of it:
    /// at most kMaxWaterGlows indices into `lights`, nearest first (ties by index). Deterministic.
    void SelectWaterGlows(std::span<const PointLight> lights, const glm::dvec3& camera, float reach, std::vector<uint32_t>& out);

    /// @brief The near plane's corners reach this far from the eye (metres): a surface farther away is never cut by it.
    float NearPlaneReach(const Camera& camera, float aspect);

    /// @brief Everything the renderer needs to draw one frame. All pointers must stay valid during RenderFrame().
    struct FrameInput {
        Camera camera;
        voxel::CameraWater water;                ///< voxel::CameraWaterTracker's answer for `camera` (liquid 0: in air)
        std::span<const WaterGlow> waterGlows;   ///< at most kMaxWaterGlows are drawn, and only in a liquid
        SunLight sun;
        SkySettings sky;
        FogSettings fog;

        const voxel::World* world = nullptr;                 ///< May be null (objects only).
        voxel::ChunkStore* store = nullptr;                  ///< Required: source of chunk data; dirty slots are consumed.
        const voxel::MaterialLibrary* materials = nullptr;   ///< Required.

        std::span<const InstanceDesc> instances;
        std::span<const PointLight> lights;
        /// Particles relative to the render origin (see ParticleSystem::BuildRenderData and Renderer::RenderOrigin).
        std::span<const fx::GpuParticle> particles;
        /// Blast-dust puffs relative to the render origin (fx::FogPuffs::Build), at most fx::FogPuffs::kSlots. May be empty.
        std::span<const fx::GpuFogPuff> fogPuffs;
        /// HUD quads in output pixels (HudCanvas::Quads), drawn in order after tone mapping and
        /// before the ImGui layer. May be empty.
        std::span<const HudQuad> hud;
        /// The map image the HUD's map quads read (u_Map, docs/design/map.md); null: an empty map (width 0).
        const voxel::MapImage* map = nullptr;
        /// The land's ground colour map (u_LandTint, docs/design/land-detail.md), uploaded once per pointer; null: none.
        const voxel::LandTint* landTint = nullptr;
        /// Darkens the tone-mapped image under the HUD (0 = unchanged, 1 = black), e.g. behind a
        /// menu. Free: the present pass applies it while it writes every pixel anyway.
        float hudDim = 0.0f;
        /// The edge (HudCanvas::Vignette): x strength, yz direction, w direction share. Free, as hudDim.
        glm::vec4 hudVignette{0.0f};
        glm::vec3 hudVignetteColour{0.5f, 0.02f, 0.01f};   ///< HudCanvas::VignetteColour
        /// The session's play bounds in world metres: (min x, min z, max x, max z). max <= min: none (offline).
        glm::dvec4 playBounds{0.0};

        double time = 0.0;          ///< Seconds since start.
        float deltaTime = 0.016f;
    };
}
