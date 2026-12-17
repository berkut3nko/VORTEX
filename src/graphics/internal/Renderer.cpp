module;

#include <vulkan/vulkan.h>
#include <vk_mem_alloc.h>
#include <glm/glm.hpp>
#include <glm/gtc/packing.hpp>
#include <glm/gtc/matrix_transform.hpp>

// Declarations only: the implementation is compiled once, in the voxel module (MeshImport.cpp).
#include "stb_image_write.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <limits>
#include <memory>
#include <numeric>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <unordered_set>
#include <utility>
#include <vector>

module vortex.graphics;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.fx;

namespace vortex::graphics {

    namespace {

        // -------------------------------------------------------------------------------------
        //  Constants
        // -------------------------------------------------------------------------------------
        constexpr uint32_t kFramesInFlight = 2;
        constexpr uint32_t kMaxLights = 256;
        constexpr uint32_t kTaaJitterFrames = 8;
        constexpr float kTaaHistoryWeight = 0.9f;
        /// A moved instance whose box jumped further than this since the last frame (metres) marks only its new place
        /// (MotionVolumes): a teleport, or a previous pose that was never set, would mark everything in between.
        constexpr float kMotionJump = 2.0f;
        // lod.md "Distance budgets": AO, emissive light and point-light shadows fade out from this fraction of
        // RenderSettings::detailDistance on.
        constexpr float kDetailFadeStart = 0.6f;
        /// render-style.md: the look prototypes' sun, sky, fog and exposure (temporary; `--style`). By day only where the
        /// value is an exposure: the night keeps its measured brightness.
        void ApplyStylePrototype(int style, FrameUniforms& u) {
            const auto luminance = [](const glm::vec4& c) { return 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z; };
            const auto tint = [&](glm::vec4& c, glm::vec3 toward, float share) {
                const float l = luminance(c);
                const float tl = 0.2126f * toward.x + 0.7152f * toward.y + 0.0722f * toward.z;
                const glm::vec3 mixed = glm::mix(glm::vec3(c), toward * (l / tl), share);
                c = glm::vec4(mixed, c.w);
            };
            const float day = glm::smoothstep(0.2f, 2.0f, luminance(u.sunRadiance));
            float exposure = 1.0f;
            if (style == 1) {          // Ledger: a paper-warm distance under a pale sky; the night stays blue
                const float w = 0.15f + 0.85f * day;
                tint(u.fogColor, glm::vec3(0.95f, 0.90f, 0.78f), 0.5f * w);
                tint(u.skyHorizon, glm::vec3(0.95f, 0.90f, 0.78f), 0.4f * w);
                tint(u.skyZenith, glm::vec3(0.50f, 0.62f, 0.74f), 0.3f * w);
                const float lift = 1.0f + 0.12f * day;
                u.fogColor = glm::vec4(glm::vec3(u.fogColor) * lift, u.fogColor.w);
                u.skyHorizon *= lift;
                u.sunRadiance *= glm::vec4(1.0f, 0.97f, 0.90f, 1.0f);
                exposure = 0.72f;
            } else if (style == 2) {   // Chisel: a warm sun against a deep, cool sky
                u.sunRadiance *= glm::vec4(1.12f, 1.02f, 0.86f, 1.0f);
                tint(u.skyZenith, glm::vec3(0.10f, 0.26f, 0.72f), 0.5f);
                tint(u.skyHorizon, glm::vec3(0.45f, 0.62f, 0.90f), 0.35f);
                tint(u.fogColor, glm::vec3(0.45f, 0.62f, 0.90f), 0.35f);
                exposure = 0.60f;
            } else if (style == 3) {   // Slack: a pale steel sky; colour belongs to what is loose
                const float w = 0.4f + 0.6f * day;
                tint(u.skyZenith, glm::vec3(0.50f, 0.56f, 0.66f), 0.6f * w);
                tint(u.skyHorizon, glm::vec3(0.78f, 0.80f, 0.82f), 0.6f * w);
                tint(u.fogColor, glm::vec3(0.78f, 0.80f, 0.82f), 0.6f * w);
                exposure = 0.72f;
            }
            u.ambientParams.w *= glm::mix(1.0f, exposure, day);
        }
        constexpr double kCloudPeriod = 716800.0;   // m: 1024 cells of 700 m, composite.glsl VX_CLOUD_PERIOD
        /// exposure.md "The light floor": a desaturated blue-grey, scaled to luminance 1 so RenderSettings::lightFloor is
        /// the floor's luminance (0.55, 0.62, 0.80 / 0.6177).
        constexpr glm::vec3 kLightFloorColor(0.8904f, 1.0037f, 1.2951f);

        constexpr VkFormat kMaterialFormat = VK_FORMAT_R32_UINT;
        constexpr VkFormat kNormalFormat = VK_FORMAT_A2B10G10R10_UNORM_PACK32;
        constexpr VkFormat kVelocityFormat = VK_FORMAT_R16G16_SFLOAT;
        constexpr VkFormat kDepthFormat = VK_FORMAT_D32_SFLOAT;
        constexpr VkFormat kHdrFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
        constexpr VkFormat kCountFormat = VK_FORMAT_R8_UNORM;
        constexpr VkFormat kHeadlessFormat = VK_FORMAT_R8G8B8A8_UNORM;
        /// exposure.md "Eye adaptation": the luma target, fx::kLumaWidth x fx::kLumaHeight log2 luminance, read back every frame.
        constexpr VkFormat kLumaFormat = VK_FORMAT_R16_SFLOAT;
        constexpr VkExtent2D kLumaExtent{static_cast<uint32_t>(fx::kLumaWidth), static_cast<uint32_t>(fx::kLumaHeight)};
        constexpr VkDeviceSize kLumaBytes = static_cast<VkDeviceSize>(fx::kLumaWidth) * fx::kLumaHeight * 2;

        constexpr VkDeviceSize kOccBytes = sizeof(voxel::ChunkOccupancy);                       // 1042 words per slot
        constexpr VkDeviceSize kIdBytes = static_cast<VkDeviceSize>(voxel::kChunkVolume);       // 8192 words per slot
        constexpr VkDeviceSize kLiquidBytes = sizeof(voxel::LiquidMasks);                       // 36 words per slot
        constexpr VkDeviceSize kChunkBytes = kOccBytes + kIdBytes + kLiquidBytes;
        constexpr VkDeviceSize kStagingBytes = 8u * 1024u * 1024u;
        constexpr VkDeviceSize kMinGridBytes = 64;                                              // never bind a zero-sized buffer
        constexpr size_t kMinMapWords = voxel::kMapTexelWord + 1;                                // no map: width 0
        constexpr size_t kMapPagesPerFrame = 64;                                                 // 256 KiB of map a frame

        // Present, Hud and Imgui are three intervals inside the one rendering scope of the backbuffer.
        // Upload is the chunk / grid / material copies of SyncVoxelData at the start of the frame (perf.md M0).
        // Luma ([eye-2]) runs after TAA when eye adaptation is on; it is last in the list so the older passes keep their places.
        enum class Pass : uint32_t { GBuffer, Lighting, Composite, Particles, Taa, Present, Hud, Imgui, Upload, Luma, Count };
        constexpr uint32_t kPassCount = static_cast<uint32_t>(Pass::Count);
        constexpr uint32_t kQueryCount = kPassCount * 2;
        constexpr std::array<const char*, kPassCount> kPassNames = {"gbuffer", "lighting", "composite", "particles",
                                                                    "taa",     "present",  "hud",       "imgui",
                                                                    "upload",  "luma"};

        enum class PipelineId : size_t {
            GBufferWorld, GBufferObjectFront, GBufferObjectInside, Lighting, Composite, CompositeFog,
            GBufferWorldWater, LightingWater, CompositeWater,   // water.md: a camera under water
            Particles, Taa, Present, Hud, Luma, Count
        };
        constexpr size_t kPipelineCount = static_cast<size_t>(PipelineId::Count);

        // -------------------------------------------------------------------------------------
        //  Small helpers
        // -------------------------------------------------------------------------------------
        VkClearValue ClearFloat(float r, float g, float b, float a) {
            VkClearValue value{};
            value.color.float32[0] = r;
            value.color.float32[1] = g;
            value.color.float32[2] = b;
            value.color.float32[3] = a;
            return value;
        }

        VkClearValue ClearUint(uint32_t v) {
            VkClearValue value{};
            value.color.uint32[0] = v;
            value.color.uint32[1] = v;
            value.color.uint32[2] = v;
            value.color.uint32[3] = v;
            return value;
        }

        VkClearValue ClearDepth(float depth) {
            VkClearValue value{};
            value.depthStencil.depth = depth;
            value.depthStencil.stencil = 0;
            return value;
        }

        const VkClearValue kClearZero = ClearFloat(0.0f, 0.0f, 0.0f, 0.0f);
        const VkClearValue kClearNormal = ClearFloat(0.5f, 0.5f, 1.0f, 0.0f);

        VkRenderingAttachmentInfo Attachment(VkImageView view, VkImageLayout layout, VkAttachmentLoadOp load,
                                             VkAttachmentStoreOp store, const VkClearValue& clear) {
            VkRenderingAttachmentInfo info{};
            info.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
            info.imageView = view;
            info.imageLayout = layout;
            info.resolveMode = VK_RESOLVE_MODE_NONE;
            info.loadOp = load;
            info.storeOp = store;
            info.clearValue = clear;
            return info;
        }

        VkRenderingAttachmentInfo ColorClear(const Image& image, const VkClearValue& clear) {
            return Attachment(image.view, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ATTACHMENT_LOAD_OP_CLEAR,
                              VK_ATTACHMENT_STORE_OP_STORE, clear);
        }

        void BeginRendering(VkCommandBuffer cmd, VkExtent2D extent, std::span<const VkRenderingAttachmentInfo> colors,
                            const VkRenderingAttachmentInfo* depth) {
            VkRenderingInfo info{};
            info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
            info.renderArea.offset = VkOffset2D{0, 0};
            info.renderArea.extent = extent;
            info.layerCount = 1;
            info.colorAttachmentCount = static_cast<uint32_t>(colors.size());
            info.pColorAttachments = colors.empty() ? nullptr : colors.data();
            info.pDepthAttachment = depth;
            vkCmdBeginRendering(cmd, &info);
        }

        void SetViewportScissor(VkCommandBuffer cmd, VkExtent2D extent) {
            VkViewport viewport{};
            viewport.x = 0.0f;
            viewport.y = 0.0f;
            viewport.width = static_cast<float>(extent.width);
            viewport.height = static_cast<float>(extent.height);
            viewport.minDepth = 0.0f;
            viewport.maxDepth = 1.0f;
            vkCmdSetViewport(cmd, 0, 1, &viewport);
            const VkRect2D scissor{VkOffset2D{0, 0}, extent};
            vkCmdSetScissor(cmd, 0, 1, &scissor);
        }

        /// Orders buffer writes by transfer commands against shader reads of the same buffers.
        void TransferBarrier(VkCommandBuffer cmd, bool beforeCopies) {
            const VkPipelineStageFlags2 shaderStages = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            VkMemoryBarrier2 barrier{};
            barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
            if (beforeCopies) {
                barrier.srcStageMask = shaderStages;
                barrier.srcAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
                barrier.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
                barrier.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            } else {
                barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
                barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                barrier.dstStageMask = shaderStages;
                barrier.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
            }
            VkDependencyInfo dependency{};
            dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dependency.memoryBarrierCount = 1;
            dependency.pMemoryBarriers = &barrier;
            vkCmdPipelineBarrier2(cmd, &dependency);
        }

        VkDeviceSize BytesPerPixel(VkFormat format) {
            switch (format) {
                case VK_FORMAT_R8_UNORM: return 1;
                case VK_FORMAT_R16_SFLOAT: return 2;
                case VK_FORMAT_R16G16B16A16_SFLOAT: return 8;
                default: return 4;
            }
        }

        /// Moves the translation of a world-space transform into render space (double precision subtraction).
        glm::mat4 Rebase(const glm::mat4& localToWorld, const glm::dvec3& origin) {
            glm::mat4 out = localToWorld;
            const glm::dvec3 translation = glm::dvec3(glm::vec3(localToWorld[3])) - origin;
            out[3] = glm::vec4(glm::vec3(translation), localToWorld[3].w);
            return out;
        }

        Camera SanitizeCamera(Camera camera) {
            camera.fovY = std::isfinite(camera.fovY) ? std::clamp(camera.fovY, 0.01f, 3.0f) : 1.0472f;
            camera.nearPlane = std::isfinite(camera.nearPlane) ? std::max(camera.nearPlane, 1.0e-4f) : 0.05f;
            return camera;
        }

        /// Reverse-Z view-projection of `camera` expressed relative to `origin`, with a clip-space jitter.
        glm::mat4 ViewProjection(const Camera& camera, const glm::dvec3& origin, float aspect, const glm::vec2& jitter) {
            const glm::vec3 position = glm::vec3(camera.position - origin);
            const glm::mat4 view = glm::lookAt(position, position + camera.Forward(), camera.Up());
            glm::mat4 projection = math::PerspectiveReverseZ(camera.fovY, aspect, camera.nearPlane);
            projection[2][0] = -jitter.x;
            projection[2][1] = -jitter.y;
            return projection * view;
        }

        std::array<PipelineDesc, kPipelineCount> MakePipelineDescs(VkFormat backbufferFormat) {
            const std::vector<VkFormat> gbufferFormats = {kMaterialFormat, kNormalFormat, kVelocityFormat};
            std::array<PipelineDesc, kPipelineCount> descs;

            auto fullscreen = [&descs](PipelineId id, const char* name, const char* fragment, std::vector<VkFormat> formats) -> PipelineDesc& {
                PipelineDesc& desc = descs[static_cast<size_t>(id)];
                desc.name = name;
                desc.vertexShader = "fullscreen.vert.spv";
                desc.fragmentShader = fragment;
                desc.colorFormats = std::move(formats);
                desc.cullMode = VK_CULL_MODE_NONE;
                return desc;
            };
            auto object = [&descs, &gbufferFormats](PipelineId id, const char* name, const char* fragment, VkCullModeFlags cull) {
                PipelineDesc& desc = descs[static_cast<size_t>(id)];
                desc.name = name;
                desc.vertexShader = "gbuffer_object.vert.spv";
                desc.fragmentShader = fragment;
                desc.colorFormats = gbufferFormats;
                desc.depthFormat = kDepthFormat;
                desc.depthTest = true;
                desc.depthWrite = true;
                desc.depthCompare = VK_COMPARE_OP_GREATER;
                desc.cullMode = cull;
                desc.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
            };

            for (const auto& [id, name, fragment] : {std::tuple{PipelineId::GBufferWorld, "gbuffer_world", "gbuffer_world.frag.spv"},
                                                     std::tuple{PipelineId::GBufferWorldWater, "gbuffer_world_water", "gbuffer_world_water.frag.spv"}}) {
                PipelineDesc& world = fullscreen(id, name, fragment, gbufferFormats);
                world.depthFormat = kDepthFormat;
                world.depthTest = true;
                world.depthWrite = true;
                world.depthCompare = VK_COMPARE_OP_GREATER;
            }

            object(PipelineId::GBufferObjectFront, "gbuffer_object_front", "gbuffer_object_front.frag.spv", VK_CULL_MODE_BACK_BIT);
            object(PipelineId::GBufferObjectInside, "gbuffer_object_inside", "gbuffer_object_inside.frag.spv", VK_CULL_MODE_FRONT_BIT);

            fullscreen(PipelineId::Lighting, "lighting", "lighting.frag.spv", {kHdrFormat, kCountFormat});
            fullscreen(PipelineId::Composite, "composite", "composite.frag.spv", {kHdrFormat});
            // fog.md stage 1: the same body with the fog terms; every fog preset but `off` draws with it.
            fullscreen(PipelineId::CompositeFog, "composite_fog", "composite_fog.frag.spv", {kHdrFormat});
            fullscreen(PipelineId::LightingWater, "lighting_water", "lighting_water.frag.spv", {kHdrFormat, kCountFormat});
            fullscreen(PipelineId::CompositeWater, "composite_water", "composite_water.frag.spv", {kHdrFormat});

            PipelineDesc& particles = descs[static_cast<size_t>(PipelineId::Particles)];
            particles.name = "particles";
            particles.vertexShader = "particles.vert.spv";
            particles.fragmentShader = "particles.frag.spv";
            particles.colorFormats = {kHdrFormat};
            particles.blend = {BlendMode::Premultiplied};
            particles.depthFormat = kDepthFormat;
            particles.depthTest = true;
            particles.depthWrite = false;
            particles.depthCompare = VK_COMPARE_OP_GREATER;
            particles.cullMode = VK_CULL_MODE_NONE;

            fullscreen(PipelineId::Taa, "taa", "taa.frag.spv", {kHdrFormat});
            fullscreen(PipelineId::Present, "present", "present.frag.spv", {backbufferFormat});
            fullscreen(PipelineId::Luma, "luma", "luma.frag.spv", {kLumaFormat});   // exposure.md [eye-2]

            PipelineDesc& hud = descs[static_cast<size_t>(PipelineId::Hud)];
            hud.name = "hud";
            hud.vertexShader = "hud.vert.spv";
            hud.fragmentShader = "hud.frag.spv";
            hud.colorFormats = {backbufferFormat};
            hud.blend = {BlendMode::Premultiplied};
            hud.cullMode = VK_CULL_MODE_NONE;
            return descs;
        }

