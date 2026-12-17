// =============================================================================
//  VORTEX shader common declarations (GPU only)
// =============================================================================
//  THE CONTRACT between the renderer (C++) and every shader:
//    * the per-frame uniform block (mirrors graphics::FrameUniforms, std140, only
//      mat4 / vec4 / ivec4 members so C++ and GLSL layouts are identical by construction),
//    * the binding numbers of all buffers (set 0),
//    * the layout of the G-buffer,
//    * the accessor macros that plug the scene buffers into shared/trace.glsl.
//
//  A shader #defines which resources it needs BEFORE including this file:
//      VX_NEED_TRACE       world grid + chunk occupancy + chunk ids + instances + BVH
//      VX_NEED_MATERIALS   material table
//      VX_NEED_INSTANCES   instance table (implied by VX_NEED_TRACE)
//      VX_NEED_DRAW_LIST   instance draw list (object rasterisation)
//      VX_NEED_LIGHTS      point lights
//      VX_NEED_PARTICLES   particle instances
//      VX_NEED_HUD         HUD quads (game interface, drawn after tone mapping)
//      VX_NEED_FOG_PUFFS   blast-dust puffs (fog.md stage 1)
//      VX_NEED_MAP         the map image (map quads of the HUD, docs/design/map.md)
//  Only declared resources end up in the pipeline layout (layouts are reflected from SPIR-V),
//  and the renderer binds resources BY NAME (u_Frame, u_Grid, ...), so names here matter.
//
//  Textures use bindings 16.. and are declared by each pass itself.
//  Unit tests (tests/graphics/ContractTests) verify the offsets and constants below against C++.
// =============================================================================
#ifndef VX_COMMON_GLSL
#define VX_COMMON_GLSL

#include "shared/vx_glsl.glsl"

