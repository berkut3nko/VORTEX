#version 460
#extension GL_GOOGLE_include_directive : require
// Composite of a camera under water (water.md): the water between the camera and each surface in place of the fog, and
// the surface seen from below. One variant for every fog preset: no fog of the air is seen under water.
#define VX_UNDERWATER
#include "include/composite.glsl"
