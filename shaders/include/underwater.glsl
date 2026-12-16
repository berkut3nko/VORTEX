// =============================================================================
//  Water between things, for a camera under water (docs/design/water.md "The view under water").
// =============================================================================
//  Included after include/common.glsl by the *_water.frag passes and by particles.vert. Presentation only.
//
//  Light loses exp(-VX_UNDERWATER_EXTINCTION * d) over d metres along any ray; daylight loses
//  exp(-VX_UNDERWATER_DAYLIGHT * d) over d metres of depth (it comes from above and scatters forward, so it
//  reaches deeper than a view ray does). Red goes first in both.
// =============================================================================
#ifndef VX_UNDERWATER_GLSL
#define VX_UNDERWATER_GLSL

const vec3  VX_UNDERWATER_EXTINCTION = vec3(0.34, 0.135, 0.115);  // 1/m
const vec3  VX_UNDERWATER_DAYLIGHT   = vec3(0.20, 0.060, 0.045);  // 1/m of depth
const float VX_UNDERWATER_FAR        = 36.0;    // m: blue-green keeps under 2 % of its light over it
const float VX_UNDERWATER_SCATTER    = 0.45;    // the share of the light in the water that it sends to the eye
const float VX_UNDERWATER_FLOOR      = 2.5;     // the light floor counts so much more in the water between: far walls stand out
const float VX_UNDERWATER_IOR        = 1.33;

// Metres of water over a point (render space), 0 above the level.
float VxWaterOver(vec3 pos) {
    return max(u_Frame.cameraPos.y + u_Frame.underwater.y - pos.y, 0.0);
}

// What is left of the daylight at a point.
vec3 VxWaterDaylight(vec3 pos) {
    return exp(-VX_UNDERWATER_DAYLIGHT * VxWaterOver(pos));
}

vec3 VxWaterThrough(float dist) {
    return exp(-VX_UNDERWATER_EXTINCTION * dist);
}

// The light that the water along `from` + rd * [0, dist] scatters to `from`. `liquid` is the water's albedo.
// Daylight falls with depth, so the sum over the ray is (1 - e^(-(s - k rd.y) d)) / (s - k rd.y) for each channel: the
// water glows towards the surface and is dark downwards. The light floor (exposure.md) lights the water as it lights
// every surface: in a flooded cave it is what tells near walls from far ones.
vec3 VxWaterInscatter(vec3 from, vec3 rd, float dist, vec3 liquid) {
    vec3 sky = mix(u_Frame.skyHorizon.rgb, u_Frame.skyZenith.rgb, 0.8) * u_Frame.ambientParams.x;
    vec3 day = (u_Frame.sunRadiance.rgb * max(u_Frame.sunDirection.y, 0.0) + sky) * u_Frame.underwater.z;
    vec3 s = VX_UNDERWATER_EXTINCTION;
    vec3 a = s - VX_UNDERWATER_DAYLIGHT * rd.y;       // above 0: the daylight constant is the smaller one
    vec3 fromDay = day * VxWaterDaylight(from) * (vec3(1.0) - exp(-a * dist)) * s / a;
    vec3 fromFloor = u_Frame.lightFloor.rgb * (u_Frame.lightFloor.w * VX_UNDERWATER_FLOOR) * (vec3(1.0) - exp(-s * dist));
    return liquid * VX_UNDERWATER_SCATTER * (fromDay + fromFloor);
}

#endif // VX_UNDERWATER_GLSL
