// Hair, skin, cloth and eyes of a mod's models (eg_kind.h), under the game's own three lights and ambient.  Included by eg_part.frag with
// KIND.  Everything is worked out in the numbers the game lights by (1.0 = the texture as it is), so that these surfaces stand in its dark
// rooms as bright as what is beside them; only the shape of the light on them is new.
layout(location = 10) in vec4 v_tint;       // eg_part.vert
layout(location = 11) in vec3 v_more;
layout(set = 0, binding = 6) uniform sampler2D own_shadow;      // the figure from its strongest light: larger is nearer to it
const int HAIR = 1, SKIN = 2, CLOTH = 3, EYE = 4;
const float HAIR_CORE = 64.0;               // eg_surface.h kHairCore
const float UP = 1.0;                       // which way the models at rest have up

int KindOf() { return d.mode.x >> 17 & 7; }
// eg_kind.cpp Add and Plan: 0 the sheen; 1 roughness without a map, the shadow's strength, its light, metres its depth spans;
// 2 to 4 the way into the map; 5 the map's place, metres a texel, texels; 6 (eyes) the figure's brightest light, how bright
vec4 Of(int k) { return quad[int(d.pic.w) + k]; }

struct Light { vec3 to, color; float open; };       // toward it; how much of it comes here past the figure itself
float Smooth01(float a, float b, float x) { return smoothstep(a, b, x); }
float Sat(float x) { return clamp(x, 0.0, 1.0); }
vec3 Sat(vec3 x) { return clamp(x, vec3(0.0), vec3(1.0)); }
float Luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }

// The figure's shadow on itself: x how much light comes, y metres of the figure the light has gone through.  Sixteen places on a sunflower's
// spiral (Vogel), always the same, each mixed between its four texels: soft without noise, so it is as good without smoothing over time.
vec2 OwnShadow(vec3 n, float wide) {
    const vec4 how = Of(1), at = Of(5);
    if (how.y <= 0.0) return vec2(1.0, 0.0);
    const vec4 p = vec4(v_mpos + n * (0.002 + 1.5 * at.z), 1.0);
    const vec3 q = vec3(dot(Of(2), p), dot(Of(3), p), dot(Of(4), p));
    if (any(lessThan(q.xy, vec2(0.01))) || any(greaterThan(q.xy, vec2(0.99)))) return vec2(1.0, 0.0);
    const vec2 size = vec2(textureSize(own_shadow, 0));
    if (size.x < at.w) return vec2(1.0, 0.0);
    const float bias = 0.0015 / how.w, r = max(wide / at.z, 1.5);
    // the places beside it lie on the surface too, which slants: nearer or farther by this much a texel
    const vec3 rows = vec3(dot(n, Of(2).xyz), dot(n, Of(3).xyz), dot(n, Of(4).xyz)) / vec3(dot(Of(2).xyz, Of(2).xyz), dot(Of(3).xyz, Of(3).xyz), dot(Of(4).xyz, Of(4).xyz));
    const vec2 slant = clamp(-rows.xy / max(rows.z, 1e-6) / at.w, vec2(-4.0 * at.z / how.w), vec2(4.0 * at.z / how.w));
    float open = 0.0, through = 0.0;
    for (int k = 0; k < 16; ++k) {
        const float a = 2.399963 * float(k), l = sqrt((float(k) + 0.5) / 16.0) * r;
        const vec2 o = vec2(cos(a), sin(a)) * l, t = (at.xy + q.xy) * at.w + o;
        const vec4 z = textureGather(own_shadow, t / size), nearer = z - q.z - dot(o, slant) - 0.15 * l * at.z / how.w;
        const vec2 f = fract(t - 0.5);
        const vec4 w = vec4((1.0 - f.x) * f.y, f.x * f.y, f.x * (1.0 - f.y), (1.0 - f.x) * (1.0 - f.y));
        open += dot(w, vec4(lessThanEqual(nearer, vec4(bias))));
        through += dot(w, max(nearer, vec4(0.0)));
    }
    return vec2(mix(1.0, open / 16.0, how.y), through / 16.0 * how.w * how.y);
}
Light LightOf(int k, vec2 own) {
    const vec3 l = vec3(K(973)[k], K(974)[k], K(975)[k]);
    const float ll = length(l);
    return Light(ll > 0.0 ? l / ll : vec3(0.0, 1.0, 0.0), K(977 + k).xyz * ll, k == int(Of(1).z) ? own.x : 1.0);
}

