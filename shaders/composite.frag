#version 460
#extension GL_GOOGLE_include_directive : require
// Composite: sky for empty pixels, otherwise albedo x filtered lighting + emission + sun
// specular and the unshadowed effect lights (blast flashes), then height fog. Liquids get an
// animated, sky-reflecting surface instead (no extra pass, no extra target: a few noise lookups on
// the pixels that show them). Also produces the debug views.
#include "include/composite.glsl"