// ---- Per-frame uniforms -------------------------------------------------------------------
// Spaces: "render space" = world metres relative to the minimum corner of the streaming
// window (so coordinates stay small and precise anywhere in the world).
layout(set = 0, binding = 0, std140) uniform FrameUniforms {
    mat4 viewProj;               // render space -> clip, with TAA jitter (reverse-Z, infinite far)
    mat4 viewProjNoJitter;       // same without jitter (motion vectors)
    mat4 prevViewProjNoJitter;   // previous frame's, expressed in the CURRENT render space
    vec4 cameraPos;              // xyz = camera position (render space, m), w = near plane distance (m)
    vec4 cameraRight;            // xyz = unit right   * tan(fovX / 2)
    vec4 cameraUp;               // xyz = unit up      * tan(fovY / 2)
    vec4 cameraForward;          // xyz = unit forward
    vec4 cameraPosVoxel;         // xyz = camera position in window-local voxel units, w = voxel size (m)
    vec4 renderSize;             // xy = render resolution (px), zw = 1 / resolution
    vec4 outputSize;             // xy = output resolution (px), zw = 1 / resolution
    vec4 jitter;                 // xy = this frame's jitter in NDC units, zw = horizontal edge fog start / end (m, 0 = off)
    vec4 sunDirection;           // xyz = unit vector TOWARDS the sun, w = tan(angular radius)
    vec4 sunRadiance;            // rgb = sun radiance (linear)
    vec4 skyZenith;              // rgb
    vec4 skyHorizon;             // rgb
    vec4 skyGround;              // rgb = colour of the lower hemisphere
    vec4 fogColor;               // rgb = fog colour, w = density (1/m)
    vec4 fogParams;              // x = height falloff (1/m), y = fog base height (render space y), z = start distance (m), w = max opacity
    vec4 ambientParams;          // x = ambient intensity, y = ambient/AO ray length (m), z = emissive scale, w = exposure
    vec4 temporalParams;         // x = max lighting history length (frames), y = TAA history weight (0..1), z = history valid (0/1), w = time (s)
    ivec4 gridSize;              // xyz = window size in chunks
    ivec4 gridMinChunk;          // xyz = absolute chunk coordinate of the window minimum
    ivec4 counts;                // x = instance count, y = BVH node count, z = light count, w = frame index
    ivec4 settings;              // x = feature flags (VX_FEATURE_*), y = debug view (VX_DEBUG_*), z = front-face draw count, w = HUD backdrop dim (0..255, present pass)
    vec4 playBounds;             // xy = min x / z, zw = max x / z of the session's play bounds (render space, m); zw <= xy: none (offline)
    ivec4 effectLights;          // x effect light count, y first record (two records per light in u_Lights after the shadowed ones), z water glow count, w first record (one per glow, after the effect lights; water.md)
    vec4 edgeVignette;           // x damage edge strength 0..1, yz its direction (screen, x right, y down; 0 = none), w direction share (present pass)
    vec4 edgeColour;             // rgb the edge's colour (display values: mixed in after the sRGB encoding), w 0
    vec4 fogSun;                 // x phase g, y sun in-scatter scale (0 = no lobe), z ambient scale, w fog top (zw: fog.md stage 2)
    vec4 fogMist;                // ground mist: x density d0 (1/m; 0 = none), y falloff k (1/m), z base (render space y), w start distance (m)
    vec4 fogLocal;               // x layer density, y dust scale, z cave density (xyz: fog.md stage 2), w largest added density (1/m)
    vec4 fogMap;                 // xy window min xz (render space), zw window size (m) (fog.md stage 2)
    vec4 fogWind;                // xy wind (m/s), z sim blend, w noise scale (fog.md stage 3)
    ivec4 fogCounts;             // x puff records in u_FogPuffs, y march segments (stage 2), z fog preset (0 off .. 3 high), w 0
    vec4 motionSpheres[16];      // where objects moved in the last 8 frames (render space): xyz centre, w radius (m); lighting.frag "Motion"
    ivec4 motionPairs[8];        // (light, sphere) pairs whose shadow can change: pair i in [i >> 2][i & 3] = light | sphere << 8
    ivec4 motionCounts;          // x spheres, y pairs, z the lighting history count kept where they touch, w 0
    vec4 lodParams;              // distance budgets (lighting.frag): x far period distance (m; 0 off), y D for AO / emissive / light shadows (m; 0 off), z fade start (fraction of D), w the look prototype (render-style.md; 0 none)
    vec4 skyLayer;               // ambient.md: x stars 0..1, y star turn (rad), z cloud cover 0..1 (0 = no clouds), w cloud darkness 0..1
    vec4 skyClouds;              // xy the cloud layer's offset under the camera (m, wrapped to the noise period), zw cos and sin of the star turn
    vec4 lightFloor;             // exposure.md: rgb the light floor (linear irradiance every lit surface gets, under cover too), w its scale (1; dark chambers [eye-3])
    vec4 landTintMap;            // land-detail.md: xy the ground colour map's corner in x / z (render space, m), zw 1 / its size (1/m)
    vec4 landTintParams;         // x strength 0..1 (0 = no map), y the render origin's world height (m), zw 0
    vec4 underwater;             // water.md: x id of the liquid the camera is in (0 = none), y metres from the camera up to its level, z share of the daylight that reaches the camera 0..1, w metres from the camera down to its bed
} u_Frame;

const int VX_MOTION_SPHERES = 16;
const int VX_MOTION_PAIRS   = 32;

const int VX_FEATURE_SUN_SHADOWS      = 1;
const int VX_FEATURE_AMBIENT_OCCLUSION = 2;
const int VX_FEATURE_EMISSIVE_LIGHT   = 4;    // ambient rays pick up light from emissive voxels
const int VX_FEATURE_LIGHT_SHADOWS    = 8;    // point light shadows
const int VX_FEATURE_TAA              = 16;
const int VX_FEATURE_FOG              = 32;
const int VX_FEATURE_SPATIAL_FILTER   = 64;   // edge-aware blur of the lighting buffer
const int VX_FEATURE_CHECKERBOARD     = 128;  // lighting traces half of the pixels per frame
const int VX_FEATURE_SKY_DETAIL      = 256;  // ambient.md: the second cloud octave (off: one octave, the cheap sky)
const int VX_FEATURE_WATER_DEPTH     = 512;  // water.md: the G-buffer pass probes the water column (off: opaque water)
const int VX_FEATURE_LAND_TINT       = 1024; // land-detail.md: natural ground takes the ground colour map

