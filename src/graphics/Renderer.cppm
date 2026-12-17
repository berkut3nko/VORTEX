module;

#include <vulkan/vulkan.h>
#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

export module vortex.graphics:renderer;

import vortex.voxel;
import :device;
import :window;
import :ui;
import :frame;
import :swapchain;

export namespace vortex::graphics {

    /// @brief Fog detail (fog.md "Quality presets"). Off draws today's composite.frag (offline only); Low, Medium and
    /// High draw composite_fog.frag and do not differ yet (stage 1).
    enum class FogPreset : uint8_t { Off = 0, Low = 1, Medium = 2, High = 3 };

    /// @brief "off", "low", "medium", "high"; false for any other name (`out` unchanged).
    bool ParseFogPreset(std::string_view name, FogPreset& out);
    const char* FogPresetName(FogPreset preset);

    struct RenderSettings {
        float renderScale = 0.6f;            ///< Internal resolution as a fraction of the output (0.25 .. 2; above 1 supersampled).
        /// Windowed only: FIFO_RELAXED (FIFO where the surface lacks it) by default; `Immediate` (IMMEDIATE, else
        /// MAILBOX, else FIFO) is `--no-vsync`, for measuring (perf.md P1). A change recreates the swapchain.
        PresentPreference present = PresentPreference::FifoRelaxed;
        bool taa = true;
        bool sunShadows = true;
        bool ambientOcclusion = true;
        bool emissiveLighting = true;        ///< Emissive voxels light their surroundings.
        bool lightShadows = true;            ///< Point light shadows.
        bool fog = true;
        /// fog.md stage 1: the composite variant (Off: composite.frag, the look before the fog stages) and whether the
        /// sun lobe, the ground mist and the puffs are drawn. A session never runs Off (the game turns it into Low).
        FogPreset fogPreset = FogPreset::Low;
        /// Fade surfaces to the sky colour over the last 15 % of the world's horizontal view
        /// radius (voxel::World::ViewRadius), so the edge of the loaded window is never a cut.
        bool edgeFog = true;
        /// ambient.md "Rendering": the detailed sky (two cloud octaves). Off is the cheap path (one octave), for the
        /// UHD 620; the game turns it on with the fog presets medium and high or `--sky high`.
        bool skyDetail = false;
        /// water.md: shallow water shows its bed, tinted by the depth of water over it (the G-buffer pass probes the
        /// column under each water pixel). Off is the cheap path (`--no-water-depth`): opaque water, the look before it.
        bool waterDepth = true;
        /// land-detail.md: the world's natural ground takes the ground colour map's gradients. Off is the cheap path
        /// (`--no-land-tint`): every ground voxel shows its material's one colour.
        bool landTint = true;
        bool playBounds = true;              ///< Draw the session's play bounds (the curtain, composite pass; [wp-5]).
        bool spatialFilter = true;
        bool checkerboardLighting = true;    ///< Trace lighting rays for half of the pixels each frame.
        float ambientDistance = 6.0f;        ///< Length of ambient occlusion rays in metres.
        float ambientIntensity = 1.0f;
        float emissiveScale = 1.0f;
        float exposure = 1.0f;
        /// exposure.md "The light floor": the luminance (linear, before exposure) of the cool irradiance every lit surface
        /// gets in composite and the particles, under cover too; 0 = none (`--light-floor`).
        float lightFloor = 0.05f;
        /// The settings' Dark brightness (0.5 .. 2): multiplies lightFloor.
        float darkBrightness = 1.0f;
        /// exposure.md "Eye adaptation" ([eye-2]): run the luma pass and read it back (LumaReadback); the engine follows it.
        /// Off (the default, every headless run without `--eye-adaptation`): no pass, no cost.
        bool eyeAdaptation = false;
        float lightingHistory = 24.0f;       ///< Frames of temporal accumulation for the lighting buffer.
        /// Frames of lighting history kept where an object moved in the last frames (its shadows, its occlusion, its
        /// surface; MotionVolumes, perf.md "Lighting history"); 0 = off, every pixel keeps lightingHistory.
        float motionHistory = 3.0f;
        DebugView debugView = DebugView::None;
        /// render-style.md: a look prototype (`--style N`; 0 = the look as it is, 1 Ledger, 2 Chisel, 3 Slack).
        int stylePrototype = 0;
        uint32_t maxChunkUploadsPerFrame = 128;
        /// Shadowed point lights the lighting pass loops over at most (SelectShadowedLights; `--max-lights N`, perf.md).
        uint32_t maxLights = kMaxShadowedLights;
        /// Distance budgets (lod.md "Distance budgets", perf.md L1); each off value is the look before them.
        /// Beyond this distance (m) a settled lighting pixel traces every 4th frame instead of every 2nd; 0 = off.
        float farPeriodDistance = 30.0f;
        /// D (m): ambient occlusion, emissive light and point-light shadows fade out from 0.6 D and are not traced
        /// beyond D (the surface counts as unoccluded and lit by every light in range); 0 = off.
        float detailDistance = 50.0f;
        bool shadowCasterBudget = true;      ///< Only instances within 15 m or at least 3 px wide cast shadows (the BVH prefix).
        bool subPixelCulling = true;         ///< Instances under half a pixel wide are not drawn.
    };

