// =============================================================================
//  Fog terms of fog.md stage 1, shared by the GPU and the C++ tests
// =============================================================================
//  Compiled as GLSL (composite_fog.frag, particles.vert) and as C++ (tests/graphics/
//  FogShadingTests.cpp) through vx_cpp.h: only the common subset of both languages.
//  Include it after vx_glsl.glsl (GLSL) or vx_cpp.h (C++).
//
//  All densities are extinction in 1/m; every function returns an optical depth, so a
//  caller can sum terms and cap them before one exp.
// =============================================================================
#ifndef VX_SHARED_FOG_GLSL
#define VX_SHARED_FOG_GLSL

// The summed depth of the blast-dust puffs along one ray is capped here: ln(1 / 0.35), so the
// transmittance through any number of overlapping puffs stays at 0.35 or more.
VX_CONST_FLOAT(VX_FOG_PUFF_MAX_DEPTH, 1.0498221f)
// Puff records in u_FogPuffs at most (fx::FogPuffs::kSlots).
VX_CONST_INT(VX_MAX_FOG_PUFFS, 8)
VX_CONST_FLOAT(VX_FOG_INV_4PI, 0.0795774715f)

// Henyey-Greenstein phase function, normalised over the sphere (1/sr). cosTheta is the cosine
// between the view ray and the direction towards the light; g > 0 scatters forward.
float VxFogPhase(float cosTheta, float g) {
    float g2 = g * g;
    float d = max(1.0f + g2 - 2.0f * g * cosTheta, 1.0e-6f);
    return (1.0f - g2) * VX_FOG_INV_4PI / (d * sqrt(d));
}

// Optical depth of the ground mist along ro + t * rd for t in [start, dist]. The density is
// d0 * e^(-k * max(y - base, 0)): constant d0 below `base`, so a ray deep in a cave or a crater
// never gets more than d0 per metre. The segment is split where it crosses y = base; the part
// above uses the stable form of the exponential integral (as VxFogAmount in shading.glsl).
// rd must be unit length.
float VxFogMistDepth(vec3 ro, vec3 rd, float dist, float d0, float k, float base, float start) {
    float a = max(start, 0.0f);
    float b = max(dist, a);
    if (d0 <= 0.0f || b <= a) return 0.0f;
    float len = b - a;
    float falloff = max(k, 0.0f);
    float y0 = ro.y + rd.y * a - base;   // heights above the base at both ends
    float y1 = ro.y + rd.y * b - base;
    if (abs(rd.y) < 1.0e-6f) {
        return d0 * len * (y0 <= 0.0f ? 1.0f : exp(clamp(-falloff * y0, -80.0f, 60.0f)));
    }
    float below = 0.0f;                  // length of the part below the base
    if (y0 <= 0.0f && y1 <= 0.0f) {
        below = len;
    } else if (y0 <= 0.0f || y1 <= 0.0f) {
        float tc = clamp(-y0 / rd.y, 0.0f, len);   // where the ray crosses the base, from a
        below = (y0 <= 0.0f) ? tc : len - tc;
    }
    float above = len - below;
    float hLow = max(min(y0, y1), 0.0f);
    float hHigh = max(max(y0, y1), 0.0f);
    float x = falloff * (hHigh - hLow);
    float integral = (x > 1.0e-3f) ? (1.0f - exp(-min(x, 80.0f))) / x : 1.0f - 0.5f * x;
    return d0 * below + d0 * exp(clamp(-falloff * hLow, -80.0f, 60.0f)) * above * integral;
}

// Optical depth along ro + t * rd, t in [0, tMax], of a sphere (centre xyz, radius w of
// centerRadius) whose density is sigma * (1 - s^2 / r^2) at distance s from the centre (closed
// form, Quilez "sphere density"). Integrated in the ray parameter relative to the closest
// approach, so a far camera loses no precision. rd must be unit length.
float VxFogPuffDepth(vec3 ro, vec3 rd, float tMax, vec4 centerRadius, float sigma) {
    float r = centerRadius.w;
    if (sigma <= 0.0f || r <= 0.0f) return 0.0f;
    vec3 m = ro - vec3(centerRadius.x, centerRadius.y, centerRadius.z);
    float b = dot(m, rd);
    vec3 q = m - rd * b;                  // closest approach of the ray's line to the centre
    float h = r * r - dot(q, q);          // half chord squared
    if (h <= 0.0f) return 0.0f;
    float halfChord = sqrt(h);
    // s = t + b runs from -halfChord to +halfChord through the sphere; clip it to [0, tMax] in t.
    float s0 = max(-halfChord, b);
    float s1 = min(halfChord, tMax + b);
    if (s1 <= s0) return 0.0f;
    float integral = h * (s1 - s0) - (s1 * s1 * s1 - s0 * s0 * s0) / 3.0f;
    return max(sigma / (r * r) * integral, 0.0f);
}

#endif // VX_SHARED_FOG_GLSL