float Ggx(float nh, float rough) {
    const float a = max(rough * rough, 0.002), a2 = a * a, q = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (q * q);                    // (times pi: a white surface gives 1.0 back)
}
float Fresnel(float f0, float vh) { return f0 + (1.0 - f0) * pow(1.0 - vh, 5.0); }
// What the room gives back off a surface that is no metal: Karis's fit of the split sum
float RoomShine(float f0, float rough, float nv) {
    const vec4 r = rough * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    const float e = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    return f0 * (-1.04 * e + r.z) + 1.04 * e + r.w;
}
// Occlusion with the light that a bright surface throws back at itself: the fit of Jimenez et al. 2016 ("Practical Realtime Strategies for
// Accurate Indirect Occlusion"): skin darkens to red, not to grey
vec3 Hidden(float open, vec3 albedo) {
    const vec3 a = 2.0404 * albedo - 0.3324, b = -4.7951 * albedo + 0.6417, c = 2.7552 * albedo + 0.6903;
    return max(vec3(open), ((open * a + b) * open + c) * open);
}

// ---- Skin.  Light scatters under it: each colour is lit as if by a normal and an edge of shadow of its own softness, red the widest (the
// blended normals of Ma et al. 2007 and Jimenez; the curve stands in for the ring integral of Penner 2011, "Pre-Integrated Skin Shading").
// Thin parts let light through (Barre-Brisebois and Bouchard 2011).  The shine has two lobes, of the skin and of the film on it.
vec3 Skin(vec3 albedo, vec3 n, vec3 smooth_, vec3 V, float open, float rough, float thin, vec2 own) {
    const float nv = max(dot(n, V), 1e-3);
    const vec3 nr = normalize(mix(n, smooth_, 0.65)), ng = normalize(mix(n, smooth_, 0.35)), wide = vec3(0.42, 0.18, 0.10);
    vec3 lit = K(980).xyz * Hidden(open, albedo), shine = vec3(0.0), through = vec3(0.0);
    const vec3 by = Diffuse();
    for (int k = 0; k < 3; ++k) {
        const Light l = LightOf(k, own);
        const float nl = dot(n, l.to), past = Smooth01(-0.05, 0.2, dot(smooth_, l.to));
        // as the plain cosine where light falls well, a soft foot where it ends
        const vec3 c = vec3(dot(nr, l.to), dot(ng, l.to), nl), x = max(c + sqrt(c * c + wide * wide) - 0.05 * wide, vec3(0.0)) / (1.0 + sqrt(1.0 + wide * wide));
        const vec3 shade = mix(vec3(1.0), pow(vec3(l.open), vec3(0.65, 1.0, 1.15)), past);
        lit += l.color * by * x * shade;
        const float back = pow(Sat(dot(V, -normalize(l.to + smooth_ * 0.35))), 3.0) + 0.25 * Sat(-nl);
        through += l.color * by * thin * back * exp(-own.y * (k == int(Of(1).z) ? 60.0 : 0.0));
        if (nl > 0.0) {
            const vec3 H = normalize(l.to + V);
            const float nh = Sat(dot(n, H)), vh = Sat(dot(V, H)), kelemen = 0.25 / max(vh * vh, 0.1);
            shine += l.color * nl * l.open * Fresnel(0.028, vh) * kelemen * mix(Ggx(nh, rough), Ggx(nh, rough * 0.55), 0.18);
        }
    }
    const vec3 room = K(980).xyz + C3(vec3(0.5)) * by;
    return albedo * lit + (0.25 + albedo) * vec3(0.85, 0.24, 0.12) * through + (shine + room * RoomShine(0.028, rough, nv) * 0.85) * mix(open, 1.0, 0.3);
}