const int VX_DEBUG_NONE       = 0;
const int VX_DEBUG_ALBEDO     = 1;
const int VX_DEBUG_NORMAL     = 2;
const int VX_DEBUG_DEPTH      = 3;
const int VX_DEBUG_LIGHTING   = 4;   // accumulated irradiance only
const int VX_DEBUG_STEPS      = 5;   // traversal cost heat map
const int VX_DEBUG_MOTION     = 6;
const int VX_DEBUG_MATERIAL   = 7;

bool VxFeature(int flag) { return (u_Frame.settings.x & flag) != 0; }

// ---- Scene buffers --------------------------------------------------------------------------
struct VxMaterial {          // mirrors voxel::GpuMaterial (32 bytes)
    vec4 colorEmissive;      // rgb = albedo (linear), a = emissive strength
    vec4 params;             // x = roughness, y = metallic, z = per-voxel variation, w = surface kind (VX_MATERIAL_*)
};

// VxMaterial.params.w (voxel::kGpuMaterialSolid / kGpuMaterialLiquid / kGpuMaterialBurning); below 0: solid ground,
// minus its share of the ground colour map (Material::landTint, VxLandTintShare).
const float VX_MATERIAL_SOLID  = 0.0;
const float VX_MATERIAL_LIQUID = 1.0;    // water, lava: animated reflecting surface in the composite pass
const float VX_MATERIAL_BURNING = 2.0;   // fire stages: the emissive flickers in the composite pass
bool VxMaterialIsLiquid(vec4 params) { return abs(params.w - VX_MATERIAL_LIQUID) < 0.5; }
bool VxMaterialIsBurning(vec4 params) { return params.w > 1.5; }
bool VxMaterialIsGround(vec4 params) { return params.w < 0.0; }

struct VxInstance {          // mirrors voxel::GpuInstance (224 bytes)
    mat4 localToWorld;       // chunk-local voxel units -> render space
    mat4 worldToLocal;
    mat4 prevLocalToWorld;   // previous frame, in the CURRENT render space
    ivec4 boundsMinSlot;     // xyz = voxel bounds min, w = chunk slot
    ivec4 boundsMaxPalette;  // xyz = voxel bounds max (exclusive), w = palette * 256
};

struct VxBvhNode {           // mirrors voxel::GpuBvhNode (32 bytes)
    vec3 bmin; uint a;       // leaf: a = instance index, b != 0 ; inner: children a and a + 1, b == 0
    vec3 bmax; uint b;
};

struct VxLight {             // mirrors graphics::GpuLight (32 bytes)
    vec4 positionRadius;     // xyz = position (render space), w = radius of influence (m)
    vec4 colorSize;          // rgb = radiant intensity, a = source radius (m) for soft shadows
};

struct VxParticle {          // mirrors fx::GpuParticle (48 bytes)
    vec4 positionSize;       // xyz = position (render space), w = half size (m)
    vec4 color;              // linear rgb, a = opacity
    vec4 params;             // x = emissive multiplier, y = shape (0 square, 1 soft disc), z = unlit
};

struct VxHudQuad {           // mirrors vortex::HudQuad (32 bytes)
    vec4 rect;               // xy = top-left corner, zw = size (output pixels, y down)
    uvec4 data;              // x = colour (RGBA8, red in the low byte, display values), y = cells 0..31, z = cells 32..44, w = kind
};
// A HUD quad is covered by VX_HUD_CELLS_X x VX_HUD_CELLS_Y cells (row-major from the top-left,
// bit = row * VX_HUD_CELLS_X + column); a cell is drawn when its bit is set. Mirrors
// vortex::BitmapFont::kGlyphWidth / kGlyphHeight.
struct VxFogPuff {           // mirrors fx::GpuFogPuff (48 bytes)
    vec4 centerRadius;       // xyz = centre (render space, m), w = radius (m)
    vec4 colorDensity;       // rgb = dust colour (linear), w = density at the centre (1/m)
    vec4 pixelRect;          // x0, y0, x1, y1 in render pixels (gl_FragCoord); x1 <= x0: none
};

