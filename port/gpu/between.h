/*
 * xsg-gpu: what lies between two game pictures ([display] frame_rate,
 * port/docs/NATIVE_RENDERER.md §11).  The arithmetic only: motions between two placements, scene
 * cameras taken apart and put together, and whether two pictures belong to one shot.  engine/eg_time.cpp and native.cpp
 * (Between) draw with it.
 *
 * Matrices are the VU's: m[k] multiplies coordinate k, m[3] is where the origin goes.
 */
#ifndef XSG_GPU_BETWEEN_H
#define XSG_GPU_BETWEEN_H

#include <cstdint>

namespace xsgmid {

struct Mat { double m[4][4]; };
Mat From(const float m[4][4]);
void To(const Mat& a, float m[4][4]);
Mat Mul(const Mat& first, const Mat& then);
bool Invert(const Mat& a, Mat* out);
/* a[k] + (b[k] - a[k]) t */
float Mix(float a, float b, double t);
/* The same for a texture offset, which wraps at 1. */
float MixWrap(float a, float b, double t);

/* The way from one placement (affine) to another as one screw: a turn about an axis wherever that lies, and a shift
   along it.  So a limb stays in its joint and nothing shrinks while it turns, which it would with the matrices mixed. */
class Motion {
public:
    Motion() = default;
    /* still: how little counts as no motion at all; a scene camera, taken apart exactly, can ask for less */
    Motion(const Mat& a, const Mat& b, double still = 1e-5);
    Mat At(double t) const;
    bool Still() const { return kind_ == kStill; }
    double Turn() const { return angle_; }        // radians
    double Way() const;                           // how far the origin goes
private:
    enum { kStill, kMix, kScrew } kind_ = kStill;
    Mat a_{}, b_{};
    double angle_ = 0, axis_[3] = {}, u_[3] = {};
};

/* A scene camera (GpuNativeCamera.vp) taken apart. */
struct View {
    Mat at;                                       // camera -> world: a turn and a place
    double fx, fy, cx, cy, za, zb, s;             // clip = (fx x + cx z, fy y + cy z, za z + zb, s z)
};
bool Split(const float vp[4][4], View* v);
Mat Join(const View& v);                          // world -> clip
View Between(const View& a, const View& b, const Motion& way, double t);

}  // namespace xsgmid

#endif