        struct PipelineSet {
            std::array<Pipeline, kPipelineCount> pipelines;
        };

        /// A texture offered to a pipeline under the name its shader declares.
        struct TextureBinding {
            std::string_view name;
            VkImageView view = VK_NULL_HANDLE;
            VkSampler sampler = VK_NULL_HANDLE;
        };

        /// Everything owned by one frame in flight.
        struct FrameContext {
            VkCommandPool commandPool = VK_NULL_HANDLE;
            // Two submit batches a frame (perf.md P1): `offscreenCmd` (uploads, gbuffer .. TAA) waits for nothing,
            // `presentCmd` (present, HUD, ImGui, screenshot copy) waits for the acquired image. `cmd` is the one
            // being recorded; every pass records into it.
            VkCommandBuffer offscreenCmd = VK_NULL_HANDLE;
            VkCommandBuffer presentCmd = VK_NULL_HANDLE;
            VkCommandBuffer cmd = VK_NULL_HANDLE;
            VkFence fence = VK_NULL_HANDLE;
            VkSemaphore imageAcquired = VK_NULL_HANDLE;
            VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
            VkQueryPool queryPool = VK_NULL_HANDLE;
            bool queriesPending = false;       // timestamps of a submitted frame are waiting to be read

            Buffer uniforms;
            Buffer instances;
            Buffer bvh;
            Buffer drawList;
            Buffer lights;
            Buffer particles;
            Buffer hud;
            Buffer fogPuffs;
            Buffer staging;
            Buffer lumaReadback;               // exposure.md [eye-2]: the luma target's copy (host-visible)
            bool lumaPending = false;          // the submitted frame copied the luma target into lumaReadback
            DeletionQueue deletions;
        };

        struct RenderTargets {
            VkExtent2D render{0, 0};
            VkExtent2D output{0, 0};
            Image gMaterial;
            Image gVelocity;
            Image hdr;
            Image backbuffer;                  // headless only
            std::array<Image, 2> gNormal;
            std::array<Image, 2> depth;
            std::array<Image, 2> lighting;
            std::array<Image, 2> lightCount;
            std::array<Image, 2> taa;
            Image luma;                        // exposure.md [eye-2]: 24 x 14 log2 luminance
            bool valid = false;
            bool needsClear = true;            // ping-pong targets have undefined contents

            template <typename Fn>
            void ForEach(Fn&& fn) {
                fn(gMaterial);
                fn(gVelocity);
                fn(hdr);
                fn(backbuffer);
                fn(luma);
                for (int i = 0; i < 2; ++i) {
                    fn(gNormal[i]);
                    fn(depth[i]);
                    fn(lighting[i]);
                    fn(lightCount[i]);
                    fn(taa[i]);
                }
            }
        };

        /// GPU mirror of the chunk store, the world grid and the material table.
        struct VoxelGpu {
            uint32_t capacity = 0;             // chunk slots mirrored
            Buffer occ;
            Buffer ids;
            Buffer liquid;                     // voxel::LiquidMasks per slot, for maskLiquid
            uint8_t maskLiquid = 0;
            Buffer grid;
            Buffer materials;

            std::vector<uint8_t> uploaded;     // per slot: the GPU holds data for it
            std::vector<uint8_t> queued;       // per slot: it is in `pending`
            std::deque<uint32_t> pending;

            uint64_t gridWorld = 0;            // World::InstanceId() the GPU grid mirrors (0 = none)
            uint64_t gridRevision = 0;         // the world's GridRevision() the GPU grid mirrors
            size_t gridWords = 0;              // words of the world's grid the GPU buffer was written for
            bool gridStale = true;             // the whole grid must be written again
            std::vector<uint32_t> hiddenAt;    // per slot: grid word hidden because the slot was not uploaded (or ~0)
            std::vector<uint8_t> pageDirty;    // per grid page: an 'uploaded' flag of a slot in it flipped
            std::vector<VkBufferCopy> gridCopies;
            bool gridZeroed = false;           // the first entries are defined (used while there is no world)
            bool gridValid = false;            // this frame's GPU grid mirrors the input world

            const voxel::MaterialLibrary* materialSource = nullptr;
            uint64_t materialRevision = 0;

            std::vector<VkBufferCopy> occCopies;
            std::vector<VkBufferCopy> idCopies;
            std::vector<VkBufferCopy> liquidCopies;
        };

        /// GPU copy of the map image (u_Map, docs/design/map.md "Upload"): device-local, written by 4 KiB page.
        struct MapGpu {
            Buffer buffer;
            const voxel::MapImage* source = nullptr;   // the image mirrored; null: the zero map (width 0)
            size_t words = 0;
            std::vector<uint64_t> pages;               // per page: the revision on the GPU (0 = none)
            bool fill = false;                         // a new buffer: zero it before the first copies
            std::vector<VkBufferCopy> copies;
        };

        /// GPU copy of the ground colour map (u_LandTint, docs/design/land-detail.md): 1 x 1 and empty without a land.
        struct LandTintGpu {
            Image image;
            const voxel::LandTint* source = nullptr;   ///< only compared: the caller may have freed it
            glm::vec2 corner{0.0f}, size{0.0f};
            bool current = false;
        };

        /// Result of building the per-frame buffers.
        struct FrameData {
            uint32_t frontCount = 0;
            uint32_t insideCount = 0;
            uint32_t particleCount = 0;
            uint32_t hudCount = 0;
            bool drawWorld = false;
            bool underwater = false;           // water.md: the *_water pipelines draw this frame
        };
    }

    // =============================================================================================
    //  Renderer::Impl
    // =============================================================================================
    struct Renderer::Impl {
        Device* device = nullptr;
        Window* window = nullptr;
        UiLayer* ui = nullptr;
        bool initialized = false;
        bool headless = true;

        RenderSettings settings;
        RenderStats stats;

        // --- eye adaptation (exposure.md [eye-2]) ---
        std::vector<float> lumaTexels;             // the last measure read back (log2 luminance)
        uint64_t lumaSerial = 0;                   // +1 each time a measure arrives

        // --- presentation ---
        Swapchain swapchain;
        std::vector<VkSemaphore> renderFinished;   // one per swapchain image
        bool swapchainDirty = false;
        PresentPreference appliedPresent = PresentPreference::FifoRelaxed;
        VkFormat backbufferFormat = kHeadlessFormat;
        VkExtent2D outputExtent{0, 0};

        VkSampler nearestSampler = VK_NULL_HANDLE;
        VkSampler linearSampler = VK_NULL_HANDLE;

        std::array<FrameContext, kFramesInFlight> frames;
        uint32_t frameSlot = 0;

        RenderTargets targets;
        std::unique_ptr<PipelineSet> pipelines;
        VoxelGpu voxels;
        MapGpu mapGpu;
        LandTintGpu landTintGpu;

        // --- temporal state ---
        bool historyValid = false;
        uint32_t parity = 0;                       // index of the "current" ping-pong target
        Camera prevCamera;
        float prevAspect = 1.0f;
        glm::vec2 prevJitter{0.0f};
        uint64_t frameIndex = 0;

        // --- GPU timing ---
        bool timestampsSupported = false;
        uint64_t timestampMask = ~uint64_t{0};
        std::array<std::string, kPassCount> profilerNames;

        // --- screenshot ---
        bool screenshotRequested = false;
        std::filesystem::path screenshotPath;

        // --- scratch (kept to avoid per-frame allocations) ---
        std::vector<voxel::GpuInstance> gpuInstances;
        std::vector<math::AABB> instanceBounds;
        std::vector<uint32_t> casterOrder;               // OrderShadowCastersFirst
        std::vector<voxel::GpuInstance> orderedInstances;
        std::vector<math::AABB> orderedBounds;
        std::vector<voxel::GpuBvhNode> bvhNodes;
        std::vector<uint32_t> drawList;
        std::vector<uint32_t> insideList;
        std::vector<GpuLight> gpuLights;
        std::vector<uint32_t> lightOrder;
        std::vector<float> lightDistance;
        MotionVolumes motion;                 // where objects moved in the last frames (lighting.frag "Motion")
        std::vector<glm::vec4> motionSpheres;
        std::vector<int32_t> motionPairs;
        std::vector<fx::EffectLightIn> effectLightsIn;
        std::vector<fx::EffectLightIn> effectLightsOut;
        std::unordered_set<std::string> reported;

        // -----------------------------------------------------------------------------------------
        //  Utilities
        // -----------------------------------------------------------------------------------------
        bool ReportOnce(std::string key) { return reported.insert(std::move(key)).second; }

        const Pipeline& GetPipeline(PipelineId id) const { return pipelines->pipelines[static_cast<size_t>(id)]; }

        void Flush(const Buffer& buffer) const {
            if (buffer.allocation != VK_NULL_HANDLE) vmaFlushAllocation(device->Allocator(), buffer.allocation, 0, VK_WHOLE_SIZE);
        }

        void DeferDestroy(FrameContext& frame, const Buffer& buffer) {
            if (!buffer) return;
            Device* dev = device;
            Buffer old = buffer;
            frame.deletions.Push([dev, old]() mutable { DestroyBuffer(*dev, old); });
        }

        /**
         * Makes `buffer` at least `required` bytes (power-of-two growth). The old buffer goes to
         * the frame's deletion queue. Contents are not preserved. On failure the old buffer stays.
         */
        bool EnsureCapacity(FrameContext& frame, Buffer& buffer, VkDeviceSize required, VkBufferUsageFlags usage,
                            BufferKind kind, std::string_view name) {
            if (buffer && buffer.size >= required) return true;
            const VkDeviceSize newSize = std::bit_ceil(std::max<VkDeviceSize>(required, 64));
            Buffer grown = CreateBuffer(*device, newSize, usage, kind, name);
            if (!grown) {
                if (ReportOnce(std::format("grow/{}", name))) {
                    Log::Error("Renderer: could not grow buffer '{}' to {} bytes; its contents are truncated", name, newSize);
                }
                return false;
            }
            DeferDestroy(frame, buffer);
            buffer = grown;
            return true;
        }

        /// Writes an array into a per-frame storage buffer. Returns how many elements fit.
        template <typename T>
        uint32_t Upload(FrameContext& frame, Buffer& buffer, std::span<const T> data, std::string_view name) {
            if (data.empty()) return 0;
            size_t count = data.size();
            if (!EnsureCapacity(frame, buffer, data.size_bytes(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, BufferKind::CpuToGpu, name)) {
                count = std::min<size_t>(count, static_cast<size_t>(buffer.size / sizeof(T)));
            }
            if (count != 0) {
                std::memcpy(buffer.mapped, data.data(), count * sizeof(T));
                Flush(buffer);
            }
            return static_cast<uint32_t>(count);
        }

        VkExtent2D DesiredRenderExtent() const {
            float scale = settings.renderScale;
            if (!std::isfinite(scale)) scale = 1.0f;
            scale = std::clamp(scale, 0.25f, 2.0f);
            VkExtent2D extent;
            extent.width = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(static_cast<float>(outputExtent.width) * scale)));
            extent.height = std::max<uint32_t>(1u, static_cast<uint32_t>(std::lround(static_cast<float>(outputExtent.height) * scale)));
            return extent;
        }

        // -----------------------------------------------------------------------------------------
        //  Frame contexts
        // -----------------------------------------------------------------------------------------
        bool CreateSyncObjects(FrameContext& frame) {
            const VkDevice dev = device->Handle();
            VkFenceCreateInfo fenceInfo{};
            fenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
            fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            if (frame.fence == VK_NULL_HANDLE && vkCreateFence(dev, &fenceInfo, nullptr, &frame.fence) != VK_SUCCESS) return false;

            VkSemaphoreCreateInfo semaphoreInfo{};
            semaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            if (frame.imageAcquired == VK_NULL_HANDLE &&
                vkCreateSemaphore(dev, &semaphoreInfo, nullptr, &frame.imageAcquired) != VK_SUCCESS) return false;
            return true;
        }

        bool CreateFrames() {
            const VkDevice dev = device->Handle();
            for (uint32_t i = 0; i < kFramesInFlight; ++i) {
                FrameContext& frame = frames[i];

                VkCommandPoolCreateInfo poolInfo{};
                poolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
                poolInfo.queueFamilyIndex = device->GraphicsQueueFamily();
                if (vkCreateCommandPool(dev, &poolInfo, nullptr, &frame.commandPool) != VK_SUCCESS) return false;

                VkCommandBufferAllocateInfo allocInfo{};
                allocInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
                allocInfo.commandPool = frame.commandPool;
                allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
                allocInfo.commandBufferCount = 2;
                std::array<VkCommandBuffer, 2> buffers{};
                if (vkAllocateCommandBuffers(dev, &allocInfo, buffers.data()) != VK_SUCCESS) return false;
                frame.offscreenCmd = buffers[0];
                frame.presentCmd = buffers[1];

                if (!CreateSyncObjects(frame)) return false;

                // Nine pipelines bind one set each per frame; sized with generous headroom.
                const std::array<VkDescriptorPoolSize, 3> sizes = {
                    VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 32},
                    VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 160},
                    VkDescriptorPoolSize{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 96},
                };
                VkDescriptorPoolCreateInfo descriptorInfo{};
                descriptorInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
                descriptorInfo.maxSets = 32;
                descriptorInfo.poolSizeCount = static_cast<uint32_t>(sizes.size());
                descriptorInfo.pPoolSizes = sizes.data();
                if (vkCreateDescriptorPool(dev, &descriptorInfo, nullptr, &frame.descriptorPool) != VK_SUCCESS) return false;

                if (timestampsSupported) {
                    VkQueryPoolCreateInfo queryInfo{};
                    queryInfo.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
                    queryInfo.queryType = VK_QUERY_TYPE_TIMESTAMP;
                    queryInfo.queryCount = kQueryCount;
                    if (vkCreateQueryPool(dev, &queryInfo, nullptr, &frame.queryPool) != VK_SUCCESS) return false;
                }

