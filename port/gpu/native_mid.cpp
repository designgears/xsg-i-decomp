/*
 * xsg-gpu native renderer: what lies between two game pictures.  See native_mid.h.
 */
#include "native_mid.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace xsgmid {
namespace {

double Dot(const double* a, const double* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
void Cross(const double* a, const double* b, double* o) {
    const double x = a[1] * b[2] - a[2] * b[1], y = a[2] * b[0] - a[0] * b[2], z = a[0] * b[1] - a[1] * b[0];
    o[0] = x, o[1] = y, o[2] = z;
}
/* A placement's inverse. */
bool InvertAffine(const Mat& a, Mat* out) {
    const auto& m = a.m;
    double c[3][3];
    for (int k = 0; k < 3; ++k) Cross(m[(k + 1) % 3], m[(k + 2) % 3], c[k]);
    const double det = Dot(m[0], c[0]);
    double big = 0;
    for (int k = 0; k < 3; ++k) big = std::max(big, Dot(m[k], m[k]));
    if (!(std::fabs(det) > 1e-9 * big * std::sqrt(big)) || !std::isfinite(det)) return false;
    Mat r = {};
    for (int k = 0; k < 3; ++k)
        for (int i = 0; i < 3; ++i) r.m[k][i] = c[i][k] / det;
    for (int i = 0; i < 3; ++i) r.m[3][i] = -(m[3][0] * r.m[0][i] + m[3][1] * r.m[1][i] + m[3][2] * r.m[2][i]);
    r.m[3][3] = 1;
    *out = r;
    return true;
}
/* The turn by `angle` about `n`, as the matrix of a placement at the origin. */
Mat Turned(const double n[3], double angle) {
    const double c = std::cos(angle), s = std::sin(angle), k = 1 - c;
    Mat r = {};
    for (int j = 0; j < 3; ++j)
        for (int i = 0; i < 3; ++i) r.m[j][i] = n[i] * n[j] * k + (i == j ? c : 0);
    r.m[0][1] += n[2] * s, r.m[1][0] -= n[2] * s;
    r.m[1][2] += n[0] * s, r.m[2][1] -= n[0] * s;
    r.m[2][0] += n[1] * s, r.m[0][2] -= n[1] * s;
    r.m[3][3] = 1;
    return r;
}

}  // namespace

Mat From(const float m[4][4]) {
    Mat r;
    for (int k = 0; k < 4; ++k)
        for (int i = 0; i < 4; ++i) r.m[k][i] = m[k][i];
    return r;
}
void To(const Mat& a, float m[4][4]) {
    for (int k = 0; k < 4; ++k)
        for (int i = 0; i < 4; ++i) m[k][i] = float(a.m[k][i]);
}
Mat Mul(const Mat& f, const Mat& t) {
    Mat r;
    for (int k = 0; k < 4; ++k)
        for (int i = 0; i < 4; ++i)
            r.m[k][i] = f.m[k][0] * t.m[0][i] + f.m[k][1] * t.m[1][i] + f.m[k][2] * t.m[2][i] + f.m[k][3] * t.m[3][i];
    return r;
}
bool Invert(const Mat& a, Mat* out) {
    double w[4][8];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 8; ++c) w[r][c] = c < 4 ? a.m[r][c] : c - 4 == r ? 1.0 : 0.0;
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int r = c + 1; r < 4; ++r) if (std::fabs(w[r][c]) > std::fabs(w[p][c])) p = r;
        if (!(std::fabs(w[p][c]) > 1e-20)) return false;
        for (int k = 0; k < 8 && p != c; ++k) std::swap(w[c][k], w[p][k]);
        const double d = w[c][c];
        for (double& x : w[c]) x /= d;
        for (int r = 0; r < 4; ++r) {
            const double f = w[r][c];
            for (int k = 0; k < 8 && r != c; ++k) w[r][k] -= f * w[c][k];
        }
    }
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) out->m[r][c] = w[r][c + 4];
    return true;
}
float Mix(float a, float b, double t) { return a == b ? b : float(a + (double(b) - a) * t); }
float MixWrap(float a, float b, double t) {
    double d = double(b) - a;
    if (std::fabs(d) > 0.5 && std::fabs(d) < 1e6) d -= std::nearbyint(d);
    return a == b ? b : float(b - d * (1 - t));
}

