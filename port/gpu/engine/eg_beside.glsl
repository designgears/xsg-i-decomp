// Whether a triangle the VU drops (v_out) is seen in the 4:3 picture.  There the game counts on the drop (its cameras look in through a
// room's own wall: cf0351's talk with Virgil), so it goes beside 4:3 too; kept, the wall covered the room there up to a hard edge at 4:3.
// One that lies wholly beside 4:3 stays (CAMERA.md).  Its corners come from eg_part.vert: in a strip any three in a row have different
// numbers mod 3, and each corner writes its slot, (GS pixels from the middle, y, w) and 1, times how much of the corner is here.
layout(location = 13) in vec4 v_corner[3];

bool SeenIn43() {
    vec3 p[8], o[8];
    for (int k = 0; k < 3; ++k) p[k] = v_corner[k].xyz / v_corner[k].w;
    // What is left of the triangle in front of the camera inside the middle 512 pixels and the picture's height (Sutherland-Hodgman)
    const vec3 planes[5] = vec3[5](vec3(0.0, 0.0, 1.0), vec3(-1.0, 0.0, 256.0), vec3(1.0, 0.0, 256.0), vec3(0.0, -1.0, 1.0), vec3(0.0, 1.0, 1.0));
    int n = 3;
    for (int i = 0; i < 5; ++i) {
        int m = 0;
        for (int j = 0; j < n; ++j) {
            const vec3 a = p[j], b = p[j + 1 == n ? 0 : j + 1];
            const float da = dot(a, planes[i]), db = dot(b, planes[i]);
            if (da > 0.0) o[m++] = a;
            if ((da > 0.0) != (db > 0.0)) o[m++] = mix(a, b, da / (da - db));
        }
        if (m == 0) return false;
        n = m;
        p = o;
    }
    return true;
}