                const VkBufferUsageFlags storage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
                frame.uniforms = CreateBuffer(*device, sizeof(FrameUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, BufferKind::CpuToGpu,
                                              std::format("Frame {} uniforms", i));
                frame.instances = CreateBuffer(*device, 64 * sizeof(voxel::GpuInstance), storage, BufferKind::CpuToGpu,
                                               std::format("Frame {} instances", i));
                frame.bvh = CreateBuffer(*device, 128 * sizeof(voxel::GpuBvhNode), storage, BufferKind::CpuToGpu,
                                         std::format("Frame {} bvh", i));
                frame.drawList = CreateBuffer(*device, 64 * sizeof(uint32_t), storage, BufferKind::CpuToGpu,
                                              std::format("Frame {} draw list", i));
                frame.lights = CreateBuffer(*device, 16 * sizeof(GpuLight), storage, BufferKind::CpuToGpu,
                                            std::format("Frame {} lights", i));
                frame.particles = CreateBuffer(*device, 256 * sizeof(fx::GpuParticle), storage, BufferKind::CpuToGpu,
                                               std::format("Frame {} particles", i));
                frame.hud = CreateBuffer(*device, 256 * sizeof(HudQuad), storage, BufferKind::CpuToGpu, std::format("Frame {} hud", i));
                frame.fogPuffs = CreateBuffer(*device, fx::FogPuffs::kSlots * sizeof(fx::GpuFogPuff), storage, BufferKind::CpuToGpu,
                                              std::format("Frame {} fog puffs", i));
                frame.staging = CreateBuffer(*device, kStagingBytes, 0, BufferKind::Staging, std::format("Frame {} staging", i));
                frame.lumaReadback = CreateBuffer(*device, kLumaBytes, 0, BufferKind::Readback, std::format("Frame {} luma readback", i));
                frame.lumaPending = false;
                if (!frame.uniforms || !frame.instances || !frame.bvh || !frame.drawList || !frame.lights || !frame.particles ||
                    !frame.hud || !frame.fogPuffs || !frame.staging || !frame.lumaReadback) {
                    return false;
                }
            }
            return true;
        }

        void DestroyFrames(bool deviceAlive) {
            const VkDevice dev = deviceAlive ? device->Handle() : VK_NULL_HANDLE;
            for (FrameContext& frame : frames) {
                frame.deletions.Flush();
                DestroyBuffer(*device, frame.lumaReadback);
                frame.lumaPending = false;
                DestroyBuffer(*device, frame.staging);
                DestroyBuffer(*device, frame.fogPuffs);
                DestroyBuffer(*device, frame.hud);
                DestroyBuffer(*device, frame.particles);
                DestroyBuffer(*device, frame.lights);
                DestroyBuffer(*device, frame.drawList);
                DestroyBuffer(*device, frame.bvh);
                DestroyBuffer(*device, frame.instances);
                DestroyBuffer(*device, frame.uniforms);
                if (dev != VK_NULL_HANDLE) {
                    if (frame.queryPool != VK_NULL_HANDLE) vkDestroyQueryPool(dev, frame.queryPool, nullptr);
                    if (frame.descriptorPool != VK_NULL_HANDLE) vkDestroyDescriptorPool(dev, frame.descriptorPool, nullptr);
                    if (frame.imageAcquired != VK_NULL_HANDLE) vkDestroySemaphore(dev, frame.imageAcquired, nullptr);
                    if (frame.fence != VK_NULL_HANDLE) vkDestroyFence(dev, frame.fence, nullptr);
                    if (frame.commandPool != VK_NULL_HANDLE) vkDestroyCommandPool(dev, frame.commandPool, nullptr);   // frees cmd
                }
                frame.queryPool = VK_NULL_HANDLE;
                frame.descriptorPool = VK_NULL_HANDLE;
                frame.imageAcquired = VK_NULL_HANDLE;
                frame.fence = VK_NULL_HANDLE;
                frame.commandPool = VK_NULL_HANDLE;
                frame.cmd = VK_NULL_HANDLE;
                frame.offscreenCmd = VK_NULL_HANDLE;
                frame.presentCmd = VK_NULL_HANDLE;
                frame.queriesPending = false;
            }
        }

        void DetectTimestampSupport() {
            timestampsSupported = false;
            uint32_t count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(device->Physical(), &count, nullptr);
            std::vector<VkQueueFamilyProperties> families(count);
            if (count != 0) vkGetPhysicalDeviceQueueFamilyProperties(device->Physical(), &count, families.data());
            const uint32_t family = device->GraphicsQueueFamily();
            if (family >= count) return;
            const uint32_t bits = families[family].timestampValidBits;
            if (bits == 0 || !(device->TimestampPeriod() > 0.0f)) return;
            timestampMask = bits >= 64 ? ~uint64_t{0} : ((uint64_t{1} << bits) - 1);
            timestampsSupported = true;
        }

        /// Reads the timestamps this frame slot recorded the last time it was submitted.
        void CollectTimings(FrameContext& frame) {
            if (frame.queryPool == VK_NULL_HANDLE || !frame.queriesPending) return;
            frame.queriesPending = false;
            std::array<uint64_t, kQueryCount> ticks{};
            const VkResult result = vkGetQueryPoolResults(device->Handle(), frame.queryPool, 0, kQueryCount, sizeof(ticks),
                                                          ticks.data(), sizeof(uint64_t), VK_QUERY_RESULT_64_BIT);
            if (result != VK_SUCCESS) return;
            const double nsPerTick = static_cast<double>(device->TimestampPeriod());
            for (uint32_t i = 0; i < kPassCount; ++i) {
                const uint64_t delta = (ticks[i * 2 + 1] - ticks[i * 2]) & timestampMask;
                const float ms = static_cast<float>(static_cast<double>(delta) * nsPerTick * 1.0e-6);
                stats.passes[i].milliseconds = ms;
                Profiler::AddSample(profilerNames[i], ms);
            }
            ++stats.timingSerial;
        }

        void BeginPass(FrameContext& frame, Pass pass) {
            if (frame.queryPool == VK_NULL_HANDLE) return;
            vkCmdWriteTimestamp(frame.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, frame.queryPool, static_cast<uint32_t>(pass) * 2);
        }

        void EndPass(FrameContext& frame, Pass pass) {
            if (frame.queryPool == VK_NULL_HANDLE) return;
            vkCmdWriteTimestamp(frame.cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, frame.queryPool, static_cast<uint32_t>(pass) * 2 + 1);
        }

        // -----------------------------------------------------------------------------------------
        //  Render targets
        // -----------------------------------------------------------------------------------------
        void DestroyTargets() {
            targets.ForEach([this](Image& image) { DestroyImage(*device, image); });
            targets.valid = false;
            targets.needsClear = true;
            targets.render = VkExtent2D{0, 0};
            targets.output = VkExtent2D{0, 0};
        }

        /// (Re)creates every render target for the current output size. The device must be idle.
        bool RecreateTargets() {
            DestroyTargets();
            historyValid = false;
            parity = 0;
            if (outputExtent.width == 0 || outputExtent.height == 0) return false;

            const VkExtent2D render = DesiredRenderExtent();
            const VkImageUsageFlags color = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
            const VkImageUsageFlags depth = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

            targets.gMaterial = CreateImage2D(*device, kMaterialFormat, render, color, "gMaterial");
            targets.gVelocity = CreateImage2D(*device, kVelocityFormat, render, color, "gVelocity");
            targets.hdr = CreateImage2D(*device, kHdrFormat, render, color, "hdr");
            for (int i = 0; i < 2; ++i) {
                targets.gNormal[i] = CreateImage2D(*device, kNormalFormat, render, color, std::format("gNormal[{}]", i));
                targets.depth[i] = CreateImage2D(*device, kDepthFormat, render, depth, std::format("depth[{}]", i));
                targets.lighting[i] = CreateImage2D(*device, kHdrFormat, render, color, std::format("lighting[{}]", i));
                targets.lightCount[i] = CreateImage2D(*device, kCountFormat, render, color, std::format("lightCount[{}]", i));
                targets.taa[i] = CreateImage2D(*device, kHdrFormat, render, color, std::format("taa[{}]", i));
            }
            targets.luma = CreateImage2D(*device, kLumaFormat, kLumaExtent, color | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, "luma");
            bool ok = targets.gMaterial && targets.gVelocity && targets.hdr && targets.luma;
            for (int i = 0; i < 2; ++i) {
                ok = ok && targets.gNormal[i] && targets.depth[i] && targets.lighting[i] && targets.lightCount[i] && targets.taa[i];
            }
            if (headless) {
                targets.backbuffer = CreateImage2D(*device, kHeadlessFormat, outputExtent,
                                                   VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, "backbuffer");
                ok = ok && targets.backbuffer;
            }
            if (!ok) {
                Log::Error("Renderer: creating the render targets failed ({}x{} render, {}x{} output)", render.width, render.height,
                           outputExtent.width, outputExtent.height);
                DestroyTargets();
                return false;
            }
            targets.render = render;
            targets.output = outputExtent;
            targets.valid = true;
            targets.needsClear = true;
            return true;
        }

        /// Gives the ping-pong targets defined contents so the first frame never samples garbage.
        void ClearHistoryTargets(VkCommandBuffer cmd) {
            for (int i = 0; i < 2; ++i) {
                TransitionImage(cmd, targets.gNormal[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                TransitionImage(cmd, targets.lighting[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                TransitionImage(cmd, targets.lightCount[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                TransitionImage(cmd, targets.taa[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                TransitionImage(cmd, targets.depth[i], VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
                const std::array<VkRenderingAttachmentInfo, 4> colors = {
                    ColorClear(targets.gNormal[i], kClearNormal),
                    ColorClear(targets.lighting[i], kClearZero),
                    ColorClear(targets.lightCount[i], kClearZero),
                    ColorClear(targets.taa[i], kClearZero),
                };
                const VkRenderingAttachmentInfo depth = Attachment(targets.depth[i].view, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                                                                   VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, ClearDepth(0.0f));
                BeginRendering(cmd, targets.render, colors, &depth);
                vkCmdEndRendering(cmd);
            }
            targets.needsClear = false;
        }

        // -----------------------------------------------------------------------------------------
        //  Pipelines
        // -----------------------------------------------------------------------------------------
        std::unique_ptr<PipelineSet> BuildPipelines(VkFormat backbuffer) {
            auto set = std::make_unique<PipelineSet>();
            const std::array<PipelineDesc, kPipelineCount> descs = MakePipelineDescs(backbuffer);
            for (size_t i = 0; i < kPipelineCount; ++i) {
                if (!set->pipelines[i].Create(*device, descs[i])) {
                    Log::Error("Renderer: pipeline '{}' could not be created", descs[i].name);
                    return nullptr;   // nothing of the partial set was ever used by the GPU
                }
            }
            return set;
        }

        bool ReloadShaders() {
            if (!initialized) return false;
            std::unique_ptr<PipelineSet> fresh = BuildPipelines(backbufferFormat);
            if (!fresh) {
                Log::Warn("Renderer: shader reload failed, keeping the current pipelines");
                return false;
            }
            device->WaitIdle();          // frames in flight may still use the old set
            pipelines = std::move(fresh);
            reported.clear();
            Log::Info("Renderer: shaders reloaded");
            return true;
        }

        // -----------------------------------------------------------------------------------------
        //  Presentation surface
        // -----------------------------------------------------------------------------------------
        void DestroyRenderFinished() {
            if (device->Handle() != VK_NULL_HANDLE) {
                for (VkSemaphore semaphore : renderFinished) {
                    if (semaphore != VK_NULL_HANDLE) vkDestroySemaphore(device->Handle(), semaphore, nullptr);
                }
            }
            renderFinished.clear();
        }

        bool CreateRenderFinished() {
            DestroyRenderFinished();
            VkSemaphoreCreateInfo info{};
            info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            for (uint32_t i = 0; i < swapchain.ImageCount(); ++i) {
                VkSemaphore semaphore = VK_NULL_HANDLE;
                if (vkCreateSemaphore(device->Handle(), &info, nullptr, &semaphore) != VK_SUCCESS) {
                    Log::Error("Renderer: creating a render-finished semaphore failed");
                    return false;
                }
                renderFinished.push_back(semaphore);
            }
            return true;
        }

        /// Recreates the swapchain and everything that depends on its size / format (windowed only).
        bool RecreateSurface() {
            swapchainDirty = true;
            device->WaitIdle();
            const glm::ivec2 size = window->FramebufferSize();
            if (size.x <= 0 || size.y <= 0) return false;
            if (!swapchain.Recreate(static_cast<uint32_t>(size.x), static_cast<uint32_t>(size.y), settings.present)) return false;
            appliedPresent = settings.present;
            outputExtent = swapchain.Extent();
            if (!CreateRenderFinished()) return false;

            if (swapchain.Format() != backbufferFormat) {
                // The present pipeline is compiled for the backbuffer format.
                backbufferFormat = swapchain.Format();
                pipelines = BuildPipelines(backbufferFormat);
                if (!pipelines) Log::Error("Renderer: pipelines could not be rebuilt for the new swapchain format");
            }
            if (!RecreateTargets()) return false;
            swapchainDirty = false;
            return true;
        }

        /// Resize / minimise / settings handling. Returns false if this frame must be skipped.
        bool PrepareSurface() {
            if (!headless) {
                const glm::ivec2 size = window->FramebufferSize();
                if (size.x <= 0 || size.y <= 0 || window->IsMinimized()) return false;
                const bool resized = window->ConsumeResized();
                if (resized || swapchainDirty || !swapchain.IsValid() || settings.present != appliedPresent) {
                    RecreateSurface();
                    return false;
                }
            }
            const VkExtent2D wanted = DesiredRenderExtent();
            if (!targets.valid || wanted.width != targets.render.width || wanted.height != targets.render.height) {
                device->WaitIdle();
                if (!RecreateTargets()) return false;
            }
            return pipelines != nullptr;
        }

        // -----------------------------------------------------------------------------------------
        //  GPU voxel store
        // -----------------------------------------------------------------------------------------
        bool CreateVoxelStore(uint32_t chunkCapacity) {
            VoxelGpu& v = voxels;
            v.capacity = chunkCapacity;
            const VkDeviceSize slots = std::max<uint32_t>(chunkCapacity, 1u);
            const VkDeviceSize occBytes = slots * kOccBytes;
            const VkDeviceSize idBytes = slots * kIdBytes;
            const VkDeviceSize maxRange = device->Properties().limits.maxStorageBufferRange;
            if (idBytes > maxRange || idBytes / 4 > std::numeric_limits<uint32_t>::max()) {
                Log::Error("Renderer: {} chunk slots need a {} byte id buffer, more than this GPU can bind ({} bytes)",
                           chunkCapacity, idBytes, maxRange);
                return false;
            }
            const VkBufferUsageFlags storage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
            v.occ = CreateBuffer(*device, occBytes, storage, BufferKind::GpuOnly, "u_Occ");
            v.ids = CreateBuffer(*device, idBytes, storage, BufferKind::GpuOnly, "u_Ids");
            v.liquid = CreateBuffer(*device, slots * kLiquidBytes, storage, BufferKind::GpuOnly, "u_Liquid");
            v.maskLiquid = 0;
            v.grid = CreateBuffer(*device, kMinGridBytes, storage, BufferKind::GpuOnly, "u_Grid");
            v.materials = CreateBuffer(*device, voxel::kPaletteSize * sizeof(voxel::GpuMaterial), storage, BufferKind::GpuOnly, "u_Materials");
            if (!v.occ || !v.ids || !v.liquid || !v.grid || !v.materials) return false;
            v.uploaded.assign(chunkCapacity, 0);
            v.queued.assign(chunkCapacity, 0);
            v.hiddenAt.assign(chunkCapacity, ~0u);
            v.pending.clear();
            v.gridWorld = 0;
            v.gridRevision = 0;
            v.gridStale = true;
            v.gridZeroed = false;
            v.gridValid = false;
            v.materialSource = nullptr;
            v.materialRevision = 0;
            return true;
        }

        void DestroyVoxelStore() {
            DestroyImage(*device, landTintGpu.image);
            landTintGpu = LandTintGpu{};
            DestroyBuffer(*device, mapGpu.buffer);
            mapGpu = MapGpu{};
            DestroyBuffer(*device, voxels.materials);
            DestroyBuffer(*device, voxels.grid);
            DestroyBuffer(*device, voxels.ids);
            DestroyBuffer(*device, voxels.liquid);
            DestroyBuffer(*device, voxels.occ);
            voxels.uploaded.clear();
            voxels.queued.clear();
            voxels.pending.clear();
            voxels.capacity = 0;
        }

        /// `front`: an edited slot ([wp-8]) is uploaded before the streamed ones. A slot that is
        /// queued already gets a second entry at the front; the upload loop skips the later one.
        void EnqueueSlot(uint32_t slot, bool front = false) {
            VoxelGpu& v = voxels;
            if (slot >= v.capacity) {
                if (ReportOnce("slot-capacity")) {
                    Log::Error("Renderer: chunk slot {} is beyond the GPU chunk capacity ({}); such chunks are not drawn", slot, v.capacity);
                }
                return;
            }
            if (v.queued[slot] && !front) return;
            v.queued[slot] = 1;
            if (front) {
                v.pending.push_front(slot);
            } else {
                v.pending.push_back(slot);
            }
        }

        /// Forgets everything the GPU mirror holds (after a frame whose commands never executed).
        void InvalidateVoxelMirror(const voxel::ChunkStore& store) {
            VoxelGpu& v = voxels;
            std::fill(v.uploaded.begin(), v.uploaded.end(), uint8_t{0});
            std::fill(v.queued.begin(), v.queued.end(), uint8_t{0});
            std::fill(v.hiddenAt.begin(), v.hiddenAt.end(), ~0u);
            v.pending.clear();
            v.gridStale = true;
            v.gridZeroed = false;
            v.gridWorld = 0;
            v.materialSource = nullptr;
            std::fill(mapGpu.pages.begin(), mapGpu.pages.end(), uint64_t{0});
            landTintGpu.current = false;
            const uint32_t end = std::min(v.capacity, store.HighWaterMark());
            for (uint32_t slot = 0; slot < end; ++slot) {
                if (store.IsAllocated(slot)) EnqueueSlot(slot);
            }
        }

        /// The world if its grid is something the shaders can traverse, else nullptr.
        const voxel::World* UsableWorld(const voxel::World* world) {
            if (world == nullptr) return nullptr;
            const glm::ivec3 size = world->WindowSize();
            const bool valid = size.x > 0 && size.y > 0 && size.z > 0 &&
                               static_cast<size_t>(size.x) * static_cast<size_t>(size.y) * static_cast<size_t>(size.z) == world->Grid().size() &&
                               world->VoxelSize() > 0.0f;
            if (!valid && ReportOnce("world-grid")) Log::Error("Renderer: the world grid does not match its window size; the world is not drawn");
            return valid ? world : nullptr;
        }

        /// Uploads the ground colour map when the frame names another one (once at the start of a land). Without a map the
        /// image is one empty texel, which the pass still binds.
        void SyncLandTint(FrameContext& frame, const voxel::LandTint* tint) {
            if (tint != nullptr && tint->Empty()) tint = nullptr;
            if (landTintGpu.image && landTintGpu.current && landTintGpu.source == tint) return;
            static constexpr uint64_t kNone = 0;
            const VkExtent2D extent = tint != nullptr ? VkExtent2D{static_cast<uint32_t>(tint->width), static_cast<uint32_t>(tint->height)} : VkExtent2D{1, 1};
            const VkDeviceSize bytes = VkDeviceSize{extent.width} * extent.height * sizeof(uint64_t);
            Buffer staging = CreateBuffer(*device, bytes, 0, BufferKind::Staging, "land tint staging");
            Image image = CreateImage2D(*device, VK_FORMAT_R16G16B16A16_SFLOAT, extent, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, "u_LandTint");
            if (!staging || !image) {
                DestroyBuffer(*device, staging);
                DestroyImage(*device, image);
                if (ReportOnce("land-tint")) Log::Error("Renderer: the ground colour map of {} x {} texels could not be made", extent.width, extent.height);
                return;
            }
            std::memcpy(staging.mapped, tint != nullptr ? tint->texels.data() : &kNone, static_cast<size_t>(bytes));
            Flush(staging);
            TransitionImage(frame.cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            VkBufferImageCopy region{};
            region.imageSubresource = VkImageSubresourceLayers{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            region.imageExtent = VkExtent3D{extent.width, extent.height, 1};
            vkCmdCopyBufferToImage(frame.cmd, staging.handle, image.handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
            TransitionImage(frame.cmd, image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            DeferDestroy(frame, staging);
            if (landTintGpu.image) {
                Device* dev = device;
                Image old = landTintGpu.image;
                frame.deletions.Push([dev, old]() mutable { DestroyImage(*dev, old); });
            }
            landTintGpu = LandTintGpu{image, tint, tint != nullptr ? tint->corner : glm::vec2(0.0f), tint != nullptr ? tint->size : glm::vec2(0.0f), true};
        }

        /**
         * Brings the device-local buffers up to date through this frame's staging buffer:
         * materials, budgeted chunk uploads, then the grid (which only exposes uploaded chunks).
         * Staging layout: [materials][grid][chunks ...].
         */
        void SyncVoxelData(FrameContext& frame, const FrameInput& input) {
            VoxelGpu& v = voxels;
            voxel::ChunkStore& store = *input.store;
            const VkCommandBuffer cmd = frame.cmd;
            v.gridValid = false;
            stats.chunkUploads = 0;

            size_t editedCount = 0;
            const std::vector<uint32_t> dirty = store.TakeDirty(&editedCount);
            const std::vector<voxel::ChunkStore::DirtyBlocks> dirtyBlocks = store.TakeDirtyBlocks();
            stats.blockBytesUploaded = 0;
            for (size_t i = editedCount; i < dirty.size(); ++i) EnqueueSlot(dirty[i]);
            // Pushed to the front in reverse, so the edited slots upload in their marking order.
            for (size_t i = editedCount; i-- > 0;) EnqueueSlot(dirty[i], true);

            // --- what has to be staged -----------------------------------------------------------
            const std::span<const voxel::GpuMaterial> materialData = input.materials->GpuData();
            bool materialsDirty = !materialData.empty() &&
                                  (input.materials != v.materialSource || input.materials->Revision() != v.materialRevision);
            const VkDeviceSize materialBytes = materialsDirty ? materialData.size_bytes() : 0;

            const voxel::World* world = UsableWorld(input.world);
            const VkDeviceSize gridBytes = world != nullptr ? world->GridWords().size_bytes() : kMinGridBytes;
            // The map's stale pages go after the grid, at most kMapPagesPerFrame a frame (page order: the header first).
            static const std::array<uint32_t, kMinMapWords> zeroMap{};
            static const std::array<uint64_t, 1> zeroMapPages{1};
            const voxel::MapImage* map = input.map != nullptr && !input.map->Words().empty() ? input.map : nullptr;
            const std::span<const uint32_t> mapWords = map != nullptr ? map->Words() : std::span<const uint32_t>(zeroMap);
            const std::span<const uint64_t> mapRevisions = map != nullptr ? map->PageRevisions() : std::span<const uint64_t>(zeroMapPages);
            const bool newMap = !mapGpu.buffer || mapGpu.source != map || mapGpu.words != mapWords.size();
            const VkDeviceSize mapBase = materialBytes + gridBytes;
            VkDeviceSize mapBytes = 0;
            mapGpu.copies.clear();
            for (size_t page = 0; page < mapRevisions.size() && mapGpu.copies.size() < kMapPagesPerFrame; ++page) {
                if (!newMap && mapGpu.pages[page] == mapRevisions[page]) continue;
                const size_t first = page * voxel::kMapPageWords;
                const VkDeviceSize bytes = static_cast<VkDeviceSize>(std::min(mapWords.size() - first, size_t{voxel::kMapPageWords})) * 4u;
                mapGpu.copies.push_back(VkBufferCopy{mapBase + mapBytes, static_cast<VkDeviceSize>(first) * 4u, bytes});
                mapBytes += bytes;
            }
            const VkDeviceSize reserved = materialBytes + gridBytes + mapBytes;

            EnsureCapacity(frame, frame.staging, reserved + kChunkBytes, 0, BufferKind::Staging, "staging");
            if (frame.staging.size < reserved) {
                // Not even the tables fit: leave the GPU state untouched and retry next frame.
                for (const voxel::ChunkStore::DirtyBlocks& entry : dirtyBlocks)
                    if (store.IsAllocated(entry.slot)) EnqueueSlot(entry.slot);
                stats.chunkUploadsPending = static_cast<uint32_t>(v.pending.size());
                return;
            }
            uint8_t* staging = static_cast<uint8_t*>(frame.staging.mapped);

            // --- materials -----------------------------------------------------------------------
            if (materialsDirty && materialBytes > v.materials.size) {
                Buffer grown = CreateBuffer(*device, std::bit_ceil(materialBytes), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, BufferKind::GpuOnly, "u_Materials");
                if (grown) {
                    DeferDestroy(frame, v.materials);
                    v.materials = grown;
                } else {
                    materialsDirty = false;
                    if (ReportOnce("materials-grow")) Log::Error("Renderer: the material buffer could not grow to {} bytes", materialBytes);
                }
            }
            if (materialsDirty) std::memcpy(staging, materialData.data(), materialBytes);

            // --- chunks (budgeted) ---------------------------------------------------------------
            v.occCopies.clear();
            v.idCopies.clear();
            v.liquidCopies.clear();
            // The masks hold one liquid: the one the camera is in, before that the first it could be in.
            if (const uint8_t liquid = input.water.liquid != 0 ? input.water.liquid
                                       : v.maskLiquid != 0     ? v.maskLiquid
                                                               : voxel::FirstViewLiquid(*input.materials);
                liquid != v.maskLiquid) {
                v.maskLiquid = liquid;
                for (uint32_t slot = 0; slot < v.capacity; ++slot)
                    if (v.uploaded[slot]) EnqueueSlot(slot);
            }
            const auto stageMasks = [&](uint32_t slot, const voxel::Chunk& chunk, VkDeviceSize at) {
                const voxel::LiquidMasks masks = voxel::BuildLiquidMasks(chunk, v.maskLiquid);
                std::memcpy(staging + at, &masks, kLiquidBytes);
                v.liquidCopies.push_back(VkBufferCopy{at, static_cast<VkDeviceSize>(slot) * kLiquidBytes, kLiquidBytes});
            };
            VkDeviceSize cursor = reserved;
            const uint32_t budget = std::max<uint32_t>(settings.maxChunkUploadsPerFrame, 1u);
            uint32_t uploads = 0;
            while (!v.pending.empty() && uploads < budget && cursor + kChunkBytes <= frame.staging.size) {
                const uint32_t slot = v.pending.front();
                v.pending.pop_front();
                if (!v.queued[slot]) continue;   // the later entry of a slot EnqueueSlot put at the front
                v.queued[slot] = 0;
                const voxel::Chunk* chunk = store.TryGet(slot);
                if (chunk == nullptr) {
                    // Freed since it was marked dirty: the GPU copy is stale and must not be exposed.
                    // (The grid word that pointed at it changed when the cell was unloaded.)
                    v.uploaded[slot] = 0;
                    continue;
                }
                std::memcpy(staging + cursor, &chunk->occ, kOccBytes);
                v.occCopies.push_back(VkBufferCopy{cursor, static_cast<VkDeviceSize>(slot) * kOccBytes, kOccBytes});
                cursor += kOccBytes;
                std::memcpy(staging + cursor, chunk->ids, kIdBytes);
                v.idCopies.push_back(VkBufferCopy{cursor, static_cast<VkDeviceSize>(slot) * kIdBytes, kIdBytes});
                cursor += kIdBytes;
                stageMasks(slot, *chunk, cursor);
                cursor += kLiquidBytes;
                if (!v.uploaded[slot]) {
                    v.uploaded[slot] = 1;
                    // The grid word that was hidden while the slot was missing can show it now:
                    // only its page is written again.
                    const uint32_t word = v.hiddenAt[slot];
                    if (word != ~0u && word / voxel::World::kGridPageWords < v.pageDirty.size()) {
                        v.pageDirty[word / voxel::World::kGridPageWords] = 1;
                    }
                    v.hiddenAt[slot] = ~0u;
                }
                ++uploads;
            }

            // Id blocks of slots whose occupancy did not change (a fire's stage change): runs of 64 B blocks into a copy
            // the GPU already holds. A slot whose whole copy is still to come takes them with it.
            for (const voxel::ChunkStore::DirtyBlocks& entry : dirtyBlocks) {
                const uint32_t slot = entry.slot;
                if (slot >= v.capacity) continue;
                if (v.queued[slot]) continue;
                const voxel::Chunk* chunk = store.TryGet(slot);
                if (chunk == nullptr) continue;
                if (!v.uploaded[slot]) {
                    EnqueueSlot(slot);
                    continue;
                }
                if (cursor + kLiquidBytes > frame.staging.size) {
                    EnqueueSlot(slot);
                    continue;
                }
                stageMasks(slot, *chunk, cursor);
                cursor += kLiquidBytes;
                for (uint32_t block = 0; block < static_cast<uint32_t>(voxel::kBlocksPerChunk);) {
                    if (((entry.blocks[block >> 6] >> (block & 63u)) & 1u) == 0) {
                        ++block;
                        continue;
                    }
                    uint32_t end = block + 1;
                    while (end < static_cast<uint32_t>(voxel::kBlocksPerChunk) && ((entry.blocks[end >> 6] >> (end & 63u)) & 1u) != 0) ++end;
                    const VkDeviceSize bytes = static_cast<VkDeviceSize>(end - block) * 64u;
                    if (cursor + bytes > frame.staging.size) {
                        EnqueueSlot(slot);   // no room this frame: the whole chunk goes up later
                        break;
                    }
                    std::memcpy(staging + cursor, chunk->ids + static_cast<size_t>(block) * 64u, static_cast<size_t>(bytes));
                    v.idCopies.push_back(VkBufferCopy{cursor, static_cast<VkDeviceSize>(slot) * kIdBytes + static_cast<VkDeviceSize>(block) * 64u, bytes});
                    cursor += bytes;
                    stats.blockBytesUploaded += static_cast<uint32_t>(bytes);
                    block = end;
                }
            }

            // --- grid ----------------------------------------------------------------------------
            VkDeviceSize gridCopyBytes = 0;
            if (world != nullptr) {
                bool gridOk = true;
                if (gridBytes > v.grid.size) {
                    Buffer grown = CreateBuffer(*device, std::bit_ceil(gridBytes), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, BufferKind::GpuOnly, "u_Grid");
                    if (grown) {
                        DeferDestroy(frame, v.grid);
                        v.grid = grown;
                        v.gridStale = true;
                        v.gridZeroed = false;
                    } else {
                        gridOk = false;
                        if (ReportOnce("grid-grow")) Log::Error("Renderer: the grid buffer could not grow to {} bytes", gridBytes);
                    }
                }
                if (gridOk) {
                    const std::span<const uint32_t> words = world->GridWords();
                    const std::span<const uint64_t> pages = world->GridPageRevisions();
                    const uint32_t pageWords = voxel::World::kGridPageWords;
                    const size_t cellCount = world->Grid().size();
                    // A different World (even one at the same address) is written whole.
                    const bool full = world->InstanceId() != v.gridWorld || v.gridStale || v.gridWords != words.size();
                    if (full) v.pageDirty.assign(pages.size(), 1);
                    v.pageDirty.resize(pages.size(), 1);
                    v.gridCopies.clear();
                    uint32_t* out = reinterpret_cast<uint32_t*>(staging + materialBytes);   // 4-byte aligned: materialBytes % 32 == 0
                    // Only the 4 KiB pages that changed since the last copy (a window shift touches
                    // all of them; streaming and edits a few). A cell whose slot is not on the GPU
                    // yet shows what it showed before it became dense (World::GridFallback: air,
                    // pending or its packed / uniform stand-in) and is remembered, so that the
                    // upload re-writes one page.
                    for (size_t page = 0; page < pages.size(); ++page) {
                        if (!v.pageDirty[page] && pages[page] <= v.gridRevision) continue;
                        v.pageDirty[page] = 0;
                        const size_t first = page * pageWords;
                        const size_t last = std::min(words.size(), first + pageWords);
                        for (size_t i = first; i < last; ++i) {
                            uint32_t entry = words[i];
                            if (i < cellCount && entry != 0 && (entry & 0x80000000u) == 0) {
                                const uint32_t slot = entry - 1;
                                if (slot >= v.capacity) {
                                    EnqueueSlot(slot);   // reports the capacity problem once
                                    entry = 0;
                                } else if (!v.uploaded[slot]) {
                                    if (store.IsAllocated(slot)) EnqueueSlot(slot);
                                    v.hiddenAt[slot] = static_cast<uint32_t>(i);
                                    // Not on the GPU yet: never a dense word (that would read
                                    // the slot), never a hole where something was shown.
                                    const uint32_t fallback = world->GridFallback(static_cast<uint32_t>(i));
                                    entry = (fallback & 0x80000000u) != 0u ? fallback : 0u;
                                }
                            }
                            out[i] = entry;
                        }
                        const VkDeviceSize offset = static_cast<VkDeviceSize>(first) * sizeof(uint32_t);
                        const VkDeviceSize bytes = static_cast<VkDeviceSize>(last - first) * sizeof(uint32_t);
                        if (!v.gridCopies.empty() && v.gridCopies.back().dstOffset + v.gridCopies.back().size == offset) {
                            v.gridCopies.back().size += bytes;
                        } else {
                            v.gridCopies.push_back(VkBufferCopy{materialBytes + offset, offset, bytes});
                        }
                        gridCopyBytes += bytes;
                    }
                    v.gridWorld = world->InstanceId();
                    v.gridRevision = world->GridRevision();
                    v.gridWords = words.size();
                    v.gridStale = false;
                    v.gridZeroed = true;
                    v.gridValid = true;
                }
            } else if (!v.gridZeroed) {
                std::memset(staging + materialBytes, 0, kMinGridBytes);
                gridCopyBytes = kMinGridBytes;
                v.gridCopies.assign(1, VkBufferCopy{materialBytes, 0, kMinGridBytes});
                v.gridZeroed = true;
                v.gridStale = true;   // a world appearing later must rewrite the grid
            }

            // --- map ------------------------------------------------------------------------------
            if (newMap) {
                Buffer created = CreateBuffer(*device, mapWords.size_bytes(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, BufferKind::GpuOnly, "u_Map");
                if (created) {
                    DeferDestroy(frame, mapGpu.buffer);
                    mapGpu.buffer = created;
                    mapGpu.source = map;
                    mapGpu.words = mapWords.size();
                    mapGpu.pages.assign(mapRevisions.size(), 0);
                    mapGpu.fill = true;
                } else {
                    mapGpu.copies.clear();
                    if (ReportOnce("map-create")) Log::Error("Renderer: the map buffer of {} bytes could not be made", mapWords.size_bytes());
                }
            }
            for (const VkBufferCopy& copy : mapGpu.copies) {
                std::memcpy(staging + copy.srcOffset, mapWords.data() + copy.dstOffset / 4u, static_cast<size_t>(copy.size));
                const size_t page = static_cast<size_t>(copy.dstOffset / 4u) / voxel::kMapPageWords;
                mapGpu.pages[page] = mapRevisions[page];
            }
            stats.mapBytesUploaded = static_cast<uint32_t>(mapBytes);

            // --- record the copies ---------------------------------------------------------------
            if (materialsDirty || gridCopyBytes != 0 || !v.occCopies.empty() || !v.idCopies.empty() || !mapGpu.copies.empty() || mapGpu.fill) {
                Flush(frame.staging);
                TransferBarrier(cmd, true);
                if (materialsDirty) {
                    const VkBufferCopy region{0, 0, materialBytes};
                    vkCmdCopyBuffer(cmd, frame.staging.handle, v.materials.handle, 1, &region);
                    v.materialSource = input.materials;
                    v.materialRevision = input.materials->Revision();
                }
                if (!v.occCopies.empty())
                    vkCmdCopyBuffer(cmd, frame.staging.handle, v.occ.handle, static_cast<uint32_t>(v.occCopies.size()), v.occCopies.data());
                if (!v.idCopies.empty())
                    vkCmdCopyBuffer(cmd, frame.staging.handle, v.ids.handle, static_cast<uint32_t>(v.idCopies.size()), v.idCopies.data());
                if (!v.liquidCopies.empty())
                    vkCmdCopyBuffer(cmd, frame.staging.handle, v.liquid.handle, static_cast<uint32_t>(v.liquidCopies.size()), v.liquidCopies.data());
                if (gridCopyBytes != 0) {
                    vkCmdCopyBuffer(cmd, frame.staging.handle, v.grid.handle, static_cast<uint32_t>(v.gridCopies.size()), v.gridCopies.data());
                }
                if (mapGpu.fill) {
                    vkCmdFillBuffer(cmd, mapGpu.buffer.handle, 0, VK_WHOLE_SIZE, 0u);
                    mapGpu.fill = false;
                    // The fill before the copies into the same buffer.
                    VkMemoryBarrier2 fillDone{};
                    fillDone.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
                    fillDone.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
                    fillDone.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                    fillDone.dstStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
                    fillDone.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                    VkDependencyInfo dependency{};
                    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                    dependency.memoryBarrierCount = 1;
                    dependency.pMemoryBarriers = &fillDone;
                    vkCmdPipelineBarrier2(cmd, &dependency);
                }
                if (!mapGpu.copies.empty())
                    vkCmdCopyBuffer(cmd, frame.staging.handle, mapGpu.buffer.handle, static_cast<uint32_t>(mapGpu.copies.size()), mapGpu.copies.data());
                TransferBarrier(cmd, false);
            }

            stats.chunkUploads = uploads;
            stats.chunkUploadsPending = static_cast<uint32_t>(v.pending.size());
            stats.gridBytesUploaded = static_cast<uint32_t>(gridCopyBytes);
        }

        // -----------------------------------------------------------------------------------------
        //  Frame data
        // -----------------------------------------------------------------------------------------
        FrameData BuildFrameData(FrameContext& frame, const FrameInput& input, const Camera& camera) {
            FrameData data;
            const voxel::World* world = voxels.gridValid ? input.world : nullptr;
            data.drawWorld = world != nullptr;

            // Render space: relative to the window origin even if the grid could not be mirrored.
            const voxel::World* spaceWorld = UsableWorld(input.world);
            const glm::dvec3 origin = spaceWorld != nullptr ? spaceWorld->WindowOrigin() : glm::dvec3(0.0);
            const double voxelSize = spaceWorld != nullptr ? static_cast<double>(spaceWorld->VoxelSize()) : 1.0;

            const glm::vec2 renderSize(static_cast<float>(targets.render.width), static_cast<float>(targets.render.height));
            const glm::vec2 outputSize(static_cast<float>(targets.output.width), static_cast<float>(targets.output.height));
            const float aspect = renderSize.x / renderSize.y;

            // --- camera --------------------------------------------------------------------------
            const glm::dvec3 cameraPosD = camera.position - origin;
            const glm::vec3 cameraPos = glm::vec3(cameraPosD);
            const glm::vec3 forward = camera.Forward();
            const glm::vec3 right = camera.Right();
            const glm::vec3 up = camera.Up();
            const float tanHalfFovY = std::tan(camera.fovY * 0.5f);

            glm::vec2 jitter(0.0f);
            if (settings.taa) {
                const uint32_t index = static_cast<uint32_t>(frameIndex % kTaaJitterFrames) + 1;
                jitter = (glm::vec2(math::Halton(index, 2), math::Halton(index, 3)) - 0.5f) * 2.0f / renderSize;
            }
            const glm::mat4 viewProjNoJitter = ViewProjection(camera, origin, aspect, glm::vec2(0.0f));

            FrameUniforms u;
            u.viewProj = ViewProjection(camera, origin, aspect, jitter);
            u.viewProjNoJitter = viewProjNoJitter;
            u.prevViewProjNoJitter = historyValid ? ViewProjection(prevCamera, origin, prevAspect, glm::vec2(0.0f)) : viewProjNoJitter;
            u.cameraPos = glm::vec4(cameraPos, camera.nearPlane);
            u.cameraRight = glm::vec4(right * (tanHalfFovY * aspect), 0.0f);
            u.cameraUp = glm::vec4(up * tanHalfFovY, 0.0f);
            u.cameraForward = glm::vec4(forward, 0.0f);
            u.cameraPosVoxel = glm::vec4(glm::vec3(cameraPosD / voxelSize), static_cast<float>(voxelSize));
            u.renderSize = glm::vec4(renderSize, 1.0f / renderSize);
            u.outputSize = glm::vec4(outputSize, 1.0f / outputSize);
            // zw: horizontal edge fog (start, end) in metres; 0 = off. The xy of the previous
            // frame's jitter were never read by a shader.
            glm::vec2 edgeFog(0.0f);
            if (world != nullptr && settings.edgeFog && settings.fog) {
                const float radius = static_cast<float>(world->ViewRadius());
                if (radius > 0.0f) edgeFog = glm::vec2(0.85f * radius, radius);
            }
            u.jitter = glm::vec4(jitter, edgeFog);

            const float sunLength = glm::length(input.sun.direction);
            const glm::vec3 sunDirection = sunLength > 1.0e-6f ? input.sun.direction / sunLength : glm::vec3(0.0f, 1.0f, 0.0f);
            u.sunDirection = glm::vec4(sunDirection, std::tan(std::clamp(input.sun.angularRadius, 0.0f, 1.5f)));
            u.sunRadiance = glm::vec4(input.sun.color * input.sun.intensity, 0.0f);
            u.skyZenith = glm::vec4(input.sky.zenith, 0.0f);
            u.skyHorizon = glm::vec4(input.sky.horizon, 0.0f);
            u.skyGround = glm::vec4(input.sky.ground, 0.0f);
            u.fogColor = glm::vec4(input.fog.color, input.fog.density);
            u.fogParams = glm::vec4(input.fog.heightFalloff, static_cast<float>(static_cast<double>(input.fog.baseHeight) - origin.y),
                                    input.fog.startDistance, input.fog.maxOpacity);
            const float exposureScale = std::isfinite(input.sky.exposureScale) ? std::clamp(input.sky.exposureScale, 0.1f, 8.0f) : 1.0f;
            u.ambientParams = glm::vec4(settings.ambientIntensity, settings.ambientDistance, settings.emissiveScale, settings.exposure * exposureScale);
            // ambient.md "Rendering": stars and the cloud layer. The offset wraps at the cloud noise's period (composite.glsl
            // VX_CLOUD_PERIOD), where every octave repeats, so the wrap never shows.
            {
                const auto unit = [](float v) { return std::isfinite(v) ? std::clamp(v, 0.0f, 1.0f) : 0.0f; };
                const glm::dvec2 o = input.sky.cloudOffset;
                const glm::dvec2 wrapped = (std::isfinite(o.x) && std::isfinite(o.y))
                                               ? o - glm::floor(o / kCloudPeriod) * kCloudPeriod
                                               : glm::dvec2(0.0);
                const float turn = std::isfinite(input.sky.starTurn) ? std::fmod(input.sky.starTurn, 6.2831853f) : 0.0f;
                u.skyLayer = glm::vec4(unit(input.sky.stars), turn, unit(input.sky.cloudCover), unit(input.sky.cloudDarkness));
                u.skyClouds = glm::vec4(static_cast<float>(wrapped.x), static_cast<float>(wrapped.y), std::cos(turn), std::sin(turn));
            }
            // exposure.md "The light floor": the floor's luminance times the Dark brightness setting; w is the dark chambers'
            // scale ([eye-3]), 1 for now. A value that is not finite is no floor.
            {
                const auto finite = [](float v) { return std::isfinite(v) ? std::max(v, 0.0f) : 0.0f; };
                const float floorLuminance = finite(settings.lightFloor) * std::clamp(finite(settings.darkBrightness), 0.0f, 2.0f);
                u.lightFloor = glm::vec4(kLightFloorColor * std::min(floorLuminance, 1.0f), 1.0f);
                stats.lightFloor = std::min(floorLuminance, 1.0f);
                stats.exposure = u.ambientParams.w;
            }
            // land-detail.md: the map's corner in render space; the window's origin moves by whole chunks.
            u.landTintMap = glm::vec4(0.0f);
            u.landTintParams = glm::vec4(0.0f);
            if (const LandTintGpu& tint = landTintGpu; tint.size.x > 0.0f && tint.size.y > 0.0f) {
                u.landTintMap = glm::vec4(static_cast<float>(static_cast<double>(tint.corner.x) - origin.x),
                                          static_cast<float>(static_cast<double>(tint.corner.y) - origin.z), 1.0f / tint.size.x, 1.0f / tint.size.y);
                u.landTintParams = glm::vec4(settings.landTint ? 1.0f : 0.0f, static_cast<float>(origin.y), 0.0f, 0.0f);
            }
            // lighting.frag "Distance budgets": 0 (or a value that is not finite) turns a budget off.
            const auto budgetDistance = [](float metres) { return std::isfinite(metres) ? std::max(metres, 0.0f) : 0.0f; };
            u.lodParams = glm::vec4(budgetDistance(settings.farPeriodDistance), budgetDistance(settings.detailDistance), kDetailFadeStart, 0.0f);
            if (settings.stylePrototype != 0) {
                u.lodParams.w = static_cast<float>(settings.stylePrototype);
                ApplyStylePrototype(settings.stylePrototype, u);
                stats.exposure = u.ambientParams.w;
            }
            u.temporalParams = glm::vec4(std::clamp(settings.lightingHistory, 1.0f, 255.0f), kTaaHistoryWeight,
                                         historyValid ? 1.0f : 0.0f, static_cast<float>(std::fmod(input.time, 3600.0)));
            u.gridSize = world != nullptr ? glm::ivec4(world->WindowSize(), 0) : glm::ivec4(0);
            u.gridMinChunk = world != nullptr ? glm::ivec4(world->WindowMinChunk(), 0) : glm::ivec4(0);
            // [wp-5]: the session's play bounds in render space (x / z); zero = none. Recomputed every
            // frame: a moving window moves the render origin by whole chunks.
            u.playBounds = glm::vec4(0.0f);
            const glm::dvec4 pb = input.playBounds;
            if (settings.playBounds && std::isfinite(pb.x) && std::isfinite(pb.y) && std::isfinite(pb.z) && std::isfinite(pb.w) &&
                pb.z > pb.x && pb.w > pb.y) {
                u.playBounds = glm::vec4(static_cast<float>(pb.x - origin.x), static_cast<float>(pb.y - origin.z),
                                         static_cast<float>(pb.z - origin.x), static_cast<float>(pb.w - origin.z));
            }

            // --- instances -----------------------------------------------------------------------
            const uint32_t paletteCount = input.materials->PaletteCount();
            gpuInstances.clear();
            instanceBounds.clear();
            motion.BeginFrame(camera.position);
            for (const InstanceDesc& desc : input.instances) {
                // A slot the GPU has not received (or cannot hold) must never be traversed.
                if (desc.slot >= voxels.capacity || !voxels.uploaded[desc.slot]) {
                    // Make sure a live slot that slipped through the dirty list is uploaded eventually.
                    if (input.store->IsAllocated(desc.slot)) EnqueueSlot(desc.slot);
                    continue;
                }
                const glm::ivec3 boundsMin = glm::clamp(desc.boundsMin, glm::ivec3(0), glm::ivec3(voxel::kChunkSize));
                const glm::ivec3 boundsMax = glm::clamp(desc.boundsMax, glm::ivec3(0), glm::ivec3(voxel::kChunkSize));
                if (glm::any(glm::greaterThanEqual(boundsMin, boundsMax))) continue;

                voxel::GpuInstance instance;
                instance.localToWorld = Rebase(desc.localToWorld, origin);
                const float determinant = glm::determinant(glm::mat3(instance.localToWorld));
                if (!(std::abs(determinant) > 1.0e-12f)) continue;   // degenerate (or NaN) transform
                instance.worldToLocal = glm::inverse(instance.localToWorld);
                instance.prevLocalToWorld = Rebase(desc.prevLocalToWorld, origin);
                if (desc.localToWorld != desc.prevLocalToWorld) {
                    // Moved since the last frame: its place now and then (render space, back to world metres). A jump
                    // of more than kMotionJump (a teleport, a previous pose never set) marks only where it is now.
                    const math::AABB local{glm::vec3(boundsMin), glm::vec3(boundsMax)};
                    math::AABB box = local.Transformed(instance.localToWorld);
                    const math::AABB before = local.Transformed(instance.prevLocalToWorld);
                    if (glm::length(before.Center() - box.Center()) <= kMotionJump) box.Grow(before);
                    if (std::isfinite(box.min.x + box.min.y + box.min.z + box.max.x + box.max.y + box.max.z))
                        motion.AddMoved(origin + glm::dvec3(box.min), origin + glm::dvec3(box.max));
                }
                instance.boundsMinSlot = glm::ivec4(boundsMin, static_cast<int>(desc.slot));
                const voxel::PaletteId palette = desc.palette < paletteCount ? desc.palette : voxel::kWorldPalette;
                instance.boundsMaxPalette = glm::ivec4(boundsMax, static_cast<int>(palette * voxel::kPaletteSize));
                gpuInstances.push_back(instance);
                instanceBounds.push_back(math::AABB(glm::vec3(boundsMin), glm::vec3(boundsMax)).Transformed(instance.localToWorld));
            }

            // Distance budgets (lod.md): the shadow casters first, so that the BVH covers only that prefix (a leaf index
            // stays an instance index; the lighting pass traces nothing else). One render pixel's angle sizes both budgets.
            const float pixelAngle = renderSize.y > 0.0f ? 2.0f * tanHalfFovY / renderSize.y : 0.0f;
            uint32_t casterCount = OrderShadowCastersFirst(instanceBounds, cameraPos, pixelAngle, settings.shadowCasterBudget, casterOrder);
            if (casterCount < instanceBounds.size()) {
                orderedInstances.clear();
                orderedBounds.clear();
                for (uint32_t index : casterOrder) {
                    orderedInstances.push_back(gpuInstances[index]);
                    orderedBounds.push_back(instanceBounds[index]);
                }
                std::swap(gpuInstances, orderedInstances);
                std::swap(instanceBounds, orderedBounds);
            }
            const uint32_t instanceCount = Upload<voxel::GpuInstance>(frame, frame.instances, gpuInstances, "instances");
            gpuInstances.resize(instanceCount);
            instanceBounds.resize(instanceCount);
            casterCount = std::min(casterCount, instanceCount);

            // --- BVH over the casters + draw list --------------------------------------------------
            drawList.clear();
            insideList.clear();
            uint32_t subPixel = 0;
            const math::Frustum frustum = math::Frustum::FromViewProjection(viewProjNoJitter);
            const float insideMargin = 2.0f * camera.nearPlane + 0.05f;
            for (uint32_t i = 0; i < instanceCount; ++i) {
                const voxel::GpuInstance& instance = gpuInstances[i];
                const glm::vec3 boundsMin = glm::vec3(glm::ivec3(instance.boundsMinSlot));
                const glm::vec3 boundsMax = glm::vec3(glm::ivec3(instance.boundsMaxPalette));
                const math::AABB& box = instanceBounds[i];
                if (!frustum.Intersects(box)) continue;
                if (settings.subPixelCulling && pixelAngle > 0.0f && IsSubPixel(box, cameraPos, pixelAngle)) {
                    ++subPixel;
                    continue;
                }

                // Boxes that contain the camera (or straddle the near plane) are drawn from the inside.
                const float metresPerUnit = glm::length(glm::vec3(instance.localToWorld[0]));
                const float margin = metresPerUnit > 1.0e-9f ? insideMargin / metresPerUnit : 0.0f;
                const glm::vec3 local = glm::vec3(instance.worldToLocal * glm::vec4(cameraPos, 1.0f));
                const bool inside = glm::all(glm::greaterThanEqual(local, boundsMin - margin)) &&
                                    glm::all(glm::lessThanEqual(local, boundsMax + margin));
                (inside ? insideList : drawList).push_back(i);
            }
            voxel::BuildBvh(std::span<const math::AABB>(instanceBounds.data(), casterCount), bvhNodes);
            uint32_t bvhCount = Upload<voxel::GpuBvhNode>(frame, frame.bvh, bvhNodes, "bvh");
            if (bvhCount != bvhNodes.size()) bvhCount = 0;   // a truncated tree is not traversable

            uint32_t frontCount = static_cast<uint32_t>(drawList.size());
            uint32_t insideCount = static_cast<uint32_t>(insideList.size());
            drawList.insert(drawList.end(), insideList.begin(), insideList.end());
            const uint32_t drawCount = Upload<uint32_t>(frame, frame.drawList, drawList, "draw list");
            frontCount = std::min(frontCount, drawCount);
            insideCount = std::min(insideCount, drawCount - frontCount);
            data.frontCount = frontCount;
            data.insideCount = insideCount;

            // --- lights: the shadowed lights that can light the screen (nearest first), then the merged effect lights --
            uint32_t sceneLights = 0;
            effectLightsIn.clear();
            for (size_t i = 0; i < input.lights.size(); ++i) {
                const PointLight& light = input.lights[i];
                if (!light.effect) {
                    ++sceneLights;
                    continue;
                }
                fx::EffectLightIn in;
                in.position = light.position;
                in.color = light.color;
                in.intensity = light.intensity;
                in.radius = light.radius;
                in.clipMin = light.clipMin;
                in.clipMax = light.clipMax;
                effectLightsIn.push_back(in);
            }
            fx::MergeEffectLights(effectLightsIn, camera.position, effectLightsOut);

            // Under water the surface shows what is outside the frustum (refracted and mirrored): every light counts.
            math::Frustum lit = frustum;
            if (input.water.liquid != 0)
                for (math::Plane& plane : lit.planes) plane = {glm::vec3(0.0f), 0.0f};
            SelectShadowedLights(input.lights, origin, camera.position, lit, std::min(settings.maxLights, kMaxLights), lightOrder,
                                 lightDistance);
            gpuLights.clear();
            for (uint32_t index : lightOrder) {
                const PointLight& light = input.lights[index];
                GpuLight gpu;
                gpu.positionRadius = glm::vec4(glm::vec3(light.position - origin), light.radius);
                const float near = light.reach > 0.0f ? light.reach - static_cast<float>(glm::length(light.position - camera.position)) : kLightReachFade;
                gpu.colorSize = glm::vec4(light.color * light.intensity * std::clamp(near / kLightReachFade, 0.0f, 1.0f), light.sourceRadius);
                gpuLights.push_back(gpu);
            }
            // Two records per effect light after the shadowed ones (lighting.frag reads only
            // [0, counts.z)): A = position and radius, radiance; B = the clip box, min and max.
            const uint32_t shadowedCount = static_cast<uint32_t>(gpuLights.size());
            for (const fx::EffectLightIn& light : effectLightsOut) {
                GpuLight a;
                a.positionRadius = glm::vec4(glm::vec3(light.position - origin), light.radius);
                a.colorSize = glm::vec4(light.color * light.intensity, 0.0f);
                GpuLight b;
                b.positionRadius = glm::vec4(glm::vec3(light.clipMin - origin), 0.0f);
                b.colorSize = glm::vec4(glm::vec3(light.clipMax - origin), 0.0f);
                gpuLights.push_back(a);
                gpuLights.push_back(b);
            }
            // water.md: the lamps that glow through the camera's water, one record each after the effect lights.
            data.underwater = input.water.liquid != 0 && world != nullptr;
            const uint32_t glowFirst = static_cast<uint32_t>(gpuLights.size());
            if (data.underwater) {
                for (const WaterGlow& glow : input.waterGlows.first(std::min<size_t>(input.waterGlows.size(), kMaxWaterGlows))) {
                    GpuLight g;
                    g.positionRadius = glm::vec4(glm::vec3(glow.position - origin), glow.radius);
                    g.colorSize = glm::vec4(glow.radiance, 0.0f);
                    gpuLights.push_back(g);
                }
                u.underwater = glm::vec4(static_cast<float>(input.water.liquid), std::max(input.water.depth, 0.0f),
                                         std::clamp(input.water.skyShare, 0.0f, 1.0f), std::max(input.water.bed, 0.0f));
            }
            const uint32_t uploaded = Upload<GpuLight>(frame, frame.lights, gpuLights, "lights");
            const uint32_t lightCount = std::min(uploaded, shadowedCount);
            const uint32_t effectCount = std::min(uploaded, glowFirst) > shadowedCount ? (std::min(uploaded, glowFirst) - shadowedCount) / 2 : 0u;
            const uint32_t glowCount = uploaded > glowFirst ? uploaded - glowFirst : 0u;
            u.effectLights = glm::ivec4(static_cast<int>(effectCount), static_cast<int>(lightCount), static_cast<int>(glowCount), static_cast<int>(glowFirst));

            // --- motion: the spheres where objects moved lately, and the lights whose shadows they can change -------
            motionSpheres.clear();
            if (settings.motionHistory > 0.0f) {
                for (const MotionSphere& sphere : motion.Spheres())
                    motionSpheres.push_back(glm::vec4(glm::vec3(sphere.centre - origin), sphere.radius));
            }
            const uint32_t pairsMet = PairMotionWithLights(motionSpheres, std::span<const GpuLight>(gpuLights.data(), lightCount), motionPairs);
            for (size_t i = 0; i < 16; ++i) u.motionSpheres[i] = i < motionSpheres.size() ? motionSpheres[i] : glm::vec4(0.0f);
            for (size_t i = 0; i < 8; ++i)
                for (size_t j = 0; j < 4; ++j) u.motionPairs[i][static_cast<int>(j)] = 4 * i + j < motionPairs.size() ? motionPairs[4 * i + j] : 0;
            // The history kept where they touch: the count a pixel keeps, so its samples are motionHistory at most.
            u.motionCounts = glm::ivec4(static_cast<int>(motionSpheres.size()), static_cast<int>(motionPairs.size()),
                                        static_cast<int>(std::clamp(settings.motionHistory, 1.0f, 255.0f)) - 1, 0);
            stats.motionSpheres = static_cast<uint32_t>(motionSpheres.size());
            stats.motionPairs = pairsMet;

            // --- particles (already relative to the render origin) -------------------------------
            data.particleCount = Upload<fx::GpuParticle>(frame, frame.particles, input.particles, "particles");
            data.hudCount = Upload<HudQuad>(frame, frame.hud, input.hud, "hud");

            // --- fog (fog.md stage 1): the lobe, the ground mist and the puffs; `off` draws none ----------------
            // u_FogPuffs stays bound when no puff is uploaded: particles.vert declares it on every preset.
            const bool fogTerms = settings.fogPreset != FogPreset::Off;
            const std::span<const fx::GpuFogPuff> puffs =
                fogTerms ? input.fogPuffs.first(std::min<size_t>(input.fogPuffs.size(), fx::FogPuffs::kSlots)) : std::span<const fx::GpuFogPuff>{};
            const uint32_t puffCount = Upload<fx::GpuFogPuff>(frame, frame.fogPuffs, puffs, "fog puffs");
            u.fogSun = glm::vec4(input.fog.phaseG, fogTerms ? input.fog.sunScatter : 0.0f, 1.0f, 0.0f);
            u.fogMist = glm::vec4(fogTerms ? input.fog.mistDensity : 0.0f, input.fog.mistFalloff,
                                  static_cast<float>(static_cast<double>(input.fog.mistBase) - origin.y), input.fog.startDistance);
            u.fogLocal = glm::vec4(0.0f, 0.0f, 0.0f, fogTerms ? input.fog.addMax : 0.0f);
            u.fogMap = glm::vec4(0.0f);
            u.fogWind = glm::vec4(0.0f);
            u.fogCounts = glm::ivec4(static_cast<int>(puffCount), 0, static_cast<int>(settings.fogPreset), 0);
            stats.fogPuffs = puffCount;

            // --- uniforms ------------------------------------------------------------------------
            int features = 0;
            if (settings.sunShadows) features |= Feature_SunShadows;
            if (settings.ambientOcclusion) features |= Feature_AmbientOcclusion;
            if (settings.emissiveLighting) features |= Feature_EmissiveLight;
            if (settings.lightShadows) features |= Feature_LightShadows;
            if (settings.taa) features |= Feature_Taa;
            if (settings.fog) features |= Feature_Fog;
            if (settings.spatialFilter) features |= Feature_SpatialFilter;
            if (settings.checkerboardLighting) features |= Feature_Checkerboard;
            if (settings.skyDetail) features |= Feature_SkyDetail;
            if (settings.waterDepth) features |= Feature_WaterDepth;
            if (settings.landTint && landTintGpu.size.x > 0.0f) features |= Feature_LandTint;
            u.counts = glm::ivec4(static_cast<int>(instanceCount), static_cast<int>(bvhCount), static_cast<int>(lightCount),
                                  static_cast<int>(frameIndex & 0x7FFFFFFFu));
            const float hudDim = std::isfinite(input.hudDim) ? std::clamp(input.hudDim, 0.0f, 1.0f) : 0.0f;
            u.settings = glm::ivec4(features, static_cast<int>(settings.debugView), static_cast<int>(frontCount),
                                    static_cast<int>(std::lround(hudDim * 255.0f)));
            const glm::vec4 edge = input.hudVignette;
            const bool edgeFinite = std::isfinite(edge.x) && std::isfinite(edge.y) && std::isfinite(edge.z) && std::isfinite(edge.w);
            u.edgeVignette = edgeFinite ? glm::vec4(std::clamp(edge.x, 0.0f, 1.0f), glm::clamp(glm::vec2(edge.y, edge.z), -1.0f, 1.0f),
                                                    std::clamp(edge.w, 0.0f, 1.0f))
                                        : glm::vec4(0.0f);
            const glm::vec3 tint = input.hudVignetteColour;
            u.edgeColour = std::isfinite(tint.x) && std::isfinite(tint.y) && std::isfinite(tint.z) ? glm::vec4(glm::clamp(tint, 0.0f, 1.0f), 0.0f)
                                                                                                   : glm::vec4(0.5f, 0.02f, 0.01f, 0.0f);
            std::memcpy(frame.uniforms.mapped, &u, sizeof(u));
            Flush(frame.uniforms);

            prevJitter = jitter;
            stats.instancesTotal = static_cast<uint32_t>(input.instances.size());
            stats.instancesDrawn = frontCount + insideCount;
            stats.instancesUploaded = instanceCount;
            stats.instancesCasting = bvhCount > 0 ? casterCount : 0;
            stats.instancesSubPixel = subPixel;
            stats.sceneLights = sceneLights;
            stats.lights = lightCount;
            stats.effectLights = effectCount;
            stats.particles = data.particleCount;
            stats.hudQuads = data.hudCount;
            return data;
        }

        // -----------------------------------------------------------------------------------------
        //  Descriptor binding
        // -----------------------------------------------------------------------------------------
        const Buffer* FindBuffer(const FrameContext& frame, std::string_view name) const {
            if (name == "u_Frame") return &frame.uniforms;
            if (name == "u_Grid") return &voxels.grid;
            if (name == "u_Occ") return &voxels.occ;
            if (name == "u_Ids") return &voxels.ids;
            if (name == "u_Liquid") return &voxels.liquid;
            if (name == "u_Materials") return &voxels.materials;
            if (name == "u_Instances") return &frame.instances;
            if (name == "u_Bvh") return &frame.bvh;
            if (name == "u_DrawList") return &frame.drawList;
            if (name == "u_Lights") return &frame.lights;
            if (name == "u_Particles") return &frame.particles;
            if (name == "u_Hud") return &frame.hud;
            if (name == "u_FogPuffs") return &frame.fogPuffs;
            if (name == "u_Map") return &mapGpu.buffer;
            return nullptr;
        }

        /**
         * Supplies every binding the pipeline reflects (by name), binds pipeline + set and sets
         * viewport / scissor. Returns false (nothing may be drawn) if anything is missing.
         */
        bool BindPipeline(FrameContext& frame, PipelineId id, VkExtent2D extent, std::span<const TextureBinding> textures) {
            const Pipeline& pipeline = GetPipeline(id);
            if (!pipeline.IsValid()) return false;

            DescriptorWriter writer(*device, frame.descriptorPool, pipeline);
            bool complete = true;
            for (const ShaderBinding& binding : pipeline.Bindings()) {
                bool found = false;
                if (binding.type == BindingType::UniformBuffer || binding.type == BindingType::StorageBuffer) {
                    if (const Buffer* buffer = FindBuffer(frame, binding.name); buffer != nullptr && *buffer) {
                        writer.Buffer(binding.name, *buffer);
                        found = true;
                    }
                } else if (binding.type == BindingType::CombinedImageSampler) {
                    for (const TextureBinding& texture : textures) {
                        if (texture.name == binding.name) {
                            writer.Texture(binding.name, texture.view, texture.sampler);
                            found = true;
                            break;
                        }
                    }
                }
                if (!found) {
                    complete = false;
                    if (ReportOnce(std::format("binding/{}/{}", pipeline.Name(), binding.name))) {
                        Log::Error("Renderer: pipeline '{}' declares binding {} '{}' which the renderer does not provide",
                                   pipeline.Name(), binding.binding, binding.name);
                    }
                }
            }
            if (!complete || !writer.Bind(frame.cmd)) return false;
            SetViewportScissor(frame.cmd, extent);
            return true;
        }

        // -----------------------------------------------------------------------------------------
        //  Passes
        // -----------------------------------------------------------------------------------------
        void PassGBuffer(FrameContext& frame, const FrameData& data) {
            const VkCommandBuffer cmd = frame.cmd;
            const uint32_t cur = parity;
            BeginPass(frame, Pass::GBuffer);
            TransitionImage(cmd, targets.gMaterial, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            TransitionImage(cmd, targets.gNormal[cur], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            TransitionImage(cmd, targets.gVelocity, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            TransitionImage(cmd, targets.depth[cur], VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);

            const std::array<VkRenderingAttachmentInfo, 3> colors = {
                ColorClear(targets.gMaterial, ClearUint(0)),
                ColorClear(targets.gNormal[cur], kClearNormal),
                ColorClear(targets.gVelocity, kClearZero),
            };
            const VkRenderingAttachmentInfo depth = Attachment(targets.depth[cur].view, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL,
                                                               VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, ClearDepth(0.0f));
            BeginRendering(cmd, targets.render, colors, &depth);
            if (data.drawWorld && BindPipeline(frame, data.underwater ? PipelineId::GBufferWorldWater : PipelineId::GBufferWorld, targets.render, {})) {
                vkCmdDraw(cmd, 3, 1, 0, 0);
            }
            if (data.frontCount != 0 && BindPipeline(frame, PipelineId::GBufferObjectFront, targets.render, {})) {
                vkCmdDraw(cmd, 36, data.frontCount, 0, 0);
            }
            if (data.insideCount != 0 && BindPipeline(frame, PipelineId::GBufferObjectInside, targets.render, {})) {
                vkCmdDraw(cmd, 36, data.insideCount, 0, data.frontCount);
            }
            vkCmdEndRendering(cmd);
            EndPass(frame, Pass::GBuffer);
        }

        void PassLighting(FrameContext& frame, const FrameData& data) {
            const VkCommandBuffer cmd = frame.cmd;
            const uint32_t cur = parity;
            const uint32_t prev = 1 - parity;
            BeginPass(frame, Pass::Lighting);
            TransitionImage(cmd, targets.gMaterial, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.gNormal[cur], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.gVelocity, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.depth[cur], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.lighting[prev], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.lightCount[prev], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.depth[prev], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.gNormal[prev], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.lighting[cur], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            TransitionImage(cmd, targets.lightCount[cur], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

            const std::array<VkRenderingAttachmentInfo, 2> colors = {
                ColorClear(targets.lighting[cur], kClearZero),
                ColorClear(targets.lightCount[cur], kClearZero),
            };
            const std::array<TextureBinding, 8> textures = {
                TextureBinding{"u_GMaterial", targets.gMaterial.view, nearestSampler},
                TextureBinding{"u_GNormal", targets.gNormal[cur].view, nearestSampler},
                TextureBinding{"u_GDepth", targets.depth[cur].view, nearestSampler},
                TextureBinding{"u_GVelocity", targets.gVelocity.view, nearestSampler},
                TextureBinding{"u_PrevLighting", targets.lighting[prev].view, linearSampler},
                TextureBinding{"u_PrevLightCount", targets.lightCount[prev].view, linearSampler},
                TextureBinding{"u_PrevDepth", targets.depth[prev].view, nearestSampler},
                TextureBinding{"u_PrevNormal", targets.gNormal[prev].view, nearestSampler},
            };
            BeginRendering(cmd, targets.render, colors, nullptr);
            if (BindPipeline(frame, data.underwater ? PipelineId::LightingWater : PipelineId::Lighting, targets.render, textures)) vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRendering(cmd);
            EndPass(frame, Pass::Lighting);
        }

        void PassComposite(FrameContext& frame, const FrameData& data) {
            const VkCommandBuffer cmd = frame.cmd;
            const uint32_t cur = parity;
            BeginPass(frame, Pass::Composite);
            TransitionImage(cmd, targets.lighting[cur], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.lightCount[cur], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.hdr, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

            const std::array<VkRenderingAttachmentInfo, 1> colors = {ColorClear(targets.hdr, kClearZero)};
            const std::array<TextureBinding, 6> textures = {
                TextureBinding{"u_GMaterial", targets.gMaterial.view, nearestSampler},
                TextureBinding{"u_GNormal", targets.gNormal[cur].view, nearestSampler},
                TextureBinding{"u_GDepth", targets.depth[cur].view, nearestSampler},
                TextureBinding{"u_LandTint", landTintGpu.image.view, linearSampler},
                TextureBinding{"u_Lighting", targets.lighting[cur].view, nearestSampler},
                TextureBinding{"u_LightCount", targets.lightCount[cur].view, nearestSampler},
            };
            BeginRendering(cmd, targets.render, colors, nullptr);
            const PipelineId composite = data.underwater                          ? PipelineId::CompositeWater
                                         : settings.fogPreset == FogPreset::Off ? PipelineId::Composite
                                                                                : PipelineId::CompositeFog;
            if (BindPipeline(frame, composite, targets.render, textures)) vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRendering(cmd);
            EndPass(frame, Pass::Composite);
        }

        void PassParticles(FrameContext& frame, const FrameData& data) {
            const VkCommandBuffer cmd = frame.cmd;
            const uint32_t cur = parity;
            BeginPass(frame, Pass::Particles);
            if (data.particleCount != 0) {
                TransitionImage(cmd, targets.hdr, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                TransitionImage(cmd, targets.depth[cur], VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL);
                const std::array<VkRenderingAttachmentInfo, 1> colors = {
                    Attachment(targets.hdr.view, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ATTACHMENT_LOAD_OP_LOAD,
                               VK_ATTACHMENT_STORE_OP_STORE, kClearZero),
                };
                // Read-only depth: tested, never written, so nothing has to be stored.
                const VkRenderingAttachmentInfo depth = Attachment(targets.depth[cur].view, VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_OPTIMAL,
                                                                   VK_ATTACHMENT_LOAD_OP_LOAD, VK_ATTACHMENT_STORE_OP_NONE, ClearDepth(0.0f));
                BeginRendering(cmd, targets.render, colors, &depth);
                if (BindPipeline(frame, PipelineId::Particles, targets.render, {})) vkCmdDraw(cmd, 6, data.particleCount, 0, 0);
                vkCmdEndRendering(cmd);
            }
            EndPass(frame, Pass::Particles);
        }

        void PassTaa(FrameContext& frame) {
            const VkCommandBuffer cmd = frame.cmd;
            const uint32_t cur = parity;
            const uint32_t prev = 1 - parity;
            BeginPass(frame, Pass::Taa);
            TransitionImage(cmd, targets.hdr, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.taa[prev], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.gVelocity, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.depth[cur], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.taa[cur], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);

            const std::array<VkRenderingAttachmentInfo, 1> colors = {ColorClear(targets.taa[cur], kClearZero)};
            const std::array<TextureBinding, 4> textures = {
                TextureBinding{"u_Color", targets.hdr.view, nearestSampler},
                TextureBinding{"u_History", targets.taa[prev].view, linearSampler},
                TextureBinding{"u_GVelocity", targets.gVelocity.view, nearestSampler},
                TextureBinding{"u_GDepth", targets.depth[cur].view, nearestSampler},
            };
            BeginRendering(cmd, targets.render, colors, nullptr);
            if (BindPipeline(frame, PipelineId::Taa, targets.render, textures)) vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRendering(cmd);
            EndPass(frame, Pass::Taa);
        }

        /// exposure.md [eye-2]: the TAA output's log2 luminance into the 24 x 14 luma target, copied to this frame's readback
        /// buffer (ReadLuma takes it when the slot comes round again, two frames later).
        void PassLuma(FrameContext& frame) {
            const VkCommandBuffer cmd = frame.cmd;
            const uint32_t cur = parity;
            BeginPass(frame, Pass::Luma);   // timestamps either way: a pool with unwritten queries reports no time at all
            if (!settings.eyeAdaptation) {
                EndPass(frame, Pass::Luma);
                return;
            }
            TransitionImage(cmd, targets.taa[cur], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.depth[cur], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            TransitionImage(cmd, targets.luma, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            const std::array<VkRenderingAttachmentInfo, 1> colors = {ColorClear(targets.luma, kClearZero)};
            const std::array<TextureBinding, 2> textures = {
                TextureBinding{"u_LumaSource", targets.taa[cur].view, linearSampler},
                TextureBinding{"u_GDepth", targets.depth[cur].view, nearestSampler},
            };
            BeginRendering(cmd, kLumaExtent, colors, nullptr);
            const bool drawn = BindPipeline(frame, PipelineId::Luma, kLumaExtent, textures);
            if (drawn) vkCmdDraw(cmd, 3, 1, 0, 0);
            vkCmdEndRendering(cmd);
            if (drawn) {
                TransitionImage(cmd, targets.luma, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                VkBufferImageCopy region{};
                region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                region.imageSubresource.layerCount = 1;
                region.imageExtent = VkExtent3D{kLumaExtent.width, kLumaExtent.height, 1};
                vkCmdCopyImageToBuffer(cmd, targets.luma.handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, frame.lumaReadback.handle, 1, &region);
                frame.lumaPending = true;
            }
            EndPass(frame, Pass::Luma);
        }

        /// The slot's fence has signalled: its luma copy (if any) is the measure of the frame two frames ago.
        void ReadLuma(FrameContext& frame) {
            if (!frame.lumaPending || !frame.lumaReadback) return;
            frame.lumaPending = false;
            vmaInvalidateAllocation(device->Allocator(), frame.lumaReadback.allocation, 0, VK_WHOLE_SIZE);
            const auto* halves = static_cast<const uint16_t*>(frame.lumaReadback.mapped);
            lumaTexels.resize(static_cast<size_t>(fx::kLumaWidth) * fx::kLumaHeight);
            for (size_t i = 0; i < lumaTexels.size(); ++i) lumaTexels[i] = glm::unpackHalf1x16(halves[i]);
            ++lumaSerial;
        }

        /// The backbuffer must already be in COLOR_ATTACHMENT_OPTIMAL. Tone-mapped image, then the
        /// HUD quads, then ImGui, in one rendering scope; each has its own timestamp interval.
        void PassPresent(FrameContext& frame, const FrameData& data, VkImageView backbufferView) {
            const VkCommandBuffer cmd = frame.cmd;
            const uint32_t cur = parity;
            BeginPass(frame, Pass::Present);
            TransitionImage(cmd, targets.taa[cur], VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

            const std::array<VkRenderingAttachmentInfo, 1> colors = {
                Attachment(backbufferView, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_ATTACHMENT_LOAD_OP_CLEAR,
                           VK_ATTACHMENT_STORE_OP_STORE, ClearFloat(0.0f, 0.0f, 0.0f, 1.0f)),
            };
            const std::array<TextureBinding, 1> textures = {TextureBinding{"u_Color", targets.taa[cur].view, linearSampler}};
            BeginRendering(cmd, targets.output, colors, nullptr);
            if (BindPipeline(frame, PipelineId::Present, targets.output, textures)) vkCmdDraw(cmd, 3, 1, 0, 0);
            EndPass(frame, Pass::Present);

            BeginPass(frame, Pass::Hud);
            if (data.hudCount != 0 && BindPipeline(frame, PipelineId::Hud, targets.output, {})) vkCmdDraw(cmd, 6, data.hudCount, 0, 0);
            EndPass(frame, Pass::Hud);

            BeginPass(frame, Pass::Imgui);
            if (ui != nullptr) {
                SetViewportScissor(cmd, targets.output);
                ui->Draw(cmd);
            }
            EndPass(frame, Pass::Imgui);
            vkCmdEndRendering(cmd);
        }

        // -----------------------------------------------------------------------------------------
        //  Screenshot
        // -----------------------------------------------------------------------------------------
        void RecordScreenshotCopy(VkCommandBuffer cmd, VkImage backbuffer, const Buffer& readback) {
            VkBufferImageCopy region{};
            region.bufferOffset = 0;
            region.bufferRowLength = 0;
            region.bufferImageHeight = 0;
            region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            region.imageSubresource.mipLevel = 0;
            region.imageSubresource.baseArrayLayer = 0;
            region.imageSubresource.layerCount = 1;
            region.imageOffset = VkOffset3D{0, 0, 0};
            region.imageExtent = VkExtent3D{targets.output.width, targets.output.height, 1};
            vkCmdCopyImageToBuffer(cmd, backbuffer, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.handle, 1, &region);
        }

        /// The frame that filled `readback` must have finished executing.
        void WriteScreenshot(const Buffer& readback) {
            const uint32_t width = targets.output.width;
            const uint32_t height = targets.output.height;
            const size_t bytes = static_cast<size_t>(width) * height * 4;
            vmaInvalidateAllocation(device->Allocator(), readback.allocation, 0, VK_WHOLE_SIZE);

            std::vector<uint8_t> pixels(bytes);
            std::memcpy(pixels.data(), readback.mapped, bytes);
            const bool bgra = backbufferFormat == VK_FORMAT_B8G8R8A8_UNORM || backbufferFormat == VK_FORMAT_B8G8R8A8_SRGB;
            double sum = 0.0;
            for (size_t i = 0; i < bytes; i += 4) {
                if (bgra) std::swap(pixels[i], pixels[i + 2]);
                pixels[i + 3] = 255;
                sum += 0.2126 * pixels[i] + 0.7152 * pixels[i + 1] + 0.0722 * pixels[i + 2];
            }
            if (bytes > 0) stats.screenshotMean = static_cast<float>(sum / (static_cast<double>(bytes / 4) * 255.0));

            std::error_code ec;
            if (screenshotPath.has_parent_path()) std::filesystem::create_directories(screenshotPath.parent_path(), ec);
            const std::string file = screenshotPath.string();
            if (stbi_write_png(file.c_str(), static_cast<int>(width), static_cast<int>(height), 4, pixels.data(),
                               static_cast<int>(width * 4)) != 0) {
                Log::Info("Screenshot saved: {} ({}x{})", file, width, height);
            } else {
                Log::Error("Screenshot: writing '{}' failed", file);
            }
        }

        // -----------------------------------------------------------------------------------------
        //  Frame
        // -----------------------------------------------------------------------------------------
        void UpdateMemoryStats() {
            uint64_t bytes = voxels.occ.size + voxels.ids.size + voxels.liquid.size + voxels.grid.size + voxels.materials.size + mapGpu.buffer.size;
            for (const FrameContext& frame : frames) {
                bytes += frame.uniforms.size + frame.instances.size + frame.bvh.size + frame.drawList.size + frame.lights.size +
                         frame.particles.size + frame.hud.size + frame.fogPuffs.size + frame.staging.size + frame.lumaReadback.size;
            }
            targets.ForEach([&bytes](Image& image) {
                if (image) bytes += static_cast<uint64_t>(image.extent.width) * image.extent.height * BytesPerPixel(image.format);
            });
            stats.gpuMemoryBytes = bytes;
        }

        /// A recorded frame was not executed: resynchronise everything the recording assumed.
        void RecoverFailedSubmit(FrameContext& frame, const FrameInput& input, Buffer& readback) {
            device->WaitIdle();
            const VkDevice dev = device->Handle();
            DestroyBuffer(*device, readback);
            frame.lumaPending = false;   // the copy did not run
            // The fence may be unsignalled and the acquire semaphore signalled: replace both.
            if (frame.fence != VK_NULL_HANDLE) vkDestroyFence(dev, frame.fence, nullptr);
            if (frame.imageAcquired != VK_NULL_HANDLE) vkDestroySemaphore(dev, frame.imageAcquired, nullptr);
            frame.fence = VK_NULL_HANDLE;
            frame.imageAcquired = VK_NULL_HANDLE;
            if (!CreateSyncObjects(frame)) Log::Error("Renderer: recreating frame synchronisation objects failed");
            swapchainDirty = !headless;
            InvalidateVoxelMirror(*input.store);
            RecreateTargets();   // tracked image layouts no longer match the GPU
        }

        bool RenderFrame(const FrameInput& input) {
            if (!initialized) return false;
            if (input.store == nullptr || input.materials == nullptr) {
                if (ReportOnce("frame-input")) Log::Error("Renderer: FrameInput::store and FrameInput::materials are required");
                return false;
            }
            stats.fenceWaitMs = 0.0f;   // a skipped frame reports no wait
            if (!PrepareSurface()) return false;

            const VkDevice dev = device->Handle();
            FrameContext& frame = frames[frameSlot];
            if (frame.fence == VK_NULL_HANDLE || frame.imageAcquired == VK_NULL_HANDLE) {
                if (!CreateSyncObjects(frame)) return false;
            }
            // The wait for the GPU is timed on its own (perf.md M0): the RenderFrame scope below is CPU work only.
            const auto waitStart = std::chrono::steady_clock::now();
            const VkResult waited = vkWaitForFences(dev, 1, &frame.fence, VK_TRUE, std::numeric_limits<uint64_t>::max());
            stats.fenceWaitMs = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - waitStart).count();
            Profiler::AddSample("Renderer: fence wait", stats.fenceWaitMs);
            if (waited != VK_SUCCESS) {
                Log::Error("Renderer: waiting for the frame fence failed");
                return false;
            }
            ProfileScope profile("Renderer::RenderFrame");
            // Nothing recorded by this slot is in use any more.
            frame.deletions.Flush();
            CollectTimings(frame);
            ReadLuma(frame);

            if (vkResetCommandPool(dev, frame.commandPool, 0) != VK_SUCCESS ||
                vkResetDescriptorPool(dev, frame.descriptorPool, 0) != VK_SUCCESS) {
                Log::Error("Renderer: resetting the frame pools failed");
                return false;
            }
            VkCommandBufferBeginInfo beginInfo{};
            beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
            beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
            if (vkBeginCommandBuffer(frame.offscreenCmd, &beginInfo) != VK_SUCCESS) {
                Log::Error("Renderer: beginning the command buffer failed");
                return false;
            }
            frame.cmd = frame.offscreenCmd;
            VkCommandBuffer cmd = frame.cmd;

            // Acquire after everything that can fail without side effects: an unsubmitted command
            // buffer is simply reset next time, an acquired image would have to be presented.
            uint32_t imageIndex = 0;
            if (!headless && !swapchain.Acquire(frame.imageAcquired, imageIndex)) {
                RecreateSurface();
                return false;
            }

            if (frame.queryPool != VK_NULL_HANDLE) vkCmdResetQueryPool(cmd, frame.queryPool, 0, kQueryCount);

            BeginPass(frame, Pass::Upload);
            SyncLandTint(frame, input.landTint);
            SyncVoxelData(frame, input);
            EndPass(frame, Pass::Upload);
            if (targets.needsClear) ClearHistoryTargets(cmd);

            const Camera camera = SanitizeCamera(input.camera);
            const FrameData data = BuildFrameData(frame, input, camera);

            PassGBuffer(frame, data);
            PassLighting(frame, data);
            PassComposite(frame, data);
            PassParticles(frame, data);
            PassTaa(frame);
            PassLuma(frame);

            // --- present pass + screenshot: the second batch, the only one that waits for the image ---
            Buffer readback;
            if (screenshotRequested) {
                readback = CreateBuffer(*device, static_cast<VkDeviceSize>(targets.output.width) * targets.output.height * 4, 0,
                                        BufferKind::Readback, "Screenshot readback");
                if (!readback) {
                    Log::Error("Screenshot: the readback buffer could not be created");
                    screenshotRequested = false;
                }
            }
            if (vkEndCommandBuffer(cmd) != VK_SUCCESS || vkBeginCommandBuffer(frame.presentCmd, &beginInfo) != VK_SUCCESS) {
                Log::Error("Renderer: ending the offscreen command buffer or beginning the present one failed");
                RecoverFailedSubmit(frame, input, readback);
                return false;
            }
            frame.cmd = frame.presentCmd;
            cmd = frame.cmd;
            if (headless) {
                TransitionImage(cmd, targets.backbuffer, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
                PassPresent(frame, data, targets.backbuffer.view);
                if (readback) {
                    TransitionImage(cmd, targets.backbuffer, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                    RecordScreenshotCopy(cmd, targets.backbuffer.handle, readback);
                }
            } else {
                const VkImage image = swapchain.Image(imageIndex);
                VkImageLayout layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                TransitionAcquiredImage(cmd, image);   // after the image-acquired wait (submit, colour output)
                PassPresent(frame, data, swapchain.View(imageIndex));
                if (readback) {
                    TransitionImage(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
                    layout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                    RecordScreenshotCopy(cmd, image, readback);
                }
                TransitionImage(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, layout, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
            }

            // --- submit ----------------------------------------------------------------------------
            if (vkEndCommandBuffer(cmd) != VK_SUCCESS) {
                Log::Error("Renderer: ending the command buffer failed");
                RecoverFailedSubmit(frame, input, readback);
                return false;
            }
            std::array<VkCommandBufferSubmitInfo, 2> commandInfo{};
            commandInfo[0].sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
            commandInfo[0].commandBuffer = frame.offscreenCmd;
            commandInfo[1].sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
            commandInfo[1].commandBuffer = frame.presentCmd;

            // Two batches (perf.md P1). A semaphore wait holds back every command of its batch at the wait's stage,
            // so the offscreen passes (uploads, gbuffer, lighting, composite, particles, TAA) go in a first batch
            // that waits for nothing and run while the image is still being acquired; only the second batch
            // (present, HUD, ImGui, screenshot copy) waits for it, at colour output. The image's first transition is
            // ordered after that wait (TransitionAcquiredImage); barriers in the second batch see the first one's
            // writes (submission order). The fence covers both.
            VkSemaphoreSubmitInfo waitInfo{};
            waitInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
            waitInfo.semaphore = frame.imageAcquired;
            waitInfo.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            VkSemaphoreSubmitInfo signalInfo{};
            signalInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
            signalInfo.semaphore = headless ? VK_NULL_HANDLE : renderFinished[imageIndex];
            signalInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;

            std::array<VkSubmitInfo2, 2> submits{};
            for (uint32_t i = 0; i < 2; ++i) {
                submits[i].sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
                submits[i].commandBufferInfoCount = 1;
                submits[i].pCommandBufferInfos = &commandInfo[i];
            }
            if (!headless) {
                submits[1].waitSemaphoreInfoCount = 1;
                submits[1].pWaitSemaphoreInfos = &waitInfo;
                submits[1].signalSemaphoreInfoCount = 1;
                submits[1].pSignalSemaphoreInfos = &signalInfo;
            }
            vkResetFences(dev, 1, &frame.fence);
            const VkResult submitted = vkQueueSubmit2(device->GraphicsQueue(), static_cast<uint32_t>(submits.size()),
                                                      submits.data(), frame.fence);
            if (submitted != VK_SUCCESS) {
                Log::Error("Renderer: queue submission failed (VkResult {})", static_cast<int>(submitted));
                RecoverFailedSubmit(frame, input, readback);
                return false;
            }
            frame.queriesPending = frame.queryPool != VK_NULL_HANDLE;

            if (!headless && !swapchain.Present(renderFinished[imageIndex], imageIndex)) {
                swapchainDirty = true;   // recreated at the start of the next frame
            }

            if (readback) {
                if (vkWaitForFences(dev, 1, &frame.fence, VK_TRUE, std::numeric_limits<uint64_t>::max()) == VK_SUCCESS) {
                    WriteScreenshot(readback);
                } else {
                    Log::Error("Screenshot: waiting for the frame failed");
                }
                DestroyBuffer(*device, readback);   // the frame has finished (or the device is lost)
                screenshotRequested = false;
            }

            // --- bookkeeping -----------------------------------------------------------------------
            prevCamera = camera;
            prevAspect = static_cast<float>(targets.render.width) / static_cast<float>(targets.render.height);
            historyValid = true;
            parity = 1 - parity;
            frameSlot = (frameSlot + 1) % kFramesInFlight;

            stats.renderSize = glm::uvec2(targets.render.width, targets.render.height);
            stats.outputSize = glm::uvec2(targets.output.width, targets.output.height);
            stats.frameIndex = frameIndex;
            UpdateMemoryStats();
            ++frameIndex;
            return true;
        }

        // -----------------------------------------------------------------------------------------
        //  Lifetime
        // -----------------------------------------------------------------------------------------
        bool Initialize(Device& dev, Window* win, uint32_t width, uint32_t height, uint32_t chunkCapacity, const RenderSettings& initial) {
            if (initialized || device != nullptr) {
                Log::Error("Renderer::Initialize: already initialised");
                return false;
            }
            if (!dev.IsInitialized()) {
                Log::Error("Renderer::Initialize: the device is not initialised");
                return false;
            }
            if (win != nullptr && dev.IsHeadless()) {
                Log::Error("Renderer::Initialize: a window was given but the device was created headless");
                return false;
            }
            device = &dev;
            window = win;
            headless = win == nullptr;
            settings = initial;
            stats = RenderStats{};
            for (uint32_t i = 0; i < kPassCount; ++i) {
                stats.passes.push_back(PassTiming{kPassNames[i], 0.0f});
                profilerNames[i] = std::format("GPU: {}", kPassNames[i]);
            }
            frameSlot = 0;
            frameIndex = 0;
            parity = 0;
            historyValid = false;
            swapchainDirty = false;
            screenshotRequested = false;
            reported.clear();

            if (headless) {
                outputExtent = VkExtent2D{width, height};
                backbufferFormat = kHeadlessFormat;
            } else {
                const glm::ivec2 size = win->FramebufferSize();
                const uint32_t w = size.x > 0 ? static_cast<uint32_t>(size.x) : width;
                const uint32_t h = size.y > 0 ? static_cast<uint32_t>(size.y) : height;
                if (w == 0 || h == 0 || !swapchain.Create(dev, w, h, settings.present)) {
                    Log::Error("Renderer::Initialize: the swapchain could not be created");
                    return false;
                }
                appliedPresent = settings.present;
                outputExtent = swapchain.Extent();
                backbufferFormat = swapchain.Format();
                if (!CreateRenderFinished()) return false;
            }
            if (outputExtent.width == 0 || outputExtent.height == 0) {
                Log::Error("Renderer::Initialize: the output size must not be zero");
                return false;
            }

            nearestSampler = CreateSampler(dev, VK_FILTER_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
            linearSampler = CreateSampler(dev, VK_FILTER_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE);
            if (nearestSampler == VK_NULL_HANDLE || linearSampler == VK_NULL_HANDLE) return false;

            DetectTimestampSupport();
            if (!CreateFrames()) {
                Log::Error("Renderer::Initialize: the per-frame resources could not be created");
                return false;
            }
            if (!CreateVoxelStore(chunkCapacity)) {
                Log::Error("Renderer::Initialize: the GPU voxel store could not be created ({} chunk slots)", chunkCapacity);
                return false;
            }
            if (!RecreateTargets()) return false;
            pipelines = BuildPipelines(backbufferFormat);
            if (!pipelines) return false;

            initialized = true;
            UpdateMemoryStats();
            stats.renderSize = glm::uvec2(targets.render.width, targets.render.height);
            stats.outputSize = glm::uvec2(targets.output.width, targets.output.height);
            Log::Info("Renderer: {} mode, output {}x{}, render {}x{}, {} chunk slots, {:.1f} MiB GPU memory",
                      headless ? "headless" : "windowed", outputExtent.width, outputExtent.height, targets.render.width,
                      targets.render.height, chunkCapacity, static_cast<double>(stats.gpuMemoryBytes) / (1024.0 * 1024.0));
            return true;
        }

        void Shutdown() {
            if (device == nullptr) return;
            const bool deviceAlive = device->IsInitialized() && device->Handle() != VK_NULL_HANDLE;
            if (deviceAlive) device->WaitIdle();

            // Reverse order of creation.
            pipelines.reset();
            DestroyTargets();
            DestroyVoxelStore();
            DestroyFrames(deviceAlive);
            if (deviceAlive) {
                if (linearSampler != VK_NULL_HANDLE) vkDestroySampler(device->Handle(), linearSampler, nullptr);
                if (nearestSampler != VK_NULL_HANDLE) vkDestroySampler(device->Handle(), nearestSampler, nullptr);
            }
            linearSampler = VK_NULL_HANDLE;
            nearestSampler = VK_NULL_HANDLE;
            DestroyRenderFinished();
            swapchain.Destroy();

            initialized = false;
            device = nullptr;
            window = nullptr;
            ui = nullptr;
            historyValid = false;
            screenshotRequested = false;
            outputExtent = VkExtent2D{0, 0};
        }
    };

    // =============================================================================================
    //  Renderer
    // =============================================================================================
    bool ParseFogPreset(std::string_view name, FogPreset& out) {
        for (FogPreset preset : {FogPreset::Off, FogPreset::Low, FogPreset::Medium, FogPreset::High}) {
            if (name == FogPresetName(preset)) {
                out = preset;
                return true;
            }
        }
        return false;
    }

    const char* FogPresetName(FogPreset preset) {
        switch (preset) {
        case FogPreset::Off: return "off";
        case FogPreset::Low: return "low";
        case FogPreset::Medium: return "medium";
        case FogPreset::High: return "high";
        }
        return "low";
    }

    Renderer::Renderer() : m_Impl(std::make_unique<Impl>()) {}

    Renderer::~Renderer() { Shutdown(); }

    bool Renderer::Initialize(Device& device, Window* window, uint32_t width, uint32_t height, uint32_t chunkCapacity,
                              const RenderSettings& settings) {
        if (m_Impl->Initialize(device, window, width, height, chunkCapacity, settings)) return true;
        if (!m_Impl->initialized) m_Impl->Shutdown();   // release whatever a failed start-up created
        return false;
    }

    void Renderer::Shutdown() { m_Impl->Shutdown(); }

    bool Renderer::IsInitialized() const { return m_Impl->initialized; }

    RenderSettings& Renderer::Settings() { return m_Impl->settings; }

    const RenderStats& Renderer::Stats() const { return m_Impl->stats; }

    void Renderer::SetUiLayer(UiLayer* ui) { m_Impl->ui = ui; }

    bool Renderer::RenderFrame(const FrameInput& input) { return m_Impl->RenderFrame(input); }

    std::span<const float> Renderer::LumaReadback(uint64_t& serial) const {
        serial = m_Impl->lumaSerial;
        return m_Impl->lumaTexels;
    }

    void Renderer::RequestScreenshot(const std::filesystem::path& file) {
        if (file.empty()) {
            Log::Warn("Renderer::RequestScreenshot: empty file name");
            return;
        }
        m_Impl->screenshotPath = file;
        m_Impl->screenshotRequested = true;
    }

    bool Renderer::ReloadShaders() { return m_Impl->ReloadShaders(); }

    const char* Renderer::PresentModeLabel() const {
        const Impl& s = *m_Impl;
        if (s.headless || !s.swapchain.IsValid()) return "headless";
        return PresentModeName(s.swapchain.PresentMode());
    }

    VkFormat Renderer::BackbufferFormat() const { return m_Impl->backbufferFormat; }

    uint32_t Renderer::BackbufferImageCount() const {
        return (m_Impl->headless || !m_Impl->swapchain.IsValid()) ? 1u : m_Impl->swapchain.ImageCount();
    }

    glm::uvec2 Renderer::OutputSize() const { return {m_Impl->outputExtent.width, m_Impl->outputExtent.height}; }
}
