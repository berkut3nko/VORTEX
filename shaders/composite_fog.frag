#version 460
#extension GL_GOOGLE_include_directive : require
// Composite with the fog terms of fog.md stage 1 (the presets low, medium and high): the sun lobe on the fog colour,
// the ground mist and the blast-dust puffs. composite.frag is the `off` preset and has none of them.
#define VX_LOCAL_FOG
#include "include/composite.glsl"
