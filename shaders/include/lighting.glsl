// Body of the lighting pass, shared by lighting.frag (a camera in air) and lighting_water.frag (#define VX_UNDERWATER:
// a camera under water, water.md).
#ifndef VX_LIGHTING_GLSL
#define VX_LIGHTING_GLSL

// Lighting: one sample of the direct and ambient light per pixel and frame, accumulated over
// time. Output rgb = diffuse irradiance (to be multiplied by the albedo), a = sun specular
// amount (to be multiplied by the sun radiance and the specular colour); for liquid materials
// a = sun visibility (0..1), from which the composite pass builds its own glint.
#define VX_NEED_TRACE
#define VX_NEED_MATERIALS
#define VX_NEED_LIGHTS
#include "include/common.glsl"
#include "shared/shading.glsl"
#ifdef VX_UNDERWATER
#include "include/underwater.glsl"
#endif

layout(set = 0, binding = 16) uniform usampler2D u_GMaterial;       // nearest
layout(set = 0, binding = 17) uniform sampler2D  u_GNormal;         // nearest
layout(set = 0, binding = 18) uniform sampler2D  u_GDepth;          // nearest
layout(set = 0, binding = 19) uniform sampler2D  u_GVelocity;       // nearest
layout(set = 0, binding = 20) uniform sampler2D  u_PrevLighting;    // linear
layout(set = 0, binding = 21) uniform sampler2D  u_PrevLightCount;  // linear
layout(set = 0, binding = 22) uniform sampler2D  u_PrevDepth;       // nearest
layout(set = 0, binding = 23) uniform sampler2D  u_PrevNormal;      // nearest

layout(location = 0) in vec2 v_Uv;

layout(location = 0) out vec4 o_Lighting;
layout(location = 1) out float o_Count;

const int   VX_MAX_LIGHTS        = 256;      // constant loop bound; lights beyond it are ignored
const float VX_SHADOW_DISTANCE   = 1.0e4;    // m, the traversal clips it to the streaming window
const float VX_HISTORY_DEPTH_TOL = 0.1;      // relative depth difference that rejects history
const float VX_HISTORY_NORMAL    = 0.9;      // minimum cosine between current and previous normal
const float VX_CHECKERBOARD_MIN_HISTORY = 6.0;   // frames of history before a pixel may skip
const float VX_FAR_PERIOD_MIN_HISTORY   = 12.0;  // frames of history before a far pixel may skip 3 frames of 4 (at most the history length)
const float VX_MAX_SAMPLE        = 64.0;     // clamp of a single frame's sample (fireflies)
#ifdef VX_UNDERWATER
const float VX_SURFACE_HISTORY   = 8.0;      // frames: the picture in the surface moves with the camera, so it keeps few
const float VX_SURFACE_REACH     = 120.0;    // m, how far the land is seen through the surface
#endif

// Decode without the NaN a zero vector would produce.
vec3 SafeNormal(vec4 encoded) {
    vec3 v = encoded.xyz * 2.0 - 1.0;
    float len2 = dot(v, v);
    return (len2 > 1.0e-6) ? v * inversesqrt(len2) : vec3(0.0, 1.0, 0.0);
}

// ---- Motion --------------------------------------------------------------------------------
// Whether an object that moved in the last frames (u_Frame.motionSpheres) may have changed the light
// of the surface at `pos`: it is near the surface (its own surface, its occlusion within 0.5 m), it
// stands between the surface and the sun, or between the surface and a light in range of it. Such
// a pixel keeps a short history, so a moving body's shadow and shading leave no trail behind it.
bool MotionTouches(vec3 pos, vec3 n) {
    float reach = min(u_Frame.ambientParams.y, 0.5);
    vec3 sunDir = u_Frame.sunDirection.xyz;
    bool sun = VxFeature(VX_FEATURE_SUN_SHADOWS) && dot(n, sunDir) > 0.0;
    int spheres = min(u_Frame.motionCounts.x, VX_MOTION_SPHERES);
    for (int s = 0; s < VX_MOTION_SPHERES; ++s) {
        if (s >= spheres) break;
        vec4 cr = u_Frame.motionSpheres[s];
        vec3 d = cr.xyz - pos;
        float d2 = dot(d, d);
        float near = cr.w + reach;
        if (d2 < near * near) return true;
        float along = dot(d, sunDir);
        if (sun && along > 0.0 && d2 - along * along < cr.w * cr.w) return true;
    }
    int pairs = min(u_Frame.motionCounts.y, VX_MOTION_PAIRS);
    for (int i = 0; i < VX_MOTION_PAIRS; ++i) {
        if (i >= pairs) break;
        int pair = u_Frame.motionPairs[i >> 2][i & 3];
        vec4 light = u_Lights.lights[pair & 255].positionRadius;
        vec3 toLight = light.xyz - pos;
        float l2 = dot(toLight, toLight);
        if (l2 >= light.w * light.w) continue;
        vec4 cr = u_Frame.motionSpheres[pair >> 8];
        float t = clamp(dot(cr.xyz - pos, toLight) / max(l2, 1.0e-6), 0.0, 1.0);
        vec3 q = pos + toLight * t - cr.xyz;
        if (dot(q, q) < cr.w * cr.w) return true;
    }
    return false;
}

