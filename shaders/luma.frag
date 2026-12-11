#version 460
#extension GL_GOOGLE_include_directive : require
// Luma (docs/design/exposure.md "Eye adaptation", [eye-2]): the eye's measure. One fullscreen draw into a 24 x 14 R16F
// target; each texel averages log2 luminance over its block of the TAA output (before exposure: fog, particles and the
// light floor included, the HUD not) with 4 x 4 bilinear taps. Sky taps count half, so a sky in view does not darken a
// cave mouth too much. The CPU reads the target back two frames later (fx::EyeAdaptation).
#include "include/common.glsl"
#include "shared/shading.glsl"

layout(set = 0, binding = 16) uniform sampler2D u_LumaSource;   // linear: the TAA output
layout(set = 0, binding = 17) uniform sampler2D u_GDepth;       // nearest: 0 = sky

layout(location = 0) in vec2 v_Uv;

layout(location = 0) out vec4 o_Luma;

const vec2 VX_LUMA_SIZE = vec2(24.0, 14.0);   // fx::kLumaWidth, fx::kLumaHeight

void main() {
    vec2 cell = 1.0 / VX_LUMA_SIZE;
    vec2 origin = floor(gl_FragCoord.xy) * cell;
    float sum = 0.0;
    float weights = 0.0;
    for (int j = 0; j < 4; ++j) {
        for (int i = 0; i < 4; ++i) {
            vec2 uv = origin + (vec2(i, j) + 0.5) * 0.25 * cell;
            vec3 c = max(textureLod(u_LumaSource, uv, 0.0).rgb, vec3(0.0));
            float w = textureLod(u_GDepth, uv, 0.0).r > 0.0 ? 1.0 : 0.5;
            sum += w * log2(max(VxLuminance(c), 1.0e-4));
            weights += w;
        }
    }
    o_Luma = vec4(sum / weights, 0.0, 0.0, 1.0);
}
