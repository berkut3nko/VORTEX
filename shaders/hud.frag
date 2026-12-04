#version 460
#extension GL_GOOGLE_include_directive : require
// HUD: a cell of the quad's 5 x 9 grid is drawn when its bit is set (solid rectangles have every
// bit set, glyphs their bitmap). Display-space colour, premultiplied alpha blending, no discard:
// an unset cell writes 0, which leaves the backbuffer unchanged.
// A map quad (docs/design/map.md "Looks") draws the map image u_Map instead, in the minimap or
// the parchment look; the kind is uniform per quad, so the branch costs nothing for cell quads.
#define VX_NEED_MAP
#include "include/common.glsl"

layout(location = 0) noperspective in vec2 v_Cell;
layout(location = 1) flat in uvec4 v_Data;
layout(location = 2) flat in vec2 v_Size;

layout(location = 0) out vec4 o_Color;

uint MapTexel(ivec2 t, ivec2 size) {
    if (any(lessThan(t, ivec2(0))) || any(greaterThanEqual(t, size))) return 0u;
    return u_Map.words[VX_MAP_TEXELS + uint(t.x + t.y * size.x)];
}

float HeightDm(uint w) { return float(w & 0xFFFFu); }

vec4 Minimap(uint w, uint wx, uint wz) {
    if ((w & VX_MAP_KNOWN) == 0u) return vec4(28.0, 32.0, 38.0, 217.0) / 255.0;
    if ((w & VX_MAP_EXPLORED) == 0u) return vec4(52.0, 56.0, 62.0, 255.0) / 255.0;
    vec3 c = unpackUnorm4x8(u_Map.words[VX_MAP_HEADER_WORDS + ((w >> 16u) & 0xFFu)]).rgb;
    float h = HeightDm(w);
    float hx = (wx & VX_MAP_KNOWN) != 0u ? HeightDm(wx) : h;
    float hz = (wz & VX_MAP_KNOWN) != 0u ? HeightDm(wz) : h;
    // Light from the north-west: a texel higher than its west and north neighbours is lit.
    float shade = clamp(1.0 + 0.04 * ((h - hx) + (h - hz)), 0.65, 1.3);
    float tint = 1.0 + min(0.08 * h / 320.0, 0.4);
    return vec4(clamp(c * shade * tint, 0.0, 1.0), 1.0);
}

vec4 Parchment(uint w, uint wx, uint wz) {
    vec3 paper = vec3(236.0, 222.0, 186.0) / 255.0;
    if ((w & VX_MAP_KNOWN) == 0u || (w & VX_MAP_EXPLORED) == 0u) return vec4(paper * 0.94, 1.0);
    vec4 ink = unpackUnorm4x8(u_Map.words[VX_MAP_HEADER_WORDS + VX_MAP_PALETTE_WORDS + ((w >> 16u) & 0xFFu)]);
    vec3 c = mix(paper, ink.rgb, ink.a);
    uint contour = max(u_Map.words[5], 1u);
    uint band = (w & 0xFFFFu) / contour;
    bool line = ((wx & VX_MAP_EXPLORED) != 0u && (wx & 0xFFFFu) / contour != band) ||
                ((wz & VX_MAP_EXPLORED) != 0u && (wz & 0xFFFFu) / contour != band);
    if (line) c = mix(c, vec3(110.0, 85.0, 60.0) / 255.0, (band % 5u) == 0u ? 0.85 : 0.55);
    return vec4(c, 1.0);
}

vec4 HotZones(vec4 c, vec2 texel, float texelsPerPixel) {
    uint n = min(u_Map.words[6], 8u);
    float pulse = 0.65 + 0.35 * sin(u_Frame.temporalParams.w * 6.2831853);
    vec3 amber = vec3(255.0, 170.0, 60.0) / 255.0;
    for (uint i = 0u; i < n; ++i) {
        uint b = 8u + 4u * i;
        vec2 centre = vec2(float(int(u_Map.words[b])), float(int(u_Map.words[b + 1u]))) / 16.0;
        float radius = float(u_Map.words[b + 2u]) / 16.0;
        float d = distance(texel, centre);
        if (abs(d - radius) < texelsPerPixel) c.rgb = mix(c.rgb, amber, 0.9 * pulse);
        else if (d < radius) c.rgb = mix(c.rgb, amber, 0.12 * pulse);
    }
    return c;
}

vec4 MapPixel() {
    vec2 local = (v_Cell / vec2(VX_HUD_CELLS_X, VX_HUD_CELLS_Y) - 0.5) * v_Size;
    if ((v_Data.w & VX_HUD_FLAG_CIRCLE) != 0u) {
        float r = 0.5 * min(v_Size.x, v_Size.y);
        float d = length(local);
        if (d > r) return vec4(0.0);
        if (d > r - 2.0) return vec4(230.0, 225.0, 210.0, 255.0) / 255.0;
    }
    float scale = float(v_Data.x & 0xFFFFu) / 256.0;
    // int(uint) keeps the bit pattern: a centre west or north of the origin is negative.
    vec2 centre = vec2(float(int(v_Data.y)), float(int(v_Data.z))) / 16.0;
    vec2 texel = centre + local * scale;
    ivec2 t = ivec2(floor(texel));
    ivec2 size = ivec2(int(u_Map.words[0]), int(u_Map.words[1]));
    uint w = MapTexel(t, size);
    uint wx = MapTexel(t - ivec2(1, 0), size);
    uint wz = MapTexel(t - ivec2(0, 1), size);
    vec4 c = (v_Data.w & 0xFFu) == VX_HUD_KIND_MAP_MINIMAP ? Minimap(w, wx, wz) : Parchment(w, wx, wz);
    c = HotZones(c, texel, scale);
    return c;
}

void main() {
    if ((v_Data.w & 0xFFu) != VX_HUD_KIND_CELLS) {
        vec4 c = MapPixel();
        float a = c.a * float(v_Data.x >> 24u) / 255.0;
        o_Color = vec4(c.rgb * a, a);
        return;
    }
    ivec2 cell = clamp(ivec2(floor(v_Cell)), ivec2(0), ivec2(VX_HUD_CELLS_X - 1, VX_HUD_CELLS_Y - 1));
    uint bit = uint(cell.y * VX_HUD_CELLS_X + cell.x);
    uint word = bit < 32u ? v_Data.y : v_Data.z;
    float on = float((word >> (bit & 31u)) & 1u);
    vec4 color = unpackUnorm4x8(v_Data.x);
    o_Color = vec4(color.rgb * color.a, color.a) * on;
}
