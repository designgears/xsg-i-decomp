// An image with mipmaps, filtered by the card (eg_surface.cpp Get).  wrap.zw: the texture's size as TEX0 has it; window.xy: where the image
// begins in it; pic: one texel of the image in S and T, what its alpha is multiplied by.
vec4 Smooth(sampler2D t, vec2 st, ivec4 wrap, ivec4 window, vec4 pic) {
    return texture(t, (st * vec2(wrap.zw) - vec2(window.xy)) * pic.xy) * vec4(1.0, 1.0, 1.0, pic.z);
}