    /// @brief GPU time of one render pass, in milliseconds (0 until the first results arrive).
    struct PassTiming {
        std::string name;
        float milliseconds = 0.0f;
    };

    struct RenderStats {
        glm::uvec2 renderSize{0};
        glm::uvec2 outputSize{0};
        uint32_t instancesTotal = 0;
        uint32_t instancesDrawn = 0;         ///< After frustum and sub-pixel culling.
        uint32_t instancesUploaded = 0;      ///< Valid instances sent to the GPU (a slot uploaded, a usable transform).
        uint32_t instancesCasting = 0;       ///< Of those, in the shadow BVH (RenderSettings::shadowCasterBudget).
        uint32_t instancesSubPixel = 0;      ///< In the frustum but under half a pixel wide: not drawn.
        uint32_t motionSpheres = 0;          ///< MotionVolumes spheres sent to the lighting pass
        uint32_t motionPairs = 0;            ///< (light, sphere) pairs that met (at most kMaxMotionPairs are sent)
        uint32_t chunkUploads = 0;           ///< Chunks copied to the GPU this frame.
        uint32_t chunkUploadsPending = 0;
        uint32_t gridBytesUploaded = 0;      ///< Grid words copied to the GPU this frame (dirty 4 KiB pages).
        uint32_t mapBytesUploaded = 0;       ///< Map image bytes copied to the GPU this frame (stale 4 KiB pages, docs/design/map.md).
        uint32_t blockBytesUploaded = 0;     ///< Id blocks of chunks whose occupancy kept (a fire's stage changes) copied this frame.
        uint32_t sceneLights = 0;            ///< Shadowed lights in the frame input.
        uint32_t lights = 0;                 ///< Shadowed lights the lighting pass loops over (SelectShadowedLights).
        uint32_t effectLights = 0;           ///< Effect lights after the merge (composite pass).
        uint32_t particles = 0;
        uint32_t hudQuads = 0;               ///< HUD quads drawn this frame.
        uint32_t fogPuffs = 0;               ///< Blast-dust puffs uploaded this frame (on screen, fog.md stage 1).
        uint64_t gpuMemoryBytes = 0;         ///< Buffers + images owned by the renderer.
        uint64_t frameIndex = 0;
        float fenceWaitMs = 0.0f;            ///< CPU wait for this frame slot's fence (0 for a skipped frame).
        uint64_t timingSerial = 0;           ///< +1 each time CollectTimings read new pass times
        /// exposure.md: the mean display value (Rec. 709 weights over the sRGB bytes, 0..1) of the last screenshot; -1 before
        /// the first. The HUD is part of the screenshot: the dark views' checks run with `--no-hud`.
        float screenshotMean = -1.0f;
        float exposure = 0.0f;               ///< The exposure of the last frame (present.frag's `ambientParams.w`).
        float lightFloor = 0.0f;             ///< The light floor's luminance of the last frame (exposure.md).
        std::vector<PassTiming> passes;
    };

    /**
     * @brief The frame renderer: G-buffer by ray marching, ray traced lighting, temporal
     * accumulation, particles, TAA, tone mapping, UI. See docs/ARCHITECTURE.md ("Rendering").
     *
     * Windowed mode presents to the swapchain; headless mode (no window) renders into an
     * offscreen backbuffer, which is what automated runs and screenshots use.
     */
    class Renderer {
    public:
        Renderer();
        ~Renderer();
        Renderer(const Renderer&) = delete;
        Renderer& operator=(const Renderer&) = delete;

        /**
         * @param window nullptr = headless; then width / height give the backbuffer size.
         * @param chunkCapacity Number of chunk slots mirrored on the GPU (ChunkStore::Capacity()).
         */
        bool Initialize(Device& device, Window* window, uint32_t width, uint32_t height,
                        uint32_t chunkCapacity, const RenderSettings& settings);
        void Shutdown();
        bool IsInitialized() const;

        RenderSettings& Settings();
        const RenderStats& Stats() const;

        /// @brief UI drawn on top of the frame (optional). Not owned.
        void SetUiLayer(UiLayer* ui);

        /**
         * @brief Renders and presents one frame.
         * @return false if the frame was skipped (window minimised, swapchain being recreated).
         */
        bool RenderFrame(const FrameInput& input);

        /// @brief Saves the next presented frame as a PNG (blocks until the file is written).
        void RequestScreenshot(const std::filesystem::path& file);
        /// @brief exposure.md [eye-2]: the last luma measure read back (fx::kLumaWidth x fx::kLumaHeight log2 luminance,
        /// row-major, top row first), empty before the first; `serial` grows by one with each new measure.
        std::span<const float> LumaReadback(uint64_t& serial) const;
        /// @brief Reloads SPIR-V from disk and rebuilds every pipeline. Keeps the old ones if anything fails.
        bool ReloadShaders();

        /// @brief The present mode in use: "headless" (no swapchain), else PresentModeName of the swapchain's mode.
        const char* PresentModeLabel() const;

        VkFormat BackbufferFormat() const;
        uint32_t BackbufferImageCount() const;
        glm::uvec2 OutputSize() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_Impl;
    };
}
