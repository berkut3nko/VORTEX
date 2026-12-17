#version 460
#extension GL_GOOGLE_include_directive : require
// Present: bilinear upscale to the output resolution, exposure, tone mapping, sRGB curve and
// a small dither against banding. The backbuffer is UNORM, so the curve is applied here.
#include "include/common.glsl"
#include "shared/shading.glsl"

layout(set = 0, binding = 16) uniform sampler2D u_Color;    // linear

layout(location = 0) in vec2 v_Uv;

layout(location = 0) out vec4 o_Color;

// Interleaved gradient noise (Jimenez): cheap, well distributed screen-space noise in [0, 1).
float Dither(vec2 pixel) {
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

// render-style.md prototypes (temporary). The curve on the brightest channel keeps a colour's hue; a share of the
// per-channel curve lets a strong light still go pale.
vec3 TonemapHue(vec3 c, float keep) {
    float peak = max(max(c.r, c.g), max(c.b, 1.0e-5));
    vec3 hue = c * (VxTonemapAces(vec3(peak)).r / peak);
    return mix(VxTonemapAces(c), hue, keep);
}

// Display values in, display values out.
vec3 StyleGrade(vec3 c, int style) {
    float l = VxLuminance(c);
    if (style == 1) {
        // By day sepia ink to paper white; by night blue-black ink.
        float day = smoothstep(0.2, 2.0, VxLuminance(u_Frame.sunRadiance.rgb));
        c = mix(vec3(l), c, 0.86);
        return c * mix(vec3(0.94, 0.95, 0.97), vec3(0.945, 0.915, 0.855), day) + mix(vec3(0.016, 0.020, 0.034), vec3(0.050, 0.041, 0.030), day);
    }
    if (style == 2) {
        vec3 s = c * c * (3.0 - 2.0 * c);
        return mix(vec3(l), mix(c, s, 0.30), 0.90);
    }
    return c + vec3(-0.012, 0.0, 0.020) * (1.0 - l);
}

void main() {
    vec2 uv = v_Uv;
    if (u_Frame.underwater.x > 0.0 && VxFeature(VX_FEATURE_WATER_DEPTH)) {
        // Under water the picture sways (water.md): two slow waves, under 2 output pixels at 720 lines. It is pulled in
        // by as much, so no edge pixel repeats. The HUD is drawn after this pass and stays still.
        const float sway = 0.0024;
        float time = u_Frame.temporalParams.w;
        uv = mix(vec2(sway), vec2(1.0 - sway), uv) + sway * vec2(sin(uv.y * 9.0 + time * 1.3), 0.6 * sin(uv.x * 7.0 - time * 1.1));
    }
    vec3 color = max(texture(u_Color, uv).rgb, vec3(0.0));

    // Normals, depth, traversal cost, motion and material ids are data, not light: they are
    // shown as stored. Everything else goes through the display transform.
    int debugView = u_Frame.settings.y;
    bool data = debugView == VX_DEBUG_NORMAL || debugView == VX_DEBUG_DEPTH || debugView == VX_DEBUG_STEPS ||
                debugView == VX_DEBUG_MOTION || debugView == VX_DEBUG_MATERIAL;
    if (data) {
        color = clamp(color, vec3(0.0), vec3(1.0));
    } else {
        int style = int(u_Frame.lodParams.w);
        color *= max(u_Frame.ambientParams.w, 0.0);
        color = style != 0 ? TonemapHue(color, 0.65) : VxTonemapAces(color);
        color = VxLinearToSrgb(color);
        if (style != 0) color = StyleGrade(color, style);
    }

    // The edge: the own damage (dark red, stronger on the side of the damage's source), Frost (cold blue) or Burning (orange). A few ALU per pixel in a pass that
    // writes every pixel anyway; a blended full-screen quad would cost a read and a write more (about 0.15 ms on the
    // UHD 620). The branch is uniform: no cost while there is no edge.
    vec4 edge = u_Frame.edgeVignette;
    if (edge.x > 0.0) {
        vec2 p = v_Uv * 2.0 - 1.0;                                   // -1..1, y down
        float ring = smoothstep(0.45, 1.3, length(p * vec2(0.85, 1.0)));
        float side = max(dot(p / max(length(p), 1e-4), edge.yz), 0.0);
        float k = edge.x * ring * mix(1.0, 0.3 + 1.4 * side, edge.w);
        color = mix(color, u_Frame.edgeColour.rgb, clamp(k, 0.0, 0.85));
    }

    // Backdrop of a HUD menu: darkening here costs nothing, a full-screen blended quad would not.
    color *= 1.0 - float(clamp(u_Frame.settings.w, 0, 255)) * (1.0 / 255.0);

    // +- half an 8-bit step.
    color += (Dither(gl_FragCoord.xy) - 0.5) * (1.0 / 255.0);
    o_Color = vec4(clamp(color, vec3(0.0), vec3(1.0)), 1.0);
}
