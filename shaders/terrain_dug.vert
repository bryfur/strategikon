#version 460
#extension GL_GOOGLE_include_directive : require
#define PIECES
#include "terrain_vertex.glsl"
void main() { piece(squares.s[gl_InstanceIndex]); }