// ---- Hair.  A strand shines in a ring round itself: Kajiya and Kay 1989 with the two highlights of Marschner et al. 2003, one off its
// surface, in the light's colour and toward the root, one through it, in the hair's own and toward the tip (Scheuermann 2004, "Practical
// Real-Time Hair Rendering and Shading"); and the light that comes through where hair is thin against it.
vec3 Strand(vec3 st_n) {                    // from root to tip: down the picture (glTF's v)
    const vec3 dp1 = dFdx(v_mpos), dp2 = dFdy(v_mpos);
    const vec2 uv = MapAt(v_st), du1 = dFdx(uv), du2 = dFdy(uv);
    const vec3 t = (dp1 * du2.x - dp2 * du1.x) * (du1.x * du2.y - du2.x * du1.y < 0.0 ? -1.0 : 1.0);
    const float l = dot(t, t);
    if (l <= 0.0) return normalize(cross(st_n, vec3(0.31, 0.2, 0.93)));
    // a card is flat between its corners, the normal is not: laid along that, the strand bends as smoothly as it
    const vec3 T = -t * inversesqrt(l);
    const float lean = dot(T, st_n);
    return normalize(T - st_n * lean * (1.0 - Smooth01(0.5, 0.85, abs(lean))));
}
float Ring(vec3 t, vec3 h, float power) {
    const float th = dot(t, h);
    return Smooth01(-1.0, 0.0, th) * pow(sqrt(max(1.0 - th * th, 0.0)), power);
}
vec3 Hair(vec3 albedo, vec3 n, vec3 smooth_, vec3 V, float open, float rough, float strand, vec2 own) {
    if (dot(n, V) < 0.0) n = normalize(n - 2.0 * dot(n, V) * V);        // (seen from inside the hair: both sides are lit)
    const vec3 T = Strand(smooth_);
    n = normalize(n - T * dot(n, T) * 0.7);
    const float nv = Sat(dot(n, V)), jitter = (strand - 0.5) * 0.22;
    const vec3 t1 = normalize(T + n * (0.10 + jitter)), t2 = normalize(T + n * (-0.14 + jitter));
    const float p1 = mix(320.0, 24.0, sqrt(rough)), p2 = p1 * 0.22;
    albedo *= mix(0.78, 1.22, strand);
    const vec3 warm = albedo * inversesqrt(max(Luma(albedo), 0.02));     // the hair's colour, lighter: what has gone through a strand
    const vec3 by = Diffuse();
    const float deep = mix(open * open, open, 0.5);
    vec3 lit = K(980).xyz * Hidden(open, albedo) * (0.85 + 0.3 * nv), shine = vec3(0.0);
    for (int k = 0; k < 3; ++k) {
        const Light l = LightOf(k, own);
        const bool strongest = k == int(Of(1).z);
        // through hair light fades with the way it has gone, never at an edge
        const float reach = strongest ? mix(max(l.open, 0.12), 1.0, exp(-70.0 * max(own.y - 0.002, 0.0))) : 1.0;
        const float nl = dot(n, l.to), tl = dot(T, l.to), soft = Sat((nl + 0.45) / 1.45);
        lit += l.color * by * reach * soft * mix(1.0, sqrt(max(1.0 - tl * tl, 0.0)), 0.4) * mix(deep, 1.0, 0.35);
        const vec3 H = normalize(l.to + V);
        const float edge = Fresnel(0.046, Sat(dot(V, H))) / 0.046, front = Sat(nl * 1.4 + 0.25);
        shine += l.color * reach * front * deep * (0.045 * sqrt(p1) * min(edge, 4.0) * Ring(t1, H, p1) + 0.11 * sqrt(p2) * warm * (0.4 + strand) * Ring(t2, H, p2));     // (narrower is brighter)
        const float against = pow(Sat(dot(-V, l.to)), 4.0);
        shine += l.color * by * warm * against * (1.0 - nv) * (1.0 - nv) * (strongest ? exp(-35.0 * own.y) : open) * 0.9;
    }
    // in a room with hardly any light but the ambient, that still runs along the strands
    const vec3 room = K(980).xyz + C3(vec3(0.35)) * by;
    shine += room * deep * (0.05 + 0.35 * warm) * Ring(t2, V, 10.0) * 0.28;
    return albedo * lit + shine;
}

