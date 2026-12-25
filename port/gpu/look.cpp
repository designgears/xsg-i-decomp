/* The third-person camera in the pictures between the game's.  See look.h. */
#include "look.h"

#include "freecam_look.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xsglook {
namespace {

double Round(double a) { return std::remainder(a, 2 * 3.14159265358979323846); }   // the short way round the circle

void Place(const HudLook& l, const float point[3], double yaw, double pitch, double dist, double size, double room, float at[4][4]) {
    const float lift = std::min(xsg_look_lift(float(dist), float(size)), float(room));
    xsg_look_place(point, float(yaw), float(pitch), float(dist), lift, at);
}

/* How far from the point it wants to be in that direction, by what is there and to both sides of it (freecam.c feel()).  wall: how far
   it can be.  Along one wall what lies between the four directions around it; where they differ much one of them has something else in
   the way: the nearest direction's (the camera has a size, and keeps that far from an edge). */
double Feel(const HudLook& l, double yaw, double pitch, double* wall) {
    const double y = std::clamp(Round(yaw - l.reach_yaw) / l.step_yaw, 0.0, double(HUD_REACH_YAW - 1));
    const double p = std::clamp((pitch - l.reach_pitch) / l.step_pitch, 0.0, double(HUD_REACH_PITCH - 1));
    const int y0 = std::min(int(y), HUD_REACH_YAW - 2), p0 = std::min(int(p), HUD_REACH_PITCH - 2);
    auto at = [&](int i) { return l.reach[i][p0] + (l.reach[i][p0 + 1] - l.reach[i][p0]) * (p - p0); };
    double most = 0;
    for (const auto& r : l.reach) for (const float f : r) most = std::max<double>(most, f);
    double wants = most;
    for (int i = 0; i < HUD_REACH_YAW; ++i)
        if (const double k = std::fabs(y - i) * l.step_yaw / 0.42; k < 1) wants = std::min(wants, at(i) + (most - at(i)) * k * k * (3 - 2 * k));
    const float four[] = {l.reach[y0][p0], l.reach[y0][p0 + 1], l.reach[y0 + 1][p0], l.reach[y0 + 1][p0 + 1]};
    const auto [least, far_] = std::minmax_element(four, four + 4);
    *wall = *far_ < 1.3f * *least ? at(y0) + (at(y0 + 1) - at(y0)) * (y - y0) : l.reach[std::lround(y)][std::lround(p)];
    return wants;
}

}  // namespace

bool Find(const HudShared& hud, const float at[4][4], HudLook* out) {
    double best = 0.02;   // metres: the picture's comes out of its matrices
    bool found = false;
    const uint32_t n = __atomic_load_n(&hud.look_n, __ATOMIC_ACQUIRE);
    for (uint32_t k = 0; k < std::min<uint32_t>(n, HUD_LOOKS - 1); ++k) {
        HudLook l;
        std::memcpy(&l, &hud.look[(n - 1 - k) % HUD_LOOKS], sizeof l);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&hud.look_n, __ATOMIC_RELAXED) - (n - 1 - k) >= HUD_LOOKS) break;   // written over meanwhile
        float w[4][4];
        Place(l, l.point, l.yaw, l.pitch, l.dist, l.size, l.room, w);
        double d = 0;
        for (int c = 0; c < 3; ++c) d += std::fabs(w[3][c] - at[3][c]) + std::fabs(std::fabs(w[2][c]) - std::fabs(at[2][c]));
        if (d < best) best = d, *out = l, found = true;
    }
    return found;
}

xsgnative::Eye Between(const HudLook& a, const HudLook& b, double t, const double mouse[2], double* dist, double ms) {
    xsgnative::Eye e;
    Place(b, b.point, b.yaw, b.pitch, b.dist, b.size, b.room, e.newer);
    auto mix = [t](double x, double y) { return x + (y - x) * t; };
    float point[3];
    for (int c = 0; c < 3; ++c) point[c] = float(mix(a.point[c], b.point[c]));
    // without what the mouse did, which comes in as it is now
    const double ya = a.yaw - double(b.per[0]) * a.used[0], yb = b.yaw - double(b.per[0]) * b.used[0];
    const double pa = a.pitch - double(b.per[1]) * a.used[1], pb = b.pitch - double(b.per[1]) * b.used[1];
    double yaw = yb - Round(yb - ya) * (1 - t) + b.per[0] * mouse[0], pitch = mix(pa, pb) + b.per[1] * mouse[1];
    yaw = b.yaw + std::clamp(Round(yaw - b.yaw), double(b.yaw_lo), double(b.yaw_hi));
    pitch = std::clamp(pitch, double(b.pitch_lo), double(b.pitch_hi));
    // as near as the game's own is on its way, and as near as the direction it has by now asks for: that by and by, but for a wall
    double wall;
    const double size = mix(a.size, b.size), own = mix(a.dist, b.dist), to = std::min(own, Feel(b, yaw, pitch, &wall));
    if (*dist < 0) *dist = to;
    *dist = std::min({*dist + (to - *dist) * (1 - std::pow(0.75, std::min(ms, 100.0) / 33.3)), own, wall});
    Place(b, point, yaw, pitch, *dist, size, mix(a.room, b.room), e.now);
    e.zoom = float(std::tan(b.fov / 2) / std::tan(mix(a.fov, b.fov) / 2));
    return e;
}

}  // namespace xsglook
