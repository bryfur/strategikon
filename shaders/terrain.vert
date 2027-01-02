#version 460
#extension GL_GOOGLE_include_directive : require
#include "terrain_vertex.glsl"
void main() { whole(gl_InstanceIndex); }