// ---- Cloth.  Fibres standing off it catch light that grazes: the sheen of Estevez and Kulla 2017 ("Production Friendly Microfacet Sheen
// BRDF") with Neubelt and Pettineo's visibility, over the metal and roughness every surface has; what the sheen takes the cloth loses.
vec3 Cloth(vec3 albedo, vec3 n, vec3 V, float open, vec2 rm, vec2 own) {
    const float nv = max(dot(n, V), 1e-3);
    const vec4 fuzz = Of(0);
    const vec3 sheen = pow(fuzz.rgb, vec3(1.0 / 2.2));      // (glTF's factor is linear, the game's numbers are the screen's)
    const float power = 1.0 / max(fuzz.w * fuzz.w, 0.07), graze = pow(1.0 - nv, mix(4.0, 1.5, fuzz.w));
    const float most = max(sheen.r, max(sheen.g, sheen.b));
    const vec3 f0 = mix(vec3(0.04), albedo, rm.y), by = Diffuse();
    vec3 lit = K(980).xyz * Hidden(open, albedo), shine = vec3(0.0);
    for (int k = 0; k < 3; ++k) {
        const Light l = LightOf(k, own);
        const float nl = dot(n, l.to), x = Sat((nl + 0.12) / 1.12);
        lit += l.color * by * x * mix(x, 1.0, 0.8) * mix(1.0, l.open, Smooth01(-0.05, 0.15, nl));
        if (nl <= 0.0) continue;
        const vec3 H = normalize(l.to + V);
        const float nh = Sat(dot(n, H)), vh = Sat(dot(V, H)), a = max(rm.x * rm.x, 0.002), a2 = a * a;
        const float vis = 0.5 / (nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2));
        shine += l.color * nl * l.open * Ggx(nh, rm.x) * vis * (f0 + (1.0 - f0) * pow(1.0 - vh, 5.0));
        const float charlie = (2.0 + power) * pow(max(1.0 - nh * nh, 0.0), power * 0.5) * 0.5;
        shine += l.color * nl * l.open * sheen * charlie / (4.0 * (nl + nv - nl * nv));
    }
    const vec3 room = K(980).xyz + C3(vec3(0.4)) * by;
    shine += room * open * (vec3(RoomShine(0.04, rm.x, nv)) * mix(vec3(1.0), albedo * 6.0, rm.y) + sheen * graze * 0.6);
    return albedo * lit * (1.0 - rm.y) * (1.0 - most * mix(0.15, 0.45, graze)) + shine;
}

