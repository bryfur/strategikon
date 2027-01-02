#version 460
#extension GL_GOOGLE_include_directive : require
#define PIECES                                                      // where a second pipeline is dear: from.first tells which of the two it is
#include "terrain_vertex.glsl"
void main() { if (from.first == 0xffffffffu) whole(gl_InstanceIndex); else piece(squares.s[gl_InstanceIndex]); }
