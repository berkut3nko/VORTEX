// Body of the composite pass, shared by composite.frag (fog preset off: no fog code) and composite_fog.frag
// (#define VX_LOCAL_FOG: the sun lobe, the ground mist and the blast-dust puffs of fog.md stage 1) and
// composite_water.frag (#define VX_UNDERWATER: a camera under water, water.md).
#ifndef VX_COMPOSITE_GLSL
#define VX_COMPOSITE_GLSL

#ifdef VX_LOCAL_FOG
#define VX_NEED_FOG_PUFFS
#endif
#define VX_NEED_MATERIALS
#define VX_NEED_LIGHTS
#include "include/common.glsl"
#include "shared/shading.glsl"
#include "shared/bounds.glsl"
#ifdef VX_LOCAL_FOG
#include "shared/fog.glsl"
#endif
#ifdef VX_UNDERWATER
#include "include/underwater.glsl"
#endif

layout(set = 0, binding = 16) uniform usampler2D u_GMaterial;   // nearest
layout(set = 0, binding = 17) uniform sampler2D  u_GNormal;     // nearest
layout(set = 0, binding = 18) uniform sampler2D  u_GDepth;      // nearest
layout(set = 0, binding = 19) uniform sampler2D  u_Lighting;    // nearest
layout(set = 0, binding = 20) uniform sampler2D  u_LightCount;  // nearest

layout(set = 0, binding = 21) uniform sampler2D  u_LandTint;    // linear, clamped

layout(location = 0) in vec2 v_Uv;

layout(location = 0) out vec4 o_Color;

const float VX_SKY_DISTANCE     = 5000.0;   // m, length of the fog segment towards the sky
const float VX_FILTER_SETTLED   = 12.0;     // accumulated frames after which the kernel is 3x3
const float VX_FILTER_MAX_STEP  = 3.0;      // tap spacing (px) for pixels without history
const float VX_FILTER_DEPTH_TOL = 0.08;     // relative depth difference at which a tap is dropped

vec3 SafeNormal(vec4 encoded) {
    vec3 v = encoded.xyz * 2.0 - 1.0;
    float len2 = dot(v, v);
    return (len2 > 1.0e-6) ? v * inversesqrt(len2) : vec3(0.0, 1.0, 0.0);
}

// Edge-aware 3x3 filter of the lighting buffer. Taps are weighted by how well their depth
// and normal match the centre, and their spacing grows while the pixel has little history
// (fresh disocclusions are the noisy ones), shrinking to a plain 3x3 once it has settled.
// `edge` (render-style.md prototype 1): x 0..1, how far the normal of the pixel right or below turns away; y the largest
// relative depth step to them. Both fade in as the pixel settles (fresh pixels read taps up to 3 px away).
vec4 FilteredLighting(ivec2 px, float depth, vec3 n, out vec2 edge) {
    vec4 centre = texelFetch(u_Lighting, px, 0);
    edge = vec2(0.0);
    if (!VxFeature(VX_FEATURE_SPATIAL_FILTER)) {
        return centre;
    }

    float count = texelFetch(u_LightCount, px, 0).r * 255.0;
    float settled = clamp(count / VX_FILTER_SETTLED, 0.0, 1.0);
    int spacing = int(floor(mix(VX_FILTER_MAX_STEP, 1.0, settled) + 0.5));
    ivec2 maxPx = ivec2(u_Frame.renderSize.xy) - ivec2(1);

    vec4 sum = centre;
    float weightSum = 1.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            if (x == 0 && y == 0) continue;
            ivec2 tap = px + ivec2(x, y) * spacing;
            if (tap.x < 0 || tap.y < 0 || tap.x > maxPx.x || tap.y > maxPx.y) continue;

            float tapDepth = texelFetch(u_GDepth, tap, 0).r;
            bool lineTap = (x == 1 && y == 0) || (x == 0 && y == 1);
            if (tapDepth <= 0.0) {              // sky has no lighting
                if (lineTap) edge.x = 1.0;
                continue;
            }
            vec4 tapEncoded = texelFetch(u_GNormal, tap, 0);
            if (VxNormalUnlit(tapEncoded)) continue;    // nor has a chunk that is not loaded yet (it has a depth)
            vec3 tapNormal = SafeNormal(tapEncoded);

            float depthDiff = abs(tapDepth - depth) / max(max(tapDepth, depth), 1.0e-9);
            float wDepth = clamp(1.0 - depthDiff / VX_FILTER_DEPTH_TOL, 0.0, 1.0);
            float c = max(dot(tapNormal, n), 0.0);
            float c4 = c * c * c * c;
            float wNormal = c4 * c4 * c4 * c4;
            float wKernel = (x == 0 || y == 0) ? 0.5 : 0.25;
            float w = wKernel * wDepth * wNormal;
            if (lineTap) edge = max(edge, vec2(1.0 - wNormal, depthDiff));

            sum += texelFetch(u_Lighting, tap, 0) * w;
            weightSum += w;
        }
    }
    edge *= settled;
    return sum / weightSum;
}

// ---- Liquid surface --------------------------------------------------------------------------
// Water is an ordinary opaque voxel material: the G-buffer holds a flat, static surface, so the
// lighting history, the checkerboard and the spatial filter treat it like stone. Only its
// shading differs: the normal is replaced by an animated procedural one and the colour is a
// Fresnel blend of the water body and the reflected sky. Where the G-buffer pass found the water
// column under the surface (water.md), the bed shows through the shallows, dimmed by the water on
// the refracted path; deep water and lava keep the opaque body.

