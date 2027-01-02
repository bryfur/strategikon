// The corners of the land: whole() those of a tile, piece() those of one square of it in which something is dug.
#include "common.glsl"
#include "land.glsl"
#include "tiles.glsl"
#include "ground.glsl"
#include "globe.glsl"
layout(location = 0) out vec2 vP;
layout(location = 1) out vec3 vPos;
layout(location = 2) out float vMorph;
layout(location = 3) flat out uint vTile;
layout(location = 4) out vec2 vFar;
#ifndef SHADOW
layout(location = 5) out vec4 vWide;                                // wideAt()
layout(location = 6) out vec4 vSky;
#endif

void seen(Tile t, vec3 pos, vec2 none) {
    vPos = pos;
    vFar = frame.globe.y > 0.0 ? uvOf(ofChart(vec2(t.world - EAST) + vP * t.size)) : none;
#ifdef SHADOW
    gl_Position = frame.sunView * vec4(pos, 1.0);
#else
    vWide = wideAt(t, vP, pos, vSky);
    gl_Position = frame.viewProj * vec4(pos, 1.0);
#endif
}

void whole(uint which) {
    Tile t = tiles.t[which];
    ivec2 g = ivec2(gl_VertexIndex % (GRID + 3), gl_VertexIndex / (GRID + 3)) - 1;
    ivec2 c = clamp(g, ivec2(0), ivec2(GRID));
    bool skirt = any(notEqual(c, g));
    vec2 p;
    float blend;
    vec3 pos = corner(t, c, p, blend);
    if (skirt) pos.z -= t.size * 0.03;
    vP = p; vMorph = blend; vTile = which;
    seen(t, pos, vec2(0.0));
}

#ifdef PIECES
// One square of the land's mesh in which something is dug, in 32 x 32 or fewer pieces. It lies on the same two triangles, so that it joins its neighbours.
layout(set = 1, binding = 2, std430) readonly buffer Squares { uint s[]; } squares;       // tile | column << 12 | row << 18 | how many pieces << 24
CONSTANTS { uint first; } from;                                     // where this frame's tiles begin

void piece(uint s) {
    int n = int(s >> 24);
    uint which = from.first + (s & 4095u);
    Tile t = tiles.t[which];
    ivec2 at = ivec2(s >> 12 & 63u, s >> 18 & 63u);
    ivec2 g = ivec2(gl_VertexIndex % (n + 3), gl_VertexIndex / (n + 3)) - 1, c = clamp(g, ivec2(0), ivec2(n));
    vec2 q = vec2(c) / n, pa, pe, pn, pz;
    float ba, be, bn, bz;
    vec3 a = corner(t, at, pa, ba), e = corner(t, at + ivec2(1, 0), pe, be), u = corner(t, at + ivec2(0, 1), pn, bn), z = corner(t, at + ivec2(1, 1), pz, bz);
    // Each square is cut from its south-east to its north-west corner.
    bool south = q.x + q.y <= 1.0;
    vec3 pos = south ? a + (e - a) * q.x + (u - a) * q.y : z + (u - z) * (1.0 - q.x) + (e - z) * (1.0 - q.y);
    vP = south ? pa + (pe - pa) * q.x + (pn - pa) * q.y : pz + (pn - pz) * (1.0 - q.x) + (pe - pz) * (1.0 - q.y);
    vMorph = ba; vTile = which;
    pos.z += dugBy(pos.xy) * frame.exag;
    if (any(notEqual(c, g))) pos.z -= 0.25;
    seen(t, pos, vec2(0.5, 0.79));
}
#endif