const int VX_HUD_CELLS_X = 5;
const int VX_HUD_CELLS_Y = 9;
// data.w & 0xFF: the quad's kind; bit 8 masks a map quad to its circle. Mirrors vortex::kHudKind* / kHudFlagCircle.
// A map quad's data.x holds texels per pixel x 256 (bits 0-15) and the opacity (bits 24-31), data.y / data.z the
// centre texel x / z in 1/16 texel (int32 bit patterns).
const uint VX_HUD_KIND_CELLS = 0u;
const uint VX_HUD_KIND_MAP_MINIMAP = 1u;
const uint VX_HUD_KIND_MAP_PARCHMENT = 2u;
const uint VX_HUD_FLAG_CIRCLE = 256u;
// u_Map's words (vortex::voxel::MapImage): a header, the minimap colours and the parchment inks by world material id,
// then one texel per metre: bits 0-15 height (decimetres), 16-23 the top id, 24 known, 25 explored.
const uint VX_MAP_HEADER_WORDS = 64u;
const uint VX_MAP_PALETTE_WORDS = 256u;
const uint VX_MAP_TEXELS = 576u;
const uint VX_MAP_KNOWN = 0x01000000u;
const uint VX_MAP_EXPLORED = 0x02000000u;

const uint VX_OCC_STRIDE = 1042u;    // uint32 words per chunk in u_Occ (voxel::kOccupancyWords)
const uint VX_LIQUID_STRIDE = 36u;   // uint32 words per chunk in u_Liquid (voxel::LiquidMasks)
const uint VX_ID_STRIDE  = 8192u;    // uint32 words per chunk in u_Ids (32768 ids, 4 per word)

#ifdef VX_NEED_TRACE
#define VX_NEED_INSTANCES
layout(set = 0, binding = 1, std430) readonly buffer WorldGridBuffer { uint data[]; } u_Grid;
layout(set = 0, binding = 2, std430) readonly buffer ChunkOccBuffer  { uint data[]; } u_Occ;
layout(set = 0, binding = 3, std430) readonly buffer ChunkIdBuffer   { uint data[]; } u_Ids;
layout(set = 0, binding = 6, std430) readonly buffer BvhBuffer       { VxBvhNode nodes[]; } u_Bvh;
#ifdef VX_UNDERWATER
layout(set = 0, binding = 13, std430) readonly buffer LiquidMaskBuffer { uint data[]; } u_Liquid;
#endif
#endif

#ifdef VX_NEED_MATERIALS
layout(set = 0, binding = 4, std430) readonly buffer MaterialBuffer  { VxMaterial materials[]; } u_Materials;
#endif

#ifdef VX_NEED_INSTANCES
layout(set = 0, binding = 5, std430) readonly buffer InstanceBuffer  { VxInstance instances[]; } u_Instances;
#endif

#ifdef VX_NEED_DRAW_LIST
layout(set = 0, binding = 7, std430) readonly buffer DrawListBuffer  { uint indices[]; } u_DrawList;
#endif

#ifdef VX_NEED_LIGHTS
layout(set = 0, binding = 8, std430) readonly buffer LightBuffer     { VxLight lights[]; } u_Lights;
#endif

#ifdef VX_NEED_PARTICLES
layout(set = 0, binding = 9, std430) readonly buffer ParticleBuffer  { VxParticle particles[]; } u_Particles;
#endif

#ifdef VX_NEED_HUD
layout(set = 0, binding = 10, std430) readonly buffer HudBuffer      { VxHudQuad quads[]; } u_Hud;
#endif

#ifdef VX_NEED_FOG_PUFFS
layout(set = 0, binding = 11, std430) readonly buffer FogPuffBuffer  { VxFogPuff puffs[]; } u_FogPuffs;
#endif
#ifdef VX_NEED_MAP
layout(set = 0, binding = 12, std430) readonly buffer MapBuffer      { uint words[]; } u_Map;
#endif