const float VX_WATER_F0            = 0.02;    // reflectance of water at normal incidence
const float VX_WATER_DEEP          = 0.16;    // body brightness at grazing view angles (looks deep)
const float VX_WATER_SHALLOW       = 0.60;    // body brightness looking straight down
const float VX_WATER_RIPPLE_SHADE  = 3.0;     // how strongly ripples facing the sun brighten the body
const float VX_WATER_SHADOW_MIRROR = 0.25;    // part of the sky reflection a cast shadow removes (grounds objects)
const float VX_WATER_GLINT_ROUGH   = 0.16;    // lobe of the sun glint: wide enough not to alias
const int   VX_WATER_ORIGIN_MASK   = 1023;    // chunks: the noise domain repeats every 1024 chunks
const float VX_WATER_CHUNK_VOXELS  = 32.0;    // VX_CHUNK_SIZE of shared/trace.glsl (not included here; a contract test compares them)
const vec3  VX_WATER_ABSORB        = vec3(2.4, 1.2, 0.9);   // 1/m along the path to the bed: red goes first
const float VX_WATER_PROBE_VOXELS  = 15.0;    // VX_WATER_MAX_DEPTH of shared/trace.glsl: the bed fades out before it
const float VX_WATER_IOR_INV2      = 0.5653;  // 1 / 1.33^2: Snell's law for the refracted path
const float VX_WATER_WET           = 0.55;    // a wet bed reflects about half of what it does dry

