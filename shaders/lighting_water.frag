#version 460
#extension GL_GOOGLE_include_directive : require
// Lighting of a camera under water (water.md): every ray runs through the camera's water, daylight and lamps lose
// light to it, and a pixel on the surface seen from below holds what is seen through it or mirrored in it.
#define VX_UNDERWATER
#include "include/lighting.glsl"