// ---- Accessors for shared/trace.glsl ---------------------------------------------------------
#ifdef VX_NEED_TRACE
#define VX_GRID_ENTRY(i)                 u_Grid.data[(i)]
#define VX_GRID_SIZE                     u_Frame.gridSize.xyz
#define VX_GRID_MIN_CHUNK                u_Frame.gridMinChunk.xyz
#define VX_GRID_ORIGIN                   vec3(0.0)
// u_Grid holds the cells, then one column-top word per column, then the content top
// (voxel::World::GridWords).
#define VX_GRID_CELL_COUNT               uint(u_Frame.gridSize.x * u_Frame.gridSize.y * u_Frame.gridSize.z)
#define VX_GRID_COLUMN_TOP(c)            u_Grid.data[VX_GRID_CELL_COUNT + (c)]
#define VX_GRID_CONTENT_TOP              u_Grid.data[VX_GRID_CELL_COUNT + uint(u_Frame.gridSize.x * u_Frame.gridSize.z)]
#define VX_GRID_REGION_TOP(r)            u_Grid.data[VX_GRID_CELL_COUNT + uint(u_Frame.gridSize.x * u_Frame.gridSize.z) + 1u + (r)]
#define VX_VOXEL_SIZE                    u_Frame.cameraPosVoxel.w
#define VX_INV_VOXEL_SIZE                (1.0 / u_Frame.cameraPosVoxel.w)
#define VX_OCC_WORD(slot, w)             u_Occ.data[(slot) * VX_OCC_STRIDE + (w)]
// water.md: the *_water.frag passes (#define VX_UNDERWATER) see through the camera's water. A constant 0 elsewhere: the
// test folds away and a camera in air pays nothing.
#ifdef VX_UNDERWATER
#define VX_SKIP_ID                       uint(u_Frame.underwater.x)
#define VX_LIQUID_WORD(slot, w)          u_Liquid.data[(slot) * VX_LIQUID_STRIDE + (w)]
#else
#define VX_SKIP_ID                       0u
#define VX_LIQUID_WORD(slot, w)          0u
#endif
#define VX_VOXEL_ID(slot, k)             ((u_Ids.data[(slot) * VX_ID_STRIDE + ((k) >> 2u)] >> (((k) & 3u) * 8u)) & 0xFFu)
#define VX_BVH_NODE_COUNT                uint(u_Frame.counts.y)
#define VX_BVH_MIN(n)                    u_Bvh.nodes[(n)].bmin
#define VX_BVH_MAX(n)                    u_Bvh.nodes[(n)].bmax
#define VX_BVH_A(n)                      u_Bvh.nodes[(n)].a
#define VX_BVH_B(n)                      u_Bvh.nodes[(n)].b
#define VX_INSTANCE_WORLD_TO_LOCAL(i)    u_Instances.instances[(i)].worldToLocal
#define VX_INSTANCE_BOUNDS_MIN(i)        u_Instances.instances[(i)].boundsMinSlot.xyz
#define VX_INSTANCE_BOUNDS_MAX(i)        u_Instances.instances[(i)].boundsMaxPalette.xyz
#define VX_INSTANCE_SLOT(i)              uint(u_Instances.instances[(i)].boundsMinSlot.w)
#include "shared/trace.glsl"
#endif

// ---- G-buffer ---------------------------------------------------------------------------------
//   attachment 0  R32_UINT             bits 0..21 global material index (palette * 256 + voxel id; palettes
//                                      below 16384), bit 22 a voxel of the streaming world (not of an
//                                      object), bits 24..31 per-voxel variation byte; a world water
//                                      pixel with its column (water.md, VX_GBUFFER_WATER set): bits 0..7
//                                      voxel id, 8..15 bed id, 16..19 depth in voxels, 23 the flag
//   attachment 1  A2B10G10R10_UNORM    rgb = world normal * 0.5 + 0.5
//   attachment 2  R16G16_SFLOAT        screen-space motion: uv(current) - uv(previous)
//   depth         D32_SFLOAT           reverse-Z: near / viewDistance, 0 = sky
const uint VX_GBUFFER_SKY   = 0u;            // material word of a pixel nothing was drawn to
const uint VX_GBUFFER_DEBUG = 0x00FFFFFFu;   // "unlit debug colour stored in the normal target"

