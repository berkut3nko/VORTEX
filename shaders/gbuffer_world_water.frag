#version 460
#extension GL_GOOGLE_include_directive : require
// G-buffer, streaming world, camera under water (water.md): the primary ray runs through the camera's water to its bed,
// to whatever stands in it, or to its surface (material = the water's id, the normal looking back at the camera).
#define VX_UNDERWATER
#define VX_NEED_TRACE
#include "include/common.glsl"
#include "include/underwater.glsl"
#include "shared/shading.glsl"

layout(location = 0) in vec2 v_Uv;

layout(location = 0) out uint o_Material;
layout(location = 1) out vec4 o_Normal;
layout(location = 2) out vec2 o_Velocity;

void main() {
    vec3 rd = VxCameraRay(v_Uv);
    VxHit hit = VxMiss();
    // Past VX_UNDERWATER_FAR the water is all there is to see: composite draws it for an empty pixel.
    if (!VxTraceLiquid(u_Frame.cameraPosVoxel.xyz, rd, VX_UNDERWATER_FAR / u_Frame.cameraPosVoxel.w, VX_SKIP_ID, hit)) {
        discard;
    }
    float t = hit.t * u_Frame.cameraPosVoxel.w;
    vec3 pos = u_Frame.cameraPos.xyz + rd * t;

    if (hit.material == 0u) {
        o_Material = VX_GBUFFER_SKY;      // a chunk that is not loaded yet
        o_Normal = VX_NORMAL_UNLIT;
    } else if (u_Frame.settings.y == VX_DEBUG_STEPS) {
        o_Material = VX_GBUFFER_DEBUG;
        o_Normal = vec4(VxHeatColor(float(hit.steps) * (1.0 / 96.0)), 0.0);
    } else {
        o_Material = VxPackMaterial(hit.material, VxVoxelHash(hit.voxel + u_Frame.gridMinChunk.xyz * VX_CHUNK_SIZE));
        o_Normal = VxEncodeNormal(hit.normal);
    }
    o_Velocity = VxMotionVector(pos, pos);
    gl_FragDepth = clamp(VxDepthFromRay(rd, t), 1.0e-7, 1.0);
}