vec3 SkyAmbient(vec3 dir) {
    return VxSkyRadiance(dir, u_Frame.sunDirection.xyz, u_Frame.sunDirection.w, u_Frame.sunRadiance.rgb,
                         u_Frame.skyZenith.rgb, u_Frame.skyHorizon.rgb, u_Frame.skyGround.rgb, 0.0);
}

// Radiance emitted by the voxel a secondary ray hit.
vec3 HitEmission(VxHit hit) {
    uint palette = 0u;      // the world uses palette 0
    if (hit.instance != VX_INVALID) {
        palette = uint(u_Instances.instances[hit.instance].boundsMaxPalette.w);
    }
    vec4 ce = u_Materials.materials[palette + hit.material].colorEmissive;
    return ce.rgb * (max(ce.a, 0.0) * u_Frame.ambientParams.z);
}

void main() {
    ivec2 px = ivec2(gl_FragCoord.xy);
    uint packed = texelFetch(u_GMaterial, px, 0).r;
    float depth = texelFetch(u_GDepth, px, 0).r;

    // Sky and unlit debug pixels carry no lighting and no history.
    if (packed == VX_GBUFFER_SKY || packed == VX_GBUFFER_DEBUG || depth <= 0.0) {
        o_Lighting = vec4(0.0);
        o_Count = 0.0;
        return;
    }

    vec3 n = SafeNormal(texelFetch(u_GNormal, px, 0));
    vec3 rd = VxCameraRay(v_Uv);
    float t = VxRayDistanceFromDepth(rd, depth);
    vec3 pos = u_Frame.cameraPos.xyz + rd * t;
    vec4 materialParams = u_Materials.materials[VxMaterialIndex(packed)].params;
    float roughness = materialParams.x;

    // Secondary rays start slightly off the surface: far enough to clear the voxel they come
    // from at any distance (reconstruction error grows with t), close enough not to skip
    // neighbouring voxels.
    float voxelSize = u_Frame.cameraPosVoxel.w;
    vec3 origin = pos + n * (voxelSize * 0.02 + t * 2.0e-4);

#ifdef VX_UNDERWATER
    bool surface = VxMaterialIndex(packed) == VX_SKIP_ID;
#else
    const bool surface = false;
#endif

    uint rng = VxRandomSeed(uint(px.x), uint(px.y), uint(u_Frame.counts.w));

    // ---- Temporal accumulation -----------------------------------------------------------------
    // Reproject into the previous frame and accept its history only if it shows the same
    // surface: on screen, similar depth, similar normal.
    float count = 0.0;
    vec4 history = vec4(0.0);
    if (u_Frame.temporalParams.z > 0.5) {
        vec2 prevUv = v_Uv - texelFetch(u_GVelocity, px, 0).rg;
        vec4 prevClip = u_Frame.prevViewProjNoJitter * vec4(pos, 1.0);
        if (prevUv.x > 0.0 && prevUv.x < 1.0 && prevUv.y > 0.0 && prevUv.y < 1.0 && prevClip.w > 1.0e-6) {
            float expectedDepth = prevClip.z / prevClip.w;
            // Bilinear footprint with every tap validated on its own, so that lighting of
            // another surface (or the empty sky) next to a silhouette never leaks in.
            vec2 texel = prevUv * u_Frame.renderSize.xy - 0.5;
            ivec2 base = ivec2(floor(texel));
            vec2 f = texel - vec2(base);
            ivec2 maxPx = ivec2(u_Frame.renderSize.xy) - ivec2(1);
            vec4 historySum = vec4(0.0);
            float countSum = 0.0;
            float weightSum = 0.0;
            for (int i = 0; i < 4; ++i) {
                ivec2 offset = ivec2(i & 1, i >> 1);
                ivec2 tap = clamp(base + offset, ivec2(0), maxPx);
                float prevDepth = texelFetch(u_PrevDepth, tap, 0).r;
                vec4 prevEncoded = texelFetch(u_PrevNormal, tap, 0);
                vec3 prevNormal = SafeNormal(prevEncoded);
                float prevCount = texelFetch(u_PrevLightCount, tap, 0).r;
                // A chunk that was not loaded yet has a depth but no lighting to reuse.
                bool sameDepth = prevDepth > 0.0 && !VxNormalUnlit(prevEncoded) &&
                                 abs(prevDepth - expectedDepth) <= VX_HISTORY_DEPTH_TOL * max(prevDepth, expectedDepth);
                // The history of the water's surface follows the picture in it, so its depth there is another one.
                if (surface && prevDepth > 0.0) sameDepth = true;
                bool sameNormal = dot(prevNormal, n) >= VX_HISTORY_NORMAL;
                float w = ((offset.x == 1) ? f.x : 1.0 - f.x) * ((offset.y == 1) ? f.y : 1.0 - f.y);
                w = (sameDepth && sameNormal) ? w : 0.0;
                historySum += max(texelFetch(u_PrevLighting, tap, 0), vec4(0.0)) * w;
                countSum += prevCount * w;
                weightSum += w;
            }
            if (weightSum > 1.0e-3) {
                history = historySum / weightSum;
                count = floor(countSum / weightSum * 255.0 + 0.5);
            }
        }
    }


    // A surface whose light a moving object may have changed keeps only a short history; it still
    // follows the checkerboard (no extra rays), so what the object left behind fades by a third
    // every other frame. A pixel at the cut is tested again each frame. Nothing moved: no cost.
    float motionCount = float(u_Frame.motionCounts.z);
    bool moved = false;
    if (count >= motionCount && u_Frame.motionCounts.x > 0 && MotionTouches(pos, n)) {
        count = motionCount;
        moved = true;
    }

    // ---- Distance budgets (lod.md "Distance budgets") --------------------------------------------
    // detailFade is 1 up to lodParams.z * D and 0 from D on: ambient occlusion, emissive light and point-light
    // shadows fade out over that range and are not traced beyond it. D = 0 turns the budget off.
    float detailDistance = u_Frame.lodParams.y;
    float detailFade = 1.0;
    if (detailDistance > 0.0) {
        detailFade = clamp((detailDistance - t) / max(detailDistance * (1.0 - u_Frame.lodParams.z), 1.0e-3), 0.0, 1.0);
    }

    // ---- Checkerboard ---------------------------------------------------------------------
    // With an established history only half of the screen traces new rays each frame (the
    // pattern alternates), the other half keeps its history. The pattern is made of 8x8 pixel
    // tiles rather than single pixels: GPUs shade fragments in SIMD groups, and a group in
    // which only some lanes skip still pays for the full trace.
    // Beyond lodParams.x a settled pixel (and not one a moving object touched) traces every 4th frame, in 16x16
    // blocks. On the Intel test GPU an 8x8 pattern of period 4 saved nothing, and 16x16 blocks saved what the share of
    // far pixels predicts (lod.md "Distance budgets"; why is not known: SIMD groups, or how the GPU spreads screen
    // tiles over its units). Along the line at lodParams.x a block can trace on up to 3 frames of 4. With a lighting
    // history under VX_CHECKERBOARD_MIN_HISTORY frames no settled pixel skips, so the far period is off as well.
    if (VxFeature(VX_FEATURE_CHECKERBOARD) && (count >= VX_CHECKERBOARD_MIN_HISTORY || (moved && count > 0.0))) {
        int tx = px.x >> 3;
        int ty = px.y >> 3;
        int frame = u_Frame.counts.w;
        float farPeriod = u_Frame.lodParams.x;
        float farHistory = min(VX_FAR_PERIOD_MIN_HISTORY, clamp(u_Frame.temporalParams.x, 1.0, 255.0));
        bool farPixel = farPeriod > 0.0 && t > farPeriod && count >= farHistory && !moved;
        bool skip = farPixel ? (((px.x >> 4) + 2 * (px.y >> 4) + frame) & 3) != 0 : ((tx + ty + frame) & 1) == 1;
        if (skip) {
            o_Lighting = history;
            o_Count = count * (1.0 / 255.0);
            return;
        }
    }

    vec3 irradiance = vec3(0.0);
    float specular = 0.0;

#ifdef VX_UNDERWATER
    // ---- The surface from below (water.md) --------------------------------------------------
    // The pixel takes the light of what is seen there: through the surface inside the Snell window, mirrored in it
    // outside. One more ray finds that point; the code below then lights it in place of the pixel's own. Output: rgb =
    // the light that comes from it, a = 1 where the ray met only sky (composite draws the sky).
    vec3 surfaceAlbedo = vec3(1.0);
    vec3 surfaceAdd = vec3(0.0);
    if (surface) {
        vec3 beyond = refract(rd, n, VX_UNDERWATER_IOR);
        bool through = dot(beyond, beyond) > 0.0;
        if (!through) beyond = reflect(rd, n);
        vec3 from = pos + (through ? -n : n) * (voxelSize * 0.02 + t * 2.0e-4);
        float reach = through ? VX_SURFACE_REACH : VX_UNDERWATER_FAR;
        VxHit hit = VxMiss();
        bool found = VxFeature(VX_FEATURE_WATER_DEPTH) && VxTraceScene(from, beyond, 0.0, reach, false, hit) && hit.material != 0u;
        vec3 liquid = u_Materials.materials[VX_SKIP_ID].colorEmissive.rgb;
        if (!found) {
            if (!through) surfaceAdd = VxWaterInscatter(from, beyond, reach, liquid);
            float keep = 1.0 / min(count + 1.0, VX_SURFACE_HISTORY);
            o_Lighting = mix(history, vec4(surfaceAdd, through && VxFeature(VX_FEATURE_WATER_DEPTH) ? 1.0 : 0.0), keep);
            o_Count = min(count + 1.0, VX_SURFACE_HISTORY) * (1.0 / 255.0);
            return;
        }
        uint palette = hit.instance != VX_INVALID ? uint(u_Instances.instances[hit.instance].boundsMaxPalette.w) : 0u;
        VxMaterial m = u_Materials.materials[palette + hit.material];
        surfaceAlbedo = m.colorEmissive.rgb;
        surfaceAdd = HitEmission(hit) + surfaceAlbedo * (u_Frame.lightFloor.rgb * u_Frame.lightFloor.w);
        if (!through) {
            vec3 left = VxWaterThrough(hit.t);
            surfaceAlbedo *= left;
            surfaceAdd = surfaceAdd * left + VxWaterInscatter(from, beyond, hit.t, liquid);
        }
        pos = from + beyond * hit.t;
        n = hit.normal;
        rd = beyond;
        origin = pos + n * (voxelSize * 0.02 + (t + hit.t) * 2.0e-4);
        materialParams = m.params;
        roughness = materialParams.x;
    }
    vec3 daylight = VxWaterDaylight(pos);
    bool lampsInWater = VxWaterOver(pos) > 0.0;
#else
    const vec3 daylight = vec3(1.0);
#endif

    // ---- Sun: one jittered shadow ray inside the sun's cone ---------------------------------
    vec3 sunDir = u_Frame.sunDirection.xyz;
    float sunU1 = VxRandom(rng);
    float sunU2 = VxRandom(rng);
    float ndl = dot(n, sunDir);
    if (ndl > 0.0) {
        float visibility = 1.0;
        if (VxFeature(VX_FEATURE_SUN_SHADOWS)) {
            vec3 dir = VxConeDirection(sunDir, u_Frame.sunDirection.w, sunU1, sunU2);
            VxHit hit = VxMiss();
            if (VxTraceScene(origin, dir, 0.0, VX_SHADOW_DISTANCE, true, hit)) {
                visibility = 0.0;
            }
        }
        irradiance += u_Frame.sunRadiance.rgb * daylight * (ndl * visibility);
        // Liquids are shaded with an animated normal in the composite pass, which evaluates the
        // glint itself: for them the channel carries the plain sun visibility instead.
        specular = VxMaterialIsLiquid(materialParams) ? visibility : VxSpecular(n, -rd, sunDir, roughness) * visibility;
    }

    // ---- Ambient: one cosine-weighted ray -----------------------------------------------------
    // A miss sees the sky; a hit is occluded (ambient occlusion) and, if the voxel glows,
    // brings its emission back - which is how emissive voxels light their surroundings.
    {
        float u1 = VxRandom(rng);
        float u2 = VxRandom(rng);
        vec3 dir = VxCosineHemisphere(n, u1, u2);
        vec3 sky = SkyAmbient(dir) * daylight * u_Frame.ambientParams.x;
        vec3 ambient = sky;

        bool occlusion = VxFeature(VX_FEATURE_AMBIENT_OCCLUSION);
        bool emissive = VxFeature(VX_FEATURE_EMISSIVE_LIGHT);
        float reach = u_Frame.ambientParams.y;
        if ((occlusion || emissive) && reach > 0.0 && detailFade > 0.0) {
            VxHit hit = VxMiss();
            // Emission needs the closest voxel; plain occlusion is happy with any.
            if (VxTraceScene(origin, dir, 0.0, reach, !emissive, hit)) {
                // Distance budget: the occlusion and the emission fade out towards D.
                ambient = occlusion ? sky * (1.0 - detailFade) : sky;
                if (emissive) {
#ifdef VX_UNDERWATER
                    ambient += HitEmission(hit) * VxWaterThrough(hit.t) * detailFade;
#else
                    ambient += HitEmission(hit) * detailFade;
#endif
                }
            }
        }
        irradiance += ambient;
    }

    // ---- Point lights: all in range, one stochastically chosen shadow ray ------------------
    {
        int lightCount = min(u_Frame.counts.z, VX_MAX_LIGHTS);
        vec3 unshadowed = vec3(0.0);
        float weightSum = 0.0;
        int chosen = -1;
        vec3 chosenValue = vec3(0.0);
        float chosenWeight = 0.0;

        for (int i = 0; i < VX_MAX_LIGHTS; ++i) {
            if (i >= lightCount) break;
            vec4 positionRadius = u_Lights.lights[i].positionRadius;
            vec3 toLight = positionRadius.xyz - pos;
            float dist2 = dot(toLight, toLight);
            float radius = positionRadius.w;
            if (dist2 >= radius * radius) continue;

            float dist = sqrt(dist2);
            vec3 l = toLight / max(dist, 1.0e-4);
            float cosine = dot(n, l);
            if (cosine <= 0.0) continue;

            vec3 value = max(u_Lights.lights[i].colorSize.rgb, vec3(0.0)) * (VxLightFalloff(dist, radius) * cosine);
#ifdef VX_UNDERWATER
            if (lampsInWater) value *= VxWaterThrough(dist);
#endif
            float weight = VxLuminance(value);
            if (weight <= 0.0) continue;

            unshadowed += value;
            // Weighted reservoir of size one: light i replaces the choice with probability
            // weight / weightSum, which selects each light proportionally to its contribution.
            weightSum += weight;
            if (VxRandom(rng) * weightSum < weight) {
                chosen = i;
                chosenValue = value;
                chosenWeight = weight;
            }
        }

        // Distance budget: beyond D every light in range lights the surface unshadowed; towards D the shadowed
        // estimate fades into that.
        if (chosen >= 0 && VxFeature(VX_FEATURE_LIGHT_SHADOWS) && detailFade > 0.0) {
            vec4 positionRadius = u_Lights.lights[chosen].positionRadius;
            float sourceRadius = max(u_Lights.lights[chosen].colorSize.a, 0.0);
            vec3 toLight = positionRadius.xyz - origin;
            float dist = max(length(toLight), 1.0e-4);
            vec3 l = toLight / dist;
            float u1 = VxRandom(rng);
            float u2 = VxRandom(rng);
            vec3 dir = VxConeDirection(l, min(sourceRadius / dist, 1.0), u1, u2);
            float reach = dist - sourceRadius;

            float visibility = 1.0;
            if (reach > 0.0) {
                VxHit hit = VxMiss();
                if (VxTraceScene(origin, dir, 0.0, reach, true, hit)) {
                    visibility = 0.0;
                }
            }
            // Unbiased estimate of the shadowed sum from the one light that was tested.
            vec3 shadowed = chosenValue * (visibility * weightSum / chosenWeight);
            irradiance += detailFade < 1.0 ? mix(unshadowed, shadowed, detailFade) : shadowed;
        } else {
            irradiance += unshadowed;
        }
    }

    vec4 current = clamp(vec4(irradiance, specular), vec4(0.0), vec4(VX_MAX_SAMPLE));

    float maxHistory = clamp(u_Frame.temporalParams.x, 1.0, 255.0);
#ifdef VX_UNDERWATER
    if (surface) {
        current = clamp(vec4(irradiance * surfaceAlbedo + surfaceAdd, 0.0), vec4(0.0), vec4(VX_MAX_SAMPLE));
        maxHistory = VX_SURFACE_HISTORY;
    }
#endif
    float samples = min(count + 1.0, maxHistory);
    o_Lighting = mix(history, current, 1.0 / samples);
    o_Count = samples * (1.0 / 255.0);
}

#endif // VX_LIGHTING_GLSL
