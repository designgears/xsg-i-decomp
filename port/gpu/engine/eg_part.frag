#version 450
#extension GL_GOOGLE_include_directive : require
// A part of a model as the GS draws it.
layout(location = 0) noperspective in vec4 v_col;
layout(location = 1) in vec2 v_st;
layout(location = 2) noperspective in float v_fog;
layout(location = 3) flat in int v_draw;
layout(location = 4) flat in int v_gone;
layout(location = 5) in float v_out;
layout(location = 6) in vec4 v_flat;
layout(location = 12) in vec2 v_mid;
layout(location = 0) out vec4 o_col;
#ifdef SKY
layout(location = 8) in vec4 v_clip;
#endif
#ifdef SOLID
// A piece of a draw of which nothing can be left out (eg_scene.cpp Pieces): without discard the card tests depth before the shader runs
layout(early_fragment_tests) in;
#endif
#include "eg_texture.glsl"
#include "eg_beside.glsl"
#ifdef SKY
#define SKY_SIZE d.wrap.zw
vec4 Texel(ivec2 i, ivec2 size) { return Texel(i); }
#include "../sky.glsl"
#endif

void main() {
    const vec4 at = v_out > 0.0 ? v_flat : v_col;
    vec4 c = floor(at + 1.0 / 256.0);
    if (FINE) c.rgb = at.rgb;
    vec4 t;
    c = Textured(c, v_st, t);
#ifndef SOLID
    const int side = d.mode.x >> 8 & 3;
    // The VU drops a triangle with a corner far outside or behind the camera.  The game's own cameras count on it (close-ups through
    // a wall), the free one must not lose the floor at her feet.  Beside the 4:3 picture one not seen in 4:3 is kept: nothing there was
    // made to be seen without it, and the room would end there (bit 8192: into the screen, whose 4:3 part is the middle 512 pixels).  Not a
    // sky's: a few huge pieces of it overlap, and the drop picks the one seen (ev2020's star field, under another piece beside 4:3).
    // Bit 16384: a piece made for beside 4:3 alone (freecam_patch.cpp flag 32), left out of the 4:3 part.
    const bool gone = v_out > 0.0 && (d.mode.x >> 10 & 1) == 0 && ((d.mode.x & 8192) == 0 || abs(v_mid.x) < 256.0 * v_mid.y || SeenIn43()) || v_gone != 0 || (d.mode.x & 16384) != 0 && abs(v_mid.x) < 256.0 * v_mid.y || (side != 0 && gl_FrontFacing == (side == 1));
    if (gone || !Passes(c.a)) discard;
#endif
    if ((d.mode.x & 16) != 0) c.rgb = FINE ? mix(d.fogcol.rgb, c.rgb, v_fog / 256.0) : floor(d.fogcol.rgb + (c.rgb - d.fogcol.rgb) * roundEven(v_fog) / 256.0 + 0.5);
    const float a = (d.mode.w & 3) == 2 ? d.fogcol.w : c.a;
    if ((d.mode.w & 4) != 0) c.rgb = (d.mode.w & 8) != 0 ? ceil(c.rgb * a / 128.0) : floor(c.rgb * a / 128.0);     // (the GS rounds the sum down, a card to the nearest: seen where many thin layers lie)
#ifdef SKY
    if ((d.mode.x & 4096) == 0) c.rgb += SkyDither();      // (into eight bits)
#endif
    o_col = vec4(c.rgb / 255.0, (d.mode.w & 16) != 0 ? 1.0 : min(a / 128.0, 1.0));
}