const uint VX_GBUFFER_WATER = 0x00800000u;   // water.md: the word carries a water column (never with VX_GBUFFER_DEBUG's callers)

const uint VX_GBUFFER_WORLD = 0x00400000u;   // land-detail.md: the streaming world's voxel (objects share its palette, not its ground)

uint VxPackMaterial(uint globalMaterial, uint variation) { return (globalMaterial & 0x003FFFFFu) | (variation << 24u); }
// `column` is VxWaterColumn's depth | bed << 8 (shared/trace.glsl).
uint VxPackWater(uint voxelId, uint column, uint variation) {
    return (voxelId & 0xFFu) | ((column & 0xFF00u)) | ((column & 0xFu) << 16u) | VX_GBUFFER_WATER | (variation << 24u);
}
uint VxMaterialIndex(uint packed) { return (packed & VX_GBUFFER_WATER) != 0u ? (packed & 0xFFu) : (packed & 0x003FFFFFu); }
bool VxIsWaterColumn(uint packed) { return (packed & VX_GBUFFER_WATER) != 0u; }
uint VxWaterDepthVoxels(uint packed) { return (packed >> 16u) & 0xFu; }
uint VxWaterBed(uint packed) { return (packed >> 8u) & 0xFFu; }
float VxMaterialVariation(uint packed) { return float(packed >> 24u) * (1.0 / 255.0); }
vec4 VxEncodeNormal(vec3 n) { return vec4(n * 0.5 + 0.5, 0.0); }
// Alpha of the normal target (2 bits; every surface writes 0): 1 marks a pixel with a depth but
// no lighting - a chunk that is not loaded yet (VX_GRID_PENDING, shown as sky). The lighting
// history and the spatial filter skip such taps; they read the normal anyway, so it costs no fetch.
const vec4 VX_NORMAL_UNLIT = vec4(0.5, 1.0, 0.5, 1.0);
bool VxNormalUnlit(vec4 encoded) { return encoded.a > 0.5; }
vec3 VxDecodeNormal(vec4 v) { return normalize(v.xyz * 2.0 - 1.0); }

// Stable per-voxel hash (0..255) used for the material "variation" brightness jitter.
uint VxVoxelHash(ivec3 v) {
    uint h = uint(v.x) * 0x9E3779B1u ^ uint(v.y) * 0x85EBCA77u ^ uint(v.z) * 0xC2B2AE3Du;
    h ^= h >> 15u; h *= 0x2C1B3C6Du; h ^= h >> 12u;
    return h & 0xFFu;
}

// ---- Camera helpers -----------------------------------------------------------------------------
// uv in [0,1]^2 with (0,0) at the top-left of the image (Vulkan convention).
// Returns the normalised view ray through that point, including this frame's TAA jitter, so it
// matches what the rasteriser does with u_Frame.viewProj.
vec3 VxCameraRay(vec2 uv) {
    vec2 ndc = uv * 2.0 - 1.0 - u_Frame.jitter.xy;
    return normalize(u_Frame.cameraForward.xyz + ndc.x * u_Frame.cameraRight.xyz - ndc.y * u_Frame.cameraUp.xyz);
}

// Reverse-Z depth for a point at distance t along a normalised view ray `rd`.
float VxDepthFromRay(vec3 rd, float t) {
    return u_Frame.cameraPos.w / max(t * dot(rd, u_Frame.cameraForward.xyz), 1.0e-6);
}

// Inverse of VxDepthFromRay: distance along the view ray for a depth buffer value (> 0).
float VxRayDistanceFromDepth(vec3 rd, float depth) {
    return u_Frame.cameraPos.w / (depth * max(dot(rd, u_Frame.cameraForward.xyz), 1.0e-6));
}

// Screen-space motion vector (uv units) of a render-space point that was at prevPos last frame.
vec2 VxMotionVector(vec3 pos, vec3 prevPos) {
    vec4 c = u_Frame.viewProjNoJitter * vec4(pos, 1.0);
    vec4 p = u_Frame.prevViewProjNoJitter * vec4(prevPos, 1.0);
    return (c.xy / c.w - p.xy / p.w) * 0.5;
}

#endif // VX_COMMON_GLSL
