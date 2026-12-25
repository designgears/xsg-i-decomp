#version 450
// The canvas to the screen (eg_hdr.cpp).  The same formula as Expect() there, which the self test holds it against.
layout(set = 0, binding = 0) uniform sampler2D canvas;
layout(push_constant) uniform P {
    float white, peak;      // nits
    int kind;               // 1 scRGB, 2 HDR10
} p;
layout(location = 0) out vec4 o;

// An SDR screen's own curve, not the piecewise sRGB one (that lifts the dark parts: the known washed-out look); above white a soft
// shoulder up to the peak, by the brightest channel, so that a hue stays itself
vec3 Nits(vec3 c) {
    vec3 l = pow(max(c, vec3(0.0)), vec3(2.2)) * p.white;
    const float most = max(l.r, max(l.g, l.b)), room = p.peak - p.white;
    if (most > p.white) l *= (room > 0.0 ? p.white + room * (1.0 - exp((p.white - most) / room)) : p.white) / most;
    return l;
}

void main() {
    const vec3 l = Nits(texelFetch(canvas, ivec2(gl_FragCoord.xy), 0).rgb);
    if (p.kind == 1) {
        o = vec4(l / 80.0, 1.0);
        return;
    }
    // BT.709 to BT.2020 (ITU-R BT.2087), then SMPTE ST 2084; ten bits, dithered as eg_picture.comp's eight
    const mat3 wide = mat3(0.627404, 0.069097, 0.016391, 0.329283, 0.919540, 0.088013, 0.043313, 0.011362, 0.895595);
    const vec3 y = pow(clamp(wide * l / 10000.0, 0.0, 1.0), vec3(0.1593017578125));
    const vec3 e = pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), vec3(78.84375));
    const float noise = fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715))));
    o = vec4(floor(e * 1023.0 + clamp(noise, 0.02, 0.98)) / 1023.0, 1.0);
}
