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
        o_Material = VxPackMaterial(hit.material, VxVoxelHash(hit.voxel + u_Frame.gridMinChunk.xyz * VX_CHUNK_SIZE)) | VX_GBUFFER_WORLD;
        o_Normal = VxEncodeNormal(hit.normal);
    }
    // The surface shows a picture that does not lie on it: the bed mirrored in it stands, for a level bed, at one fixed
    // point behind it, and what the Snell window shows is far away. The histories follow that point.
    if (hit.material == VX_SKIP_ID && hit.normal.y < -0.5) {
        bool through = rd.y * rd.y > 1.0 - 1.0 / (VX_UNDERWATER_IOR * VX_UNDERWATER_IOR);
        float image = through ? 1.0e3 : 2.0 * t + u_Frame.underwater.w / max(rd.y, 1.0e-3);   // as far over the surface as the bed is under it
        pos = u_Frame.cameraPos.xyz + rd * clamp(image, t, 1.0e3);
    }
    o_Velocity = VxMotionVector(pos, pos);
    gl_FragDepth = clamp(VxDepthFromRay(rd, t), 1.0e-7, 1.0);
}