Motion::Motion(const Mat& a, const Mat& b, double still) : a_(a), b_(b) {
    double most = 0, size = 0;
    for (int k = 0; k < 4; ++k)
        for (int i = 0; i < 3; ++i) {
            most = std::max(most, std::fabs(a.m[k][i] - b.m[k][i]) / (k == 3 ? 100 : 1));
            if (k < 3) size = std::max(size, std::fabs(b.m[k][i]));
        }
    if (most <= still * std::max(size, 1e-6)) return;   // (a matrix taken out of its product with the camera is no more exact)
    kind_ = kMix;
    Mat inv;
    if (!InvertAffine(a, &inv)) return;
    const Mat d = Mul(inv, b);   // the way itself, in the world
    for (int k = 0; k < 3; ++k)
        for (int j = k; j < 3; ++j)
            if (!(std::fabs(Dot(d.m[k], d.m[j]) - (k == j ? 1 : 0)) < 0.02)) return;   // it grows, or folds
    const double c = std::clamp((d.m[0][0] + d.m[1][1] + d.m[2][2] - 1) / 2, -1.0, 1.0);
    double n[3] = {d.m[1][2] - d.m[2][1], d.m[2][0] - d.m[0][2], d.m[0][1] - d.m[1][0]};
    const double l = std::sqrt(Dot(n, n));
    angle_ = std::atan2(l / 2, c);
    if (angle_ < 0.01 || l < 1e-3) return;   // (hardly a turn; or by half of one, about no axis that could be told)
    for (int i = 0; i < 3; ++i) axis_[i] = n[i] / l;
    // the logarithm's shift: V(angle)^-1 of the way's
    double nt[3], nnt[3];
    Cross(axis_, d.m[3], nt);
    Cross(axis_, nt, nnt);
    const double half = angle_ / 2, f = 1 - half / std::tan(half);
    for (int i = 0; i < 3; ++i) u_[i] = d.m[3][i] - half * nt[i] + f * nnt[i];
    kind_ = kScrew;
}

double Motion::Way() const {
    double s = 0;
    for (int i = 0; i < 3; ++i) s += (b_.m[3][i] - a_.m[3][i]) * (b_.m[3][i] - a_.m[3][i]);
    return std::sqrt(s);
}

Mat Motion::At(double t) const {
    if (kind_ == kStill) return b_;
    if (kind_ == kMix) {
        Mat r;
        for (int k = 0; k < 4; ++k)
            for (int i = 0; i < 4; ++i) r.m[k][i] = a_.m[k][i] + (b_.m[k][i] - a_.m[k][i]) * t;
        return r;
    }
    const double phi = angle_ * t;
    Mat d = Turned(axis_, phi);
    double nu[3], nnu[3];
    Cross(axis_, u_, nu);
    Cross(axis_, nu, nnu);
    const double p = phi > 1e-9 || phi < -1e-9 ? (1 - std::cos(phi)) / phi : 0, q = phi > 1e-9 || phi < -1e-9 ? 1 - std::sin(phi) / phi : 0;
    for (int i = 0; i < 3; ++i) d.m[3][i] = t * (u_[i] + p * nu[i] + q * nnu[i]);
    return Mul(a_, d);
}

bool Split(const float vp[4][4], View* v) {
    double col[4][4];   // clip x, y, z, w: the world's three axes, then what the origin has
    for (int c = 0; c < 4; ++c)
        for (int k = 0; k < 4; ++k) col[c][k] = vp[k][c];
    double z[3], x[3], y[3];
    v->s = std::sqrt(Dot(col[3], col[3]));
    if (!(v->s > 1e-12)) return false;   // no perspective
    for (int i = 0; i < 3; ++i) z[i] = col[3][i] / v->s;
    v->cx = Dot(col[0], z);
    v->cy = Dot(col[1], z);
    v->za = Dot(col[2], z);
    for (int i = 0; i < 3; ++i) x[i] = col[0][i] - v->cx * z[i], y[i] = col[1][i] - v->cy * z[i];
    v->fx = std::sqrt(Dot(x, x));
    v->fy = std::sqrt(Dot(y, y));
    if (!(v->fx > 1e-12) || !(v->fy > 1e-12)) return false;
    for (int i = 0; i < 3; ++i) x[i] /= v->fx, y[i] /= v->fy;
    if (std::fabs(Dot(x, y)) > 1e-3) return false;
    const double tz = col[3][3] / v->s, tx = (col[0][3] - v->cx * tz) / v->fx, ty = (col[1][3] - v->cy * tz) / v->fy;
    v->zb = col[2][3] - v->za * tz;
    v->at = {};
    for (int i = 0; i < 3; ++i) {
        v->at.m[0][i] = x[i], v->at.m[1][i] = y[i], v->at.m[2][i] = z[i];
        v->at.m[3][i] = -(tx * x[i] + ty * y[i] + tz * z[i]);
    }
    v->at.m[3][3] = 1;
    return true;
}

Mat Join(const View& v) {
    Mat in;
    if (!InvertAffine(v.at, &in)) return v.at;
    Mat lens = {};
    lens.m[0][0] = v.fx;
    lens.m[1][1] = v.fy;
    lens.m[2][0] = v.cx, lens.m[2][1] = v.cy, lens.m[2][2] = v.za, lens.m[2][3] = v.s;
    lens.m[3][2] = v.zb;
    return Mul(in, lens);
}

View Between(const View& a, const View& b, const Motion& way, double t) {
    View v = b;
    v.at = way.At(t);
    v.fx += (a.fx - b.fx) * (1 - t);
    v.fy += (a.fy - b.fy) * (1 - t);
    v.cx += (a.cx - b.cx) * (1 - t);
    v.cy += (a.cy - b.cy) * (1 - t);
    return v;
}

}  // namespace xsgmid