// ---- Eyes.  The iris lies under a clear wet dome: its picture is read where the bent look meets it (blue of the map: how deep), the light
// on the dome is a sharp one of its own, and the upper lid shades what looks up.
vec3 Eye(vec3 albedo, vec3 n, vec3 dome, vec3 V, float open, float rough, vec2 own) {
    const float lid = mix(0.42, 1.0, Smooth01(0.75, 0.05, UP * v_tint.w)), nv = max(dot(dome, V), 1e-3);
    const vec3 by = Diffuse();
    vec3 lit = K(980).xyz * Hidden(open * lid, albedo), shine = vec3(0.0);
    for (int k = 0; k < 3; ++k) {
        const Light l = LightOf(k, own);
        const float x = Sat((dot(n, l.to) + 0.35) / 1.35);
        lit += l.color * by * x * mix(l.open, 1.0, 0.25) * mix(lid, 1.0, 0.3);
        const float nl = Sat(dot(dome, l.to));
        const vec3 H = normalize(l.to + V);
        shine += l.color * nl * l.open * Fresnel(0.03, Sat(dot(V, H))) * (Ggx(Sat(dot(dome, H)), rough * 0.45 + 0.03) * 0.25);
    }
    // The glint that makes an eye look alive: the figure's brightest light, drawn so far toward the camera that the dome shows it from the
    // front too (the game lights eyes by the ambient alone)
    const vec4 key = Of(6);
    if (key.w > 0.0) {
        const vec3 H = normalize(normalize(normalize(key.xyz) + 2.0 * V) + V);
        const float glint = Smooth01(0.9945, 0.9975, dot(dome, H)) + 0.15 * pow(Sat(dot(dome, H)), 160.0);
        shine += (0.5 * K(980).xyz + 0.6 * key.w) * glint * mix(lid, 1.0, 0.5);
    }
    const vec3 room = K(980).xyz + C3(vec3(0.4)) * by;
    return albedo * lit + min(shine, vec3(1.5)) + room * RoomShine(0.03, 0.12, nv) * lid * open;
}

// Where an eye's picture is read: under the dome, along the look bent by it (as water: 1.33), up to 2.5 mm deep
vec2 Under(vec2 st) {
    const float deep = texture(metal_rough, MapAt(st)).b;
    const vec3 dp1 = dFdx(v_mpos), dp2 = dFdy(v_mpos);
    const vec2 d1 = dFdx(st), d2 = dFdy(st);
    if (KindOf() != EYE || (d.mode.x & 65536) == 0 || deep < 0.02 || v_lit == 0) return st;
    const vec3 N = normalize(v_mnrm), V = normalize(K(976).xyz - v_mpos), flat_ = (V - N * dot(V, N)) / 1.33;
    const vec3 go = -flat_ / sqrt(max(1.0 - dot(flat_, flat_), 0.2)) * 0.0025 * deep;
    // go = a * dp1 + b * dp2, as near as the surface lets it
    const float aa = dot(dp1, dp1), bb = dot(dp2, dp2), ab = dot(dp1, dp2), det = aa * bb - ab * ab;
    if (det <= 1e-24) return st;
    const float ga = dot(go, dp1), gb = dot(go, dp2);
    return st + clamp((ga * bb - gb * ab) / det, -64.0, 64.0) * d1 + clamp((gb * aa - ga * ab) / det, -64.0, 64.0) * d2;
}

// map: occlusion, roughness, and the kind's own (hair: the strand; skin: thinness; cloth: metal)
vec3 Kinded(vec3 albedo, vec3 n, vec3 map) {
    const int kind = KindOf();
    const bool mapped = (d.mode.x & 65536) != 0;
    const float rough = clamp(mapped ? map.y : Of(1).x, 0.04, 1.0);
    const vec3 V = normalize(K(976).xyz - v_mpos), smooth_ = normalize(v_mnrm);
    n = dot(n, n) > 0.0 ? normalize(n) : smooth_;
    const vec2 own = OwnShadow(smooth_, kind == HAIR ? 0.008 : kind == EYE ? 0.004 : 0.009);
    vec3 c;
    if (kind == HAIR) c = Hair(albedo, n, smooth_, V, map.x, rough, mapped ? map.z : 0.5, own);
    else if (kind == SKIN) c = Skin(albedo, n, smooth_, V, map.x, rough, mapped ? map.z : 0.0, own);
    else if (kind == CLOTH) c = Cloth(albedo, n, V, map.x, vec2(rough, map.z), own);
    else c = Eye(albedo, n, smooth_, V, map.x, rough, own);
    return max(c * v_tint.rgb + albedo * v_more, vec3(0.0));
}