// Hash without sine (Hoskins): stable across GPUs, input may be a few thousand units large.
float WaterHash(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

// Value noise with its analytic gradient (in units per noise cell).
vec2 WaterNoiseGradient(vec2 p) {
    vec2 i = floor(p);
    vec2 f = p - i;
    vec2 u = f * f * (3.0 - 2.0 * f);
    vec2 du = 6.0 * f * (1.0 - f);
    float a = WaterHash(i);
    float b = WaterHash(i + vec2(1.0, 0.0));
    float c = WaterHash(i + vec2(0.0, 1.0));
    float d = WaterHash(i + vec2(1.0, 1.0));
    float k = a - b - c + d;
    return du * (vec2(b - a, c - a) + k * u.yx);
}

// Slope (dh/dx, dh/dz) of the animated surface at a world-space position: one octave of value
// noise for the large, irregular swell plus four directional sine ripples whose phase the noise
// bends, so they never line up into a regular pattern. Every component fades out before its
// wavelength reaches the size of a pixel (`footprint`, metres), so the distance shows a calm
// mirror instead of shimmering noise.
// Kept this small on purpose: on Intel a second noise octave made the whole pass slower for
// every pixel, liquid or not (measured, UHD 620).
vec2 WaterSlope(vec2 worldXZ, float footprint) {
    float time = u_Frame.temporalParams.w;

    // Swell: 0.45 cells per metre, drifting slowly.
    vec2 g = WaterNoiseGradient(worldXZ * 0.45 + vec2(0.11, 0.07) * time);
    vec2 slope = g * (0.085 * clamp(1.0 - footprint * 0.9, 0.0, 1.0));

    // Ripples: direction, wave number k (rad/m), angular speed (rad/s), slope amplitude.
    // A wave of wave number k is gone when the footprint reaches half its wavelength (pi / k).
    const float invPi = 0.3183099;
    vec2 bend = g * 3.0;
    slope += vec2(0.80, 0.60) * (cos(dot(vec2(0.80, 0.60), worldXZ) * 2.1 + 1.3 * time + bend.x) *
                                 0.040 * clamp(1.0 - footprint * 2.1 * invPi, 0.0, 1.0));
    slope += vec2(-0.39, 0.92) * (cos(dot(vec2(-0.39, 0.92), worldXZ) * 3.4 - 1.9 * time + bend.y) *
                                  0.034 * clamp(1.0 - footprint * 3.4 * invPi, 0.0, 1.0));
    slope += vec2(0.96, -0.28) * (cos(dot(vec2(0.96, -0.28), worldXZ) * 5.9 + 2.6 * time - bend.y) *
                                  0.028 * clamp(1.0 - footprint * 5.9 * invPi, 0.0, 1.0));
    slope += vec2(-0.71, -0.71) * (cos(dot(vec2(-0.71, -0.71), worldXZ) * 9.7 - 3.4 * time - bend.x) *
                                   0.022 * clamp(1.0 - footprint * 9.7 * invPi, 0.0, 1.0));
    return slope;
}

// Colour of a liquid pixel before emission and fog.
//   albedo        body colour of the liquid
//   lighting      rgb = accumulated diffuse lighting of the flat surface (sun x shadow + ambient
//                 + lights), a = accumulated sun visibility (what the lighting pass stores for
//                 liquids instead of the sun specular)
//   n             G-buffer normal (flat), rd = view ray, t = distance along it
// Written so that few values are alive at once (inputs are reduced to what the end needs before
// the waves are evaluated): the Intel compiler's 16-wide variant of this pass has no registers
// to spare, and losing it costs every pixel of the screen, not just the liquid ones.
//   packed        G-buffer material word: the water column, when VX_GBUFFER_WATER is set
vec3 ShadeLiquid(vec3 albedo, vec4 lighting, float roughness, vec3 n, vec3 rd, float t, uint packed) {
    vec3 sunDir = u_Frame.sunDirection.xyz;
    vec3 irradiance = lighting.rgb;

    // Whether the sun reaches this spot (for the glint) comes straight from the shadow rays: no
    // other light can switch the glint on. How much of the sky it sees (for the reflection) is
    // what is left of the lighting once the sun's share - known exactly, it was accumulated from
    // the same rays - is taken away, relative to an open surface. A cosine-weighted hemisphere
    // of the sky gradient averages to mix(horizon, zenith, 0.8). Point lights and glowing voxels
    // are part of that rest and cannot be told from sky light here.
    float sunVisible = clamp(lighting.a, 0.0, 1.0);
    float openAmbient = VxLuminance(mix(u_Frame.skyHorizon.rgb, u_Frame.skyZenith.rgb, 0.8)) * u_Frame.ambientParams.x;
    float sunFlat = VxLuminance(u_Frame.sunRadiance.rgb) * max(dot(n, sunDir), 0.0);
    float skyVisible = clamp((VxLuminance(irradiance) - sunFlat * sunVisible) / max(openAmbient, 1.0e-4), 0.0, 1.0);

    // The body: there is no depth to darken with (the liquid is opaque), so the view angle
    // stands in for it - dark looking along the surface, lighter looking down into it.
    float down = clamp(dot(n, -rd), 0.0, 1.0);
    vec3 body = albedo * irradiance * mix(VX_WATER_DEEP, VX_WATER_SHALLOW, down * down);

    // The bed through the shallows (water.md): lit like the surface, darker for being wet, dimmed
    // along the light's path down to it and the refracted view path back up. It fades out towards
    // the probe's depth, so no line shows where the probe stops.
    uint bed = VxWaterBed(packed);
    if (VxIsWaterColumn(packed) && bed != 0u) {
        float columnVoxels = float(VxWaterDepthVoxels(packed));
        float cosRefracted = sqrt(1.0 - (1.0 - down * down) * VX_WATER_IOR_INV2);
        // Down to the bed (light from above, taken as straight down) and back up along the view.
        float path = columnVoxels * u_Frame.cameraPosVoxel.w * (1.0 + 1.0 / cosRefracted);
        float reach = columnVoxels * (1.0 / VX_WATER_PROBE_VOXELS);
        vec3 through = exp(-VX_WATER_ABSORB * path) * (1.0 - reach * reach);
        vec4 bedColor = u_Materials.materials[bed].colorEmissive;
        vec3 bedAlbedo = VxAlbedo(bedColor.rgb, u_Materials.materials[bed].params.z, VxMaterialVariation(packed));
        body = mix(body, bedAlbedo * (VX_WATER_WET * irradiance), through);
    }

    // Animated normal on faces that look up. Render space jumps by whole chunks when the
    // streaming window moves; adding the window's chunk coordinate (wrapped, to keep float
    // precision) gives a coordinate that stays put in the world.
    vec3 wn = n;
    if (n.y > 0.5) {
        float chunkMetres = VX_WATER_CHUNK_VOXELS * u_Frame.cameraPosVoxel.w;
        vec2 worldXZ = u_Frame.cameraPos.xz + rd.xz * t
                     + vec2(u_Frame.gridMinChunk.xz & ivec2(VX_WATER_ORIGIN_MASK)) * chunkMetres;
        // Size on the surface of one pixel, along the view direction (the long axis).
        float pixelAngle = 2.0 * length(u_Frame.cameraUp.xyz) * u_Frame.renderSize.w;
        float footprint = t * pixelAngle / max(-rd.y, 0.03);
        vec2 slope = WaterSlope(worldXZ, footprint);
        wn = normalize(vec3(-slope.x, 1.0, -slope.y));
        // Ripples tilted towards the sun are a little brighter: it makes the waves readable
        // where the view is too steep for the reflection to show them.
        body *= max(1.0 + VX_WATER_RIPPLE_SHADE * dot(wn - n, sunDir) * sunVisible, 0.0);
    }

    float f = 1.0 - clamp(dot(wn, -rd), 0.0, 1.0);
    float f2 = f * f;
    float fresnel = VX_WATER_F0 + (1.0 - VX_WATER_F0) * f2 * f2 * f;
    float smoothness = 1.0 - clamp(roughness, 0.0, 1.0);
    float mirror = fresnel * smoothness * smoothness;

    // Sun glint, then the reflected sky (gradient only: the sun is the glint). A ray reflected
    // into the surface is folded back out instead of showing the ground colour.
    float glint = VxSpecular(wn, -rd, sunDir, max(roughness, VX_WATER_GLINT_ROUGH)) * sunVisible;
    vec3 r = reflect(rd, wn);
    r -= 2.0 * min(dot(r, n), 0.0) * n;
    vec3 sky = VxSkyRadiance(r, sunDir, u_Frame.sunDirection.w, u_Frame.sunRadiance.rgb,
                             u_Frame.skyZenith.rgb, u_Frame.skyHorizon.rgb, u_Frame.skyGround.rgb, 0.0);
    float skyAmount = skyVisible * (1.0 - VX_WATER_SHADOW_MIRROR * (1.0 - sunVisible));

    return body * (1.0 - mirror) + (sky * skyAmount + u_Frame.sunRadiance.rgb * glint) * mirror;
}

vec3 ApplyFog(vec3 color, vec3 rd, float dist) {
    if (!VxFeature(VX_FEATURE_FOG)) {
        return color;
    }
    float amount = VxFogAmount(u_Frame.cameraPos.xyz, rd, dist, u_Frame.fogColor.w, u_Frame.fogParams.x,
                               u_Frame.fogParams.y, u_Frame.fogParams.z, u_Frame.fogParams.w);
#ifdef VX_LOCAL_FOG
    // The fog colour glows toward the sun (single scattering with a forward phase); the floor fog and the
    // ground mist both take it. The mist is capped by the style's largest added density.
    vec3 fogColor = u_Frame.fogColor.rgb +
                    u_Frame.sunRadiance.rgb * (u_Frame.fogSun.y * VxFogPhase(dot(rd, u_Frame.sunDirection.xyz), u_Frame.fogSun.x));
    color = mix(color, fogColor, amount);
    float mist = min(VxFogMistDepth(u_Frame.cameraPos.xyz, rd, dist, u_Frame.fogMist.x, u_Frame.fogMist.y, u_Frame.fogMist.z,
                                    u_Frame.fogMist.w),
                     u_Frame.fogLocal.w * max(dist - u_Frame.fogMist.w, 0.0));
    return mix(color, fogColor, 1.0 - exp(-mist));
#else
    return mix(color, u_Frame.fogColor.rgb, amount);
#endif
}

#ifdef VX_LOCAL_FOG
// The blast-dust puffs between the camera and tMax along rd (fog.md "Rendering", stage 1): the summed optical depth
// of every puff whose screen rectangle holds the pixel, capped, lit by the fog colour and a share of the sun.
vec3 ApplyPuffs(vec3 color, vec3 rd, float tMax, vec2 px) {
    float depth = 0.0;
    vec3 dust = vec3(0.0);
    for (int i = 0; i < u_Frame.fogCounts.x; ++i) {
        vec4 rect = u_FogPuffs.puffs[i].pixelRect;
        if (px.x < rect.x || px.y < rect.y || px.x >= rect.z || px.y >= rect.w) continue;
        vec4 colorDensity = u_FogPuffs.puffs[i].colorDensity;
        float d = VxFogPuffDepth(u_Frame.cameraPos.xyz, rd, tMax, u_FogPuffs.puffs[i].centerRadius, colorDensity.w);
        depth += d;
        dust += colorDensity.rgb * d;
    }
    if (depth <= 0.0) return color;
    vec3 lit = dust / depth * (u_Frame.fogColor.rgb + u_Frame.sunRadiance.rgb * 0.1);
    float transmittance = exp(-min(depth, VX_FOG_PUFF_MAX_DEPTH));
    return color * transmittance + lit * (1.0 - transmittance);
}
#endif

// ---- Stars and clouds (ambient.md "Rendering", [amb-2]) ----------------------------------------
// Only in what shows the sky. Both branches are uniform (their amounts are per frame): a clear day without stars pays
// two compares.
const float VX_CLOUD_CELL   = 700.0;      // m, the cell of the first octave
const float VX_CLOUD_PERIOD = 716800.0;   // m, 1024 first-octave cells: every octave repeats (Renderer.cpp kCloudPeriod)
const float VX_CLOUD_HEIGHT = 600.0;      // m over the camera
const float VX_STAR_RADIUS  = 600.0;      // cells across the star sphere's radius: a pixel at 768x432 is about 0.35 cell

// Value noise in [0, 1] that repeats every mask + 1 cells (mask = 2^n - 1), so the wrapped offset never jumps.
// One corner's value: one PCG round over the masked cell (the mask keeps the noise periodic).
float CloudCorner(ivec2 c, uint salt) {
    return float(VxHashPcg(uint(c.x) * 0x9E3779B1u ^ uint(c.y) * 0x85EBCA77u ^ salt) >> 8u);
}

float CloudNoise(vec2 p, int mask, uint salt) {
    vec2 i = floor(p);
    vec2 f = p - i;
    vec2 u = f * f * (3.0 - 2.0 * f);
    ivec2 c = ivec2(i);
    ivec2 c1 = (c + ivec2(1)) & ivec2(mask);
    c &= ivec2(mask);
    float a = CloudCorner(c, salt);
    float b = CloudCorner(ivec2(c1.x, c.y), salt);
    float d = CloudCorner(ivec2(c.x, c1.y), salt);
    float e = CloudCorner(c1, salt);
    return mix(mix(a, b, u.x), mix(d, e, u.x), u.y) * (1.0 / 16777216.0);
}

vec3 SkyLayers(vec3 sky, vec3 rd) {
    vec4 layer = u_Frame.skyLayer;
    float above = clamp(rd.y * 8.0, 0.0, 1.0);    // both fade out towards the horizon
    if (layer.x > 0.0 && rd.y > 0.0) {
        // The star field turns about the pole (45 degrees up in the north, -z) once a day: Rodrigues' rotation.
        vec3 axis = vec3(0.0, 0.70710678, -0.70710678);
        float c = u_Frame.skyClouds.z;      // cos and sin of the turn, from the CPU
        float s = u_Frame.skyClouds.w;
        vec3 d = rd * c + cross(axis, rd) * s + axis * (dot(axis, rd) * (1.0 - c));
        vec3 q = d * VX_STAR_RADIUS;
        ivec3 cell = ivec3(floor(q));
        uint h = VxHashPcg(uint(cell.x) * 0x9E3779B1u ^ uint(cell.y) * 0x85EBCA77u ^ uint(cell.z) * 0xC2B2AE3Du ^ 7919u);
        if ((h & 4095u) < 4u) {
            // The star's place and brightness from a second hash (the first one's low bits are all but zero here). It
            // stays 0.4-0.6 into its cell and its glow under 0.38 cell, so no star is cut at a cell's face.
            uint h2 = VxHashPcg(h);
            vec3 star = vec3(cell) + 0.4 + 0.2 * vec3(float(h2 & 255u), float((h2 >> 8u) & 255u), float((h2 >> 16u) & 255u)) * (1.0 / 255.0);
            vec3 to = star - q;
            float across = length(to - d * dot(to, d));
            float pixel = 2.0 * length(u_Frame.cameraUp.xyz) * u_Frame.renderSize.w * VX_STAR_RADIUS;
            float glow = 1.0 - smoothstep(0.2 * pixel, min(1.1 * pixel, 0.38), across);
            float x = float(h2 >> 28u) * (1.0 / 15.0);
            float bright = 0.5 + 6.0 * x * x * x;     // most stars faint, a few bright
            sky += vec3(0.85, 0.9, 1.0) * (glow * bright * layer.x * above);
        }
    }
    // The cheap sky draws no clouds under cover 0.2 (a clear sky's few clouds): a clear day costs one compare.
    bool detail = VxFeature(VX_FEATURE_SKY_DETAIL);
    if (layer.z > (detail ? 0.0 : 0.2) && rd.y > 0.0) {
        float t = VX_CLOUD_HEIGHT / max(rd.y, 0.03);
        vec2 p = (u_Frame.skyClouds.xy + rd.xz * t) * (1.0 / VX_CLOUD_CELL);
        float threshold = 0.5 + (0.5 - layer.z) * 0.6;
        float density = 0.0;
        if (detail) {
            float n = 0.65 * CloudNoise(p, 1023, 11u);
            // The fine octave adds at most 0.35: where that cannot reach the threshold the pixel is clear sky.
            if (n + 0.35 > threshold - 0.04) {
                n += 0.35 * CloudNoise(p * 2.0, 2047, 23u);
                density = smoothstep(threshold - 0.04, threshold + 0.12, n) * above;
            }
        } else {
            // The cheap sky: one octave, a softer edge.
            density = smoothstep(threshold - 0.08, threshold + 0.16, CloudNoise(p, 1023, 11u)) * above;
        }
        if (density > 0.0) {
            vec3 lit = (u_Frame.skyHorizon.rgb * 1.1 + u_Frame.sunRadiance.rgb * 0.22) * (1.0 - 0.6 * layer.w) * mix(1.0, 0.65, density);
            float toward = max(dot(rd, u_Frame.sunDirection.xyz), 0.0);
            float toward2 = toward * toward;
            lit += u_Frame.sunRadiance.rgb * (0.15 * toward2 * toward2 * toward2 * (1.0 - density));
            sky = mix(sky, lit, density * 0.95);
        }
    }
    return sky;
}

// What a ray that hits nothing shows: the sky gradient and sun, with the stars and the clouds when `layers` (not for
// the window edge's fade over terrain), with the atmospheric fog.
vec3 SkyColor(vec3 rd, bool layers) {
    vec3 sky = VxSkyRadiance(rd, u_Frame.sunDirection.xyz, u_Frame.sunDirection.w, u_Frame.sunRadiance.rgb,
                             u_Frame.skyZenith.rgb, u_Frame.skyHorizon.rgb, u_Frame.skyGround.rgb, 1.0);
    if (layers) sky = SkyLayers(sky, rd);
    return ApplyFog(sky, rd, VX_SKY_DISTANCE);
}

const vec3 VX_CURTAIN_COLOR = vec3(0.45, 0.85, 1.25);   // linear, before exposure: a cool glow

// The play bounds' curtain over `color` for the view ray rd up to distance t ([wp-5]). Offline
// (playBounds zero) VxPlayBoundsCurtain returns at once: every pixel takes the same branch.
vec3 ApplyPlayBounds(vec3 color, vec3 rd, float t) {
    float spacing = 8.0 * u_Frame.cameraPosVoxel.w;                     // 8 voxels: whole chunks divide by it
    float pixelAngle = 2.0 * length(u_Frame.cameraUp.xyz) * u_Frame.renderSize.w;
    float a = VxPlayBoundsCurtain(u_Frame.cameraPos.xyz, rd, t, u_Frame.playBounds, spacing, pixelAngle);
    return mix(color, VX_CURTAIN_COLOR, a);
}

// The colour of a natural ground voxel (land-detail.md): its material's, blended into the ground colour map, with patches
// of a few metres. One value per voxel, so the ground keeps its blocks; the voxels' own contrast fades where they get
// near a pixel, so nothing shimmers far away.
//   toVoxel      from the camera to a point inside the voxel
//   facing       the cosine between the view and the face: a top seen flat is less than a pixel high long before it is far
//   variationAmount   in and out: the material's brightness jitter
vec3 GroundColor(vec3 color, float tint, float variation, vec3 toVoxel, float t, float facing, inout float variationAmount) {
    float vs = u_Frame.cameraPosVoxel.w;
    vec3 p = (floor((u_Frame.cameraPos.xyz + toVoxel) / vs) + 0.5) * vs;
    vec2 q = p.xz - u_Frame.landTintMap.xy;
    vec4 map = textureLod(u_LandTint, q * u_Frame.landTintMap.zw, 0.0);
    float share = VxLandTintShare(tint, p.y + u_Frame.landTintParams.y - map.a) * u_Frame.landTintParams.x;
    float pixels = vs * facing * u_Frame.renderSize.y / (2.0 * length(u_Frame.cameraUp.xyz) * t);    // the face's short side on the screen
    float crisp = clamp((pixels - 1.0) * 0.5, 0.0, 1.0);
    float grain = (fract(variation * 157.0) - 0.5) * crisp;
    variationAmount *= mix(1.0, 0.3 + 0.7 * crisp, share);
    return VxLandTint(color, map.rgb, share, grain, CloudNoise(q * 0.4, 4095, 71u));
}

#ifdef VX_UNDERWATER
// ---- Under water (water.md) --------------------------------------------------------------------
const float VX_GLOW_STRENGTH = 0.035;   // 1/m: the share of a lamp's light a metre of water sends to the eye
const float VX_SURFACE_BEND  = 0.3;     // how far a wave moves the picture in the surface (screen heights per unit of slope)

// The light of the lamps that the water between the camera and `dist` scatters to the eye: the inverse square along the
// ray has a closed form. A lamp counts inside its radius; behind rock the CPU has dimmed it (CameraWaterTracker).
vec3 WaterGlow(vec3 rd, float dist) {
    vec3 sum = vec3(0.0);
    for (int i = 0; i < u_Frame.effectLights.z; ++i) {
        vec4 pr = u_Lights.lights[u_Frame.effectLights.w + i].positionRadius;
        vec3 to = pr.xyz - u_Frame.cameraPos.xyz;
        float along = dot(to, rd);
        float off2 = max(dot(to, to) - along * along, 0.0);
        float radius2 = pr.w * pr.w;
        if (off2 >= radius2) continue;
        float half_ = sqrt(radius2 - off2);
        float t0 = max(along - half_, 0.0);
        float t1 = min(along + half_, dist);
        if (t1 <= t0) continue;
        float h = sqrt(off2 + 0.04);            // a lamp is 0.2 m wide here: no spike on its centre
        float window = 1.0 - off2 / radius2;
        float lit = (atan((t1 - along) / h) - atan((t0 - along) / h)) / h * window * window;
        float path = clamp(along, t0, t1) + h;  // to the nearest lit water and on to the lamp
        sum += u_Lights.lights[u_Frame.effectLights.w + i].colorSize.rgb * VxWaterThrough(path) * lit;
    }
    return sum * VX_GLOW_STRENGTH;
}

// A colour at distance `dist` seen through the camera's water.
vec3 ThroughWater(vec3 color, vec3 rd, float dist) {
    vec3 liquid = u_Materials.materials[uint(u_Frame.underwater.x)].colorEmissive.rgb;
    return color * VxWaterThrough(dist) + VxWaterInscatter(u_Frame.cameraPos.xyz, rd, dist, liquid) + WaterGlow(rd, dist);
}

// The water's surface from below. The lighting pass found what the pixel shows (the land over the water inside the Snell
// window, the bed mirrored outside, a = 1 for open sky); the waves bend that picture and the Fresnel term closes the
// window at its edge. The cheap path (no water depth): the plain sky in the window, the lit water outside.
vec3 SurfaceFromBelow(ivec2 px, uint word, vec3 rd, vec3 n, float t) {
    vec3 at = u_Frame.cameraPos.xyz + rd * t;
    vec3 liquid = u_Materials.materials[uint(u_Frame.underwater.x)].colorEmissive.rgb;
    // What the surface mirrors where it is also seen through: the lit water under it.
    vec3 under = VxWaterInscatter(at, reflect(rd, n), VX_UNDERWATER_FAR, liquid);
    if (!VxFeature(VX_FEATURE_WATER_DEPTH)) {
        // No ray knows what is over the water: the share of the sky that the camera sees stands in for it.
        vec3 up = refract(rd, n, VX_UNDERWATER_IOR);
        float c = 1.0 - clamp(-dot(up, n), 0.0, 1.0);
        float open = dot(up, up) > 0.0 ? (1.0 - c * c * c * c * c) * u_Frame.underwater.z : 0.0;
        return open > 0.0 ? mix(under, SkyColor(up, false), open) : under;
    }
    ivec2 tap = px;
    if (n.y < -0.5) {
        float chunkMetres = VX_WATER_CHUNK_VOXELS * u_Frame.cameraPosVoxel.w;
        vec2 worldXZ = at.xz + vec2(u_Frame.gridMinChunk.xz & ivec2(VX_WATER_ORIGIN_MASK)) * chunkMetres;
        float pixelAngle = 2.0 * length(u_Frame.cameraUp.xyz) * u_Frame.renderSize.w;
        vec2 slope = WaterSlope(worldXZ, t * pixelAngle / max(rd.y, 0.03));
        ivec2 moved = px + ivec2(slope * (VX_SURFACE_BEND * u_Frame.renderSize.y));
        moved = clamp(moved, ivec2(0), ivec2(u_Frame.renderSize.xy) - ivec2(1));
        if (VxMaterialIndex(texelFetch(u_GMaterial, moved, 0).r) == VxMaterialIndex(word) &&
            SafeNormal(texelFetch(u_GNormal, moved, 0)).y < -0.5) tap = moved;
    }
    vec4 beyond = max(texelFetch(u_Lighting, tap, 0), vec4(0.0));

    // Seen through or mirrored, and Schlick's term over the angle in the air: by the flat surface and the ray of the pixel
    // whose picture this is. With the wave's own normal, waves near the critical angle would show neither land nor bed.
    vec3 air = refract(VxCameraRay((vec2(tap) + 0.5) * u_Frame.renderSize.zw), n, VX_UNDERWATER_IOR);
    float within = dot(air, air) > 0.0 ? 1.0 : 0.0;
    float f = 1.0 - clamp(-dot(air, n), 0.0, 1.0);
    float f2 = f * f;
    float mirror = (VX_WATER_F0 + (1.0 - VX_WATER_F0) * f2 * f2 * f) * within;
    vec3 color = beyond.rgb * (1.0 - mirror);
    if (beyond.a > 0.0 && within > 0.0) color += SkyColor(air, true) * (beyond.a * (1.0 - mirror));
    return color + under * mirror;
}
#endif

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    uint packed = texelFetch(u_GMaterial, px, 0).r;
    float depth = texelFetch(u_GDepth, px, 0).r;
    int debugView = u_Frame.settings.y;
    vec3 rd = VxCameraRay(v_Uv);

    // Unlit debug colour written by the G-buffer pass (traversal cost view).
    if (packed == VX_GBUFFER_DEBUG) {
        o_Color = vec4(texelFetch(u_GNormal, px, 0).rgb, 1.0);
        return;
    }

    // ---- Sky -------------------------------------------------------------------------------
    // (A chunk that is not loaded yet - VX_GRID_PENDING - is written as sky with a depth: it
    // shows the sky / fog colour and hides whatever is behind it.)
    if (packed == VX_GBUFFER_SKY || depth <= 0.0) {
        vec3 sky = vec3(0.0);
#ifdef VX_UNDERWATER
        if (debugView == VX_DEBUG_NONE) sky = ThroughWater(vec3(0.0), rd, VX_UNDERWATER_FAR);   // only water to see
#else
        if (debugView == VX_DEBUG_NONE) sky = SkyColor(rd, true);
#endif
#ifdef VX_LOCAL_FOG
        if (debugView == VX_DEBUG_NONE) sky = ApplyPuffs(sky, rd, VX_SKY_DISTANCE, gl_FragCoord.xy);
#endif
        if (debugView == VX_DEBUG_NONE) sky = ApplyPlayBounds(sky, rd, VX_SKY_DISTANCE);
        o_Color = vec4(sky, 1.0);
        return;
    }

    // ---- Surface ---------------------------------------------------------------------------
    uint materialIndex = VxMaterialIndex(packed);
    vec4 colorEmissive = u_Materials.materials[materialIndex].colorEmissive;
    vec4 params = u_Materials.materials[materialIndex].params;
    vec3 n = SafeNormal(texelFetch(u_GNormal, px, 0));
    float t = VxRayDistanceFromDepth(rd, depth);

    float variation = VxMaterialVariation(packed);
    if (VxMaterialIsGround(params) && (packed & VX_GBUFFER_WORLD) != 0u && VxFeature(VX_FEATURE_LAND_TINT)) {
        colorEmissive.rgb = GroundColor(colorEmissive.rgb, -params.w, variation, rd * t - n * (0.5 * u_Frame.cameraPosVoxel.w), t, abs(dot(rd, n)),
                                        params.z);
    }
    vec3 albedo = VxAlbedo(colorEmissive.rgb, params.z, variation);
#ifdef VX_UNDERWATER
    if (debugView == VX_DEBUG_NONE && materialIndex == uint(u_Frame.underwater.x)) {
        o_Color = vec4(ThroughWater(SurfaceFromBelow(px, packed, rd, n, t), rd, t), 1.0);
        return;
    }
#endif
    vec2 lineEdge;
    vec4 lighting = max(FilteredLighting(px, depth, n, lineEdge), vec4(0.0));
    // A flat surface seen at a low angle has a large depth step from pixel to pixel: the view angle takes it out.
    float inkEdge = max(lineEdge.x, clamp(lineEdge.y * abs(dot(rd, n)) * 50.0 - 1.0, 0.0, 1.0));
    // render-style.md prototypes (temporary).
    int style = int(u_Frame.lodParams.w);
    bool worldVoxel = (packed & VX_GBUFFER_WORLD) != 0u;
    if (style == 2 && worldVoxel && !VxMaterialIsLiquid(params)) {
        // Chisel: each voxel's edges catch the light. The window's origin is a whole chunk, so render space is voxel aligned.
        float vs = u_Frame.cameraPosVoxel.w;
        vec3 d = (fract((u_Frame.cameraPos.xyz + rd * t) / vs) - 0.5) * 2.0 * (vec3(1.0) - abs(n));
        vec3 a = sign(d) * smoothstep(0.62, 0.86, abs(d));
        float pixels = vs * abs(dot(rd, n)) * u_Frame.renderSize.y / (2.0 * length(u_Frame.cameraUp.xyz) * t);
        float crisp = clamp(pixels * 0.19 - 0.4, 0.0, 1.0);
        vec3 key = normalize(u_Frame.sunDirection.xyz + vec3(0.0, 0.7, 0.0));
        albedo *= max(1.0 + 0.42 * dot(a, key) * crisp, 0.0);
    }
    if (style == 3 && worldVoxel && colorEmissive.a <= 0.0 && !VxMaterialIsLiquid(params)) {
        // Slack: held matter is pale; what is loose (objects) keeps its colour.
        albedo = mix(vec3(VxLuminance(albedo)) * vec3(1.04, 1.0, 0.94), albedo, 0.42);
    }

    // ---- Debug views -----------------------------------------------------------------------
    if (debugView != VX_DEBUG_NONE) {
        vec3 debugColor = vec3(0.0);    // VX_DEBUG_STEPS: geometry whose G-buffer pass wrote no step count
        if (debugView == VX_DEBUG_ALBEDO) {
            debugColor = albedo;
        } else if (debugView == VX_DEBUG_NORMAL) {
            debugColor = n * 0.5 + 0.5;
        } else if (debugView == VX_DEBUG_DEPTH) {
            // Reverse-Z depth is near / distance: the fourth root spreads it over the visible range.
            debugColor = vec3(sqrt(sqrt(clamp(depth, 0.0, 1.0))));
        } else if (debugView == VX_DEBUG_LIGHTING) {
            debugColor = lighting.rgb;
        } else if (debugView == VX_DEBUG_MOTION) {
            // The velocity target is not an input of this pass: show the motion the camera
            // induces on this point. taa.frag replaces it with the stored motion vector, which
            // also contains object movement.
            vec3 pos = u_Frame.cameraPos.xyz + rd * t;
            vec2 motion = VxMotionVector(pos, pos);
            debugColor = vec3(clamp(abs(motion) * 50.0, vec2(0.0), vec2(1.0)), 0.0);
        } else if (debugView == VX_DEBUG_MATERIAL) {
            uint h = VxHashPcg(materialIndex);
            debugColor = vec3(float(h & 0xFFu), float((h >> 8u) & 0xFFu), float((h >> 16u) & 0xFFu)) * (1.0 / 255.0);
        }
        o_Color = vec4(debugColor, 1.0);
        return;
    }

    float emissive = max(colorEmissive.a, 0.0) * u_Frame.ambientParams.z;
    if (VxMaterialIsBurning(params) && emissive > 0.0) {
        // Fire stages flicker per voxel, eight times a second, so a front in uniform timber does not draw as crisp
        // bands of one brightness per stage. Presentation only: no CPU decision reads it.
        vec3 surface = u_Frame.cameraPos.xyz + rd * t - n * (0.5 * u_Frame.cameraPosVoxel.w);
        uvec3 cell = uvec3(ivec3(floor(surface / u_Frame.cameraPosVoxel.w)));
        uint tick = uint(floor(u_Frame.temporalParams.w * 8.0));
        uint h = VxHashPcg(cell.x + VxHashPcg(cell.y + VxHashPcg(cell.z + VxHashPcg(tick))));
        emissive *= 0.7 + 0.3 * (float(h & 0xFFFFu) * (1.0 / 65535.0));
    }
    vec3 color;
    if (VxMaterialIsLiquid(params)) {
        color = ShadeLiquid(albedo, lighting, params.x, n, rd, t, packed) + albedo * emissive;
    } else {
        float metallic = clamp(params.y, 0.0, 1.0);
        // There are no reflections yet, so a physically correct metal (no diffuse at all) would
        // render black. Until reflections exist metals keep most of their albedo as diffuse.
        vec3 diffuseColor = albedo * (1.0 - 0.35 * metallic);
        vec3 specularColor = mix(vec3(0.04), albedo, metallic);
        color = diffuseColor * lighting.rgb
              + albedo * emissive
#ifdef VX_UNDERWATER
              + specularColor * u_Frame.sunRadiance.rgb * VxWaterDaylight(u_Frame.cameraPos.xyz + rd * t) * lighting.a;
#else
              + specularColor * u_Frame.sunRadiance.rgb * lighting.a;
#endif
    }

    // Effect lights ([wp-8]): unshadowed, no history, each inside its axis clip box. The renderer
    // puts two records per light after the shadowed ones: A position and radius, radiance; B the box.
    vec3 p = u_Frame.cameraPos.xyz + rd * t;
    for (int i = 0; i < u_Frame.effectLights.x; ++i) {
        int r = u_Frame.effectLights.y + 2 * i;
        vec4 pr = u_Lights.lights[r].positionRadius;
        vec3 lo = u_Lights.lights[r + 1].positionRadius.xyz, hi = u_Lights.lights[r + 1].colorSize.xyz;
        if (any(lessThan(p, lo)) || any(greaterThan(p, hi))) continue;
        vec3 l = pr.xyz - p;
        float d = length(l);
        color += albedo * u_Lights.lights[r].colorSize.rgb * VxLightFalloff(d, pr.w) * max(dot(n, l / max(d, 1e-4)), 0.0);
    }
    // The light floor (exposure.md): a low, cool irradiance every surface gets, under cover too, so the shapes of a cave
    // or of the land at night stay readable. No direction, no shadow, no specular: one MAD.
    color += albedo * (u_Frame.lightFloor.rgb * u_Frame.lightFloor.w);
    // Ledger: an ink line where the surface ends or turns (a terrace's step is a contour line of the survey).
    if (style == 1) color *= mix(vec3(1.0), vec3(0.30, 0.23, 0.18), inkEdge * 0.9);
#ifdef VX_UNDERWATER
    o_Color = vec4(ThroughWater(ApplyPlayBounds(color, rd, t), rd, t), 1.0);
    return;
#endif
    color = ApplyFog(color, rd, t);
#ifdef VX_LOCAL_FOG
    color = ApplyPuffs(color, rd, t, gl_FragCoord.xy);
#endif

    // Horizontal edge of the loaded window: fade into what a ray past the edge shows (the sky),
    // by horizontal distance only, so peaks and valleys stay clear inside the radius at any height.
    if (u_Frame.jitter.w > 0.0) {
        float horizontal = length(rd.xz * t);
        float edge = smoothstep(u_Frame.jitter.z, u_Frame.jitter.w, horizontal);
        if (edge > 0.0) {
            color = mix(color, SkyColor(rd, false), edge);
            if (style == 1) {
                // Ledger: where the loaded land ends it goes over into its survey. The grid is one chunk wide, because the
                // window moves by whole chunks.
                float chunk = VX_WATER_CHUNK_VOXELS * u_Frame.cameraPosVoxel.w;
                vec2 g = abs(fract((u_Frame.cameraPos.xz + rd.xz * t) / chunk) - 0.5);
                float width = 0.7 * t * 2.0 * length(u_Frame.cameraUp.xyz) * u_Frame.renderSize.w / (chunk * max(abs(rd.y), 0.08));
                float line = smoothstep(0.5 - width, 0.5 - 0.5 * width, max(g.x, g.y));
                color *= mix(vec3(1.0), vec3(0.80, 0.74, 0.66), line * min(edge * 3.0, 1.0) * (1.0 - edge * edge));
            }
        }
    }
    color = ApplyPlayBounds(color, rd, t);

    o_Color = vec4(color, 1.0);
}

#endif // VX_COMPOSITE_GLSL
