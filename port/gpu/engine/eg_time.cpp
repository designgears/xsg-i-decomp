/* What is to be drawn at a moment, between the game's steps.  See eg_time.h. */
#include "eg_time.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_map>

#include "../look.h"
#include "../menu/cfg.h"
#include "command_buffer.hpp"
#include "device.hpp"

namespace eg {
namespace {

using xsgmid::Mat;
using xsgmid::Motion;

constexpr uint32_t kM = 962 - EG_CONST_QW0;     /* model -> clip in EgPart.q */
constexpr double kHuge = 1e12;                  /* a bone the game hides is parked at the largest float */

Mat Clip(const EgPart& p) { return xsgmid::From(reinterpret_cast<const float (&)[4][4]>(p.q[kM])); }
void Point(const Mat& m, const double p[3], double o[3]) {
    for (int c = 0; c < 3; ++c) o[c] = p[0] * m.m[0][c] + p[1] * m.m[1][c] + p[2] * m.m[2][c] + m.m[3][c];
}
constexpr double kLeaderMs = 50, kOtherMs = 150;     /* how long a wrong forecast takes to be put right: her and the camera, all else */
constexpr double kCamStill = 1e-9;     /* the camera is taken apart exactly: a slow drift of a millimetre a step is still a motion */
const Mat kNothing = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
/* 1 at the start, 0 at the end, without a jerk at either */
double Left(double t) { return t <= 0 ? 1 : t >= 1 ? 0 : 1 - t * t * (3 - 2 * t); }
Mat Matrix(const float* p) {
    Mat m = xsgmid::From(reinterpret_cast<const float (&)[4][4]>(*p));
    for (int r = 0; r < 4; ++r) m.m[r][3] = r == 3;
    return m;
}
bool Wild(const float* p) {
    bool w = false;
    for (int n = 0; n < 16; ++n) w |= !(std::fabs(p[n]) < kHuge);
    return w;
}
/* from -> to as a matrix that comes before `to`; false: there is next to nothing between them, or nothing that could be told */
bool Offset(const Mat& from, const Mat& to, Mat* off) {
    double most = 0;
    for (int k = 0; k < 4; ++k)
        for (int i = 0; i < 3; ++i) most = std::max(most, std::fabs(from.m[k][i] - to.m[k][i]));
    Mat inv;
    if (!(most > 2e-4) || !(most < 4) || !xsgmid::Invert(to, &inv)) return false;
    *off = xsgmid::Mul(from, inv);
    return true;
}
/* by how much y is turned against x: the axis that turns most, their sizes aside */
double Turned(const float (&x)[4][4], const float (&y)[4][4]) {
    double most = 0;
    for (int r = 0; r < 3; ++r) {
        double d = 0, lx = 0, ly = 0;
        for (int c = 0; c < 3; ++c) d += double(x[r][c]) * y[r][c], lx += double(x[r][c]) * x[r][c], ly += double(y[r][c]) * y[r][c];
        most = std::max(most, std::acos(std::clamp(d / std::sqrt(lx * ly + 1e-30), -1.0, 1.0)));
    }
    return most;
}
double Apart(const double* a, const double* b) { return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); }

/* How far what is seen goes on the screen from `older` to `newer` (world -> clip): points before the camera `v`, near and far, in pixels of 448 lines */
double Moved(const xsgmid::View& v, const Mat& older, const Mat& newer, const EgCamera& at) {
    std::vector<double> ways;
    for (const double z : {3.0, 8.0, 25.0})
        for (const double x : {-0.5, 0.0, 0.5}) {
            const double view[3] = {x * z * 256 / at.scale[0] * v.s / v.fx, 0, z};
            double world[3], p[2][3];
            Point(v.at, view, world);
            bool seen = true;
            for (int k = 0; k < 2; ++k) {
                const Mat& m = k ? newer : older;
                double q[4];
                for (int i = 0; i < 4; ++i) q[i] = world[0] * m.m[0][i] + world[1] * m.m[1][i] + world[2] * m.m[2][i] + m.m[3][i];
                seen &= q[3] > 1e-6;
                p[k][0] = q[0] / q[3] * at.scale[0], p[k][1] = q[1] / q[3] * at.scale[1], p[k][2] = 0;
            }
            ways.push_back(seen ? Apart(p[0], p[1]) : 512);
        }
    std::nth_element(ways.begin(), ways.begin() + 4, ways.end());
    return ways[4];
}

/* A frame's cameras in the order they come up, and which one each part has (-1: none, or a projection of the model's own) */
void CamerasOf(const Step& s, std::vector<const EgCamera*>& cams, std::vector<int>& of) {
    of.assign(s.f.parts.size(), -1);
    for (size_t i = 0; i < of.size(); ++i) {
        const EgPart& p = s.f.parts[i].p;
        if (p.status & 0x8000) continue;
        const EgCamera* const c = &s.cams[p.camera & 63];
        size_t k = 0;
        while (k < cams.size() && cams[k] != c && std::memcmp(cams[k]->vp, c->vp, sizeof c->vp)) ++k;
        if (k == cams.size()) cams.push_back(c);
        of[i] = int(k);
    }
}

/* A part's blend that differs between two steps in its fixed alpha alone (ALPHA_1, ALPHA_2: FIX at bit 32): an effect that fades in or out
   by one value a step, which goes over as the prims' tints do */
constexpr uint32_t kAlpha1 = 0x42, kAlpha2 = 0x43;
constexpr uint64_t kFix = 0xffull << 32;
bool Fades(const Regs& a, const Regs& b) {
    for (const uint32_t r : {kAlpha1, kAlpha2})
        if (a.r[r] != b.r[r] && !((a.r[r] ^ b.r[r]) & ~kFix)) return true;
    return false;
}

/* The constants between two steps that are no matrices (VU1_PROGRAMS.md, section 2) */
void Constants(const EgPart& a, const EgPart& b, double t, EgPart& o) {
    auto mix = [&](uint32_t qw, int from, int to) {
        const float *x = a.q[qw - EG_CONST_QW0], *y = b.q[qw - EG_CONST_QW0];
        for (int l = from; l < to; ++l) o.q[qw - EG_CONST_QW0][l] = std::isfinite(x[l]) && std::isfinite(y[l]) ? xsgmid::Mix(x[l], y[l], t) : y[l];
    };
    for (uint32_t q = 968; q <= 971; ++q) mix(q, 0, 4);         // colour, environment, shine, scale
    for (int l = 0; l < 2; ++l) o.q[972 - EG_CONST_QW0][l] = xsgmid::MixWrap(a.q[972 - EG_CONST_QW0][l], b.q[972 - EG_CONST_QW0][l], t);
    for (uint32_t q = 973; q <= 976; ++q) mix(q, 0, 4);         // light directions, the camera's place
    for (uint32_t q = 977; q <= 980; ++q) mix(q, 0, 4);         // light colours
    for (uint32_t q = 1004; q <= 1007; ++q) mix(q, 0, 4);       // environment's turn, fog
    mix(1008, 1, 2);
    mix(1017, 2, 3);
    uint32_t x, y;                                              // the fog of a whole figure, an integer
    std::memcpy(&x, &a.q[998 - EG_CONST_QW0][3], 4), std::memcpy(&y, &b.q[998 - EG_CONST_QW0][3], 4);
    if (x != y && (x | y) < 0x10000) {
        y = uint32_t(std::lround(x + (double(y) - x) * t));
        std::memcpy(&o.q[998 - EG_CONST_QW0][3], &y, 4);
    }
}

/* The third-person camera at `s` between steps a and b, or from b on */
xsglook::Eye EyeAt(const StepRef& a, const StepRef& b, double s, const double* mouse, double* distance, double ms) {
    if (s <= 1) return xsglook::Between(a->look, b->look, s, mouse, distance, ms);
    double same = b->look.dist;
    xsglook::Eye e = xsglook::Between(b->look, b->look_next, s - 1, mouse, distance, ms);
    std::memcpy(e.newer, xsglook::Between(b->look, b->look, 1, mouse, &same, 0).newer, sizeof e.newer);
    return e;
}

}  // namespace

/* ---- The way from one step to the next ----------------------------------------------------------------- */

void Way::Cameras(std::vector<int>& of_a, std::vector<int>& of_b) {
    std::vector<const EgCamera*> ca, cb;
    CamerasOf(*a, ca, of_a);
    CamerasOf(*b, cb, of_b);
    // each camera's older self is the one with its number, the order they were set in
    std::vector<int> as(ca.size(), -1);
    for (size_t k = 0; k < cb.size() && !ca.empty(); ++k) {
        Cam c;
        const size_t o = std::min(k, ca.size() - 1);
        if (!xsgmid::Split(cb[k]->vp, &c.b) || !xsgmid::Split(ca[o]->vp, &c.a) || !xsgmid::Invert(xsgmid::From(cb[k]->vp), &c.unseen_b) ||
            !xsgmid::Invert(xsgmid::From(ca[o]->vp), &c.unseen_a)) {
            cut_ = "a camera that cannot be taken apart";
            return;
        }
        c.way = Motion(c.a.at, c.b.at, kCamStill);
        c.eb = cb[k];
        if (as[o] < 0) as[o] = int(k);
        cams_.push_back(c);
    }
    if (cams_.empty()) { cut_ = "no camera"; return; }
    for (int& c : of_a) c = c < 0 ? -1 : as[size_t(c)];
    for (int c : of_b) if (c >= 0) cams_[size_t(c)].parts++;
    main_ = int(std::max_element(cams_.begin(), cams_.end(), [](const Cam& x, const Cam& y) { return x.parts < y.parts; }) - cams_.begin());

    // (figures and rooms may be drawn with cameras of their own that stand where the main one does)
    for (Cam& c : cams_) {
        const Mat &x = c.b.at, &y = cams_[size_t(main_)].b.at;
        c.follows = Apart(x.m[3], y.m[3]) < 0.01 && Apart(x.m[2], y.m[2]) < 0.01 && Apart(x.m[1], y.m[1]) < 0.01;
    }

    cam_a_ = ca[std::min(size_t(main_), ca.size() - 1)], cam_b_ = cb[size_t(main_)];
    shift_ = Moved(cams_[size_t(main_)].b, xsgmid::From(cam_a_->vp), xsgmid::From(cam_b_->vp), *cam_b_);
}

/* Which part is which: the same actor's, the same block; of several the nearest. */
void Way::Match(const std::vector<int>& of_a, const std::vector<int>& of_b) {
    const auto &pa = a->f.parts, &pb = b->f.parts;
    auto key = [](const EgPart& p) { return uint64_t(p.slot) << 32 ^ p.mesh; };
    std::unordered_map<uint64_t, std::vector<uint32_t>> have;
    std::vector<Mat> wa(pa.size());
    for (uint32_t i = 0; i < pa.size(); ++i) {
        wa[i] = Clip(pa[i].p);
        if (of_a[i] >= 0) wa[i] = xsgmid::Mul(wa[i], cams_[size_t(of_a[i])].unseen_a);
        have[key(pa[i].p)].push_back(i);
    }
    const double moved = cams_[size_t(main_)].way.Way();
    tracks_.resize(pb.size());
    b->went.assign(pb.size(), -1);
    uint32_t matched = 0;
    for (uint32_t i = 0; i < pb.size(); ++i) {
        const EgPart& p = pb[i].p;
        Track& k = tracks_[i];
        k.cam = of_b[i];
        const Cam& c = cams_[size_t(std::max(k.cam, 0))];
        const Mat w = k.cam < 0 ? Clip(p) : xsgmid::Mul(Clip(p), c.unseen_b);
        k.way = Motion(w, w);
        // (where the camera is, in the model's space: the programs turn things to it, and leave out what faces away)
        const double eye[3] = {p.q[976 - EG_CONST_QW0][0], p.q[976 - EG_CONST_QW0][1], p.q[976 - EG_CONST_QW0][2]};
        double world[3];
        Point(w, eye, world);
        k.eye = k.cam >= 0 && Apart(world, c.b.at.m[3]) < 0.01 * (1 + std::fabs(world[0]) + std::fabs(world[1]) + std::fabs(world[2]));

        const auto it = have.find(key(p));
        if (it == have.end()) continue;
        double best = 1e30;
        size_t at = 0;
        for (size_t n = 0; n < it->second.size(); ++n) {
            const uint32_t o = it->second[n];
            if (o == ~0u || of_a[o] != k.cam || pa[o].p.joints != p.joints) continue;
            if (const double d = Apart(wa[o].m[3], w.m[3]); d < best) best = d, at = n;
        }
        if (best >= 1e30) continue;
        const uint32_t o = it->second[at];
        matched++;
        // Somewhere else, not on its way: it would have come most of the way to the camera while that did not, or it was hardly moving before.
        const double far_ = Apart(c.b.at.m[3], w.m[3]), before = a->went.size() > o ? a->went[o] : -1;
        if (k.cam < 0) k.flat = true;
        else if ((best > 0.7 * far_ && best > 3 * moved + 1) || (best > 0.8 && best > 4 * std::max(before, 0.05) && best > 3 * moved)) continue;
        it->second[at] = ~0u;
        k.old = int32_t(o);
        if (Fades(pa[o].regs, pb[i].regs)) fades_.push_back({i, o});
        b->went[i] = float(best);
        k.way = Motion(wa[o], w);
        if (p.status & 1) k.place = Motion(xsgmid::From(pa[o].p.place), xsgmid::From(p.place));
        const float *const ja = a->f.joints.data() + size_t(pa[o].joint_at) * 16, *const jb = b->f.joints.data() + size_t(pb[i].joint_at) * 16;
        for (uint32_t j = 0; j < p.joints; ++j) {
            const float *const x = ja + 16 * j, *const y = jb + 16 * j;
            if (!std::memcmp(x, y, 64)) continue;
            Joint g = {(pb[i].joint_at + j) * 16, Wild(x) || Wild(y), x, y, {}};
            if (!g.wild) g.way = Motion(Matrix(x), Matrix(y));
            joints_.push_back(g);
        }
    }
    if (matched * 2 < std::min(pa.size(), pb.size())) cut_ = "other things";
}

/* Where the parts will be in the step after b: the figures as the game says, the room's moving things on by as much as they went last. */
void Way::Known() {
    for (Cam& c : cams_)
        for (const EgView& v : b->views)
            if (!std::memcmp(v.now, c.eb->vp, sizeof v.now) && xsgmid::Split(v.next, &c.next)) {
                c.onward = Motion(c.b.at, c.next.at, kCamStill), c.on = true;
                break;
            }
    // a cut inside the camera's curve: then the newer step is shown until the one after it is there
    const Cam& m = cams_[size_t(main_)];
    if (m.on && (Moved(m.next, xsgmid::From(cam_b_->vp), xsgmid::Join(m.next), *cam_b_) > 12 + 3 * shift_ || std::fabs(std::log(m.next.fx / m.b.fx)) > 0.15)) stops_ = true;
    const auto& pb = b->f.parts;
    for (uint32_t i = 0; i < pb.size(); ++i) {
        const EgPart& p = pb[i].p;
        Track& k = tracks_[i];
        if (!p.slot) { k.on = k.old >= 0 && k.cam >= 0 ? 2 : 0; continue; }
        const Mesh* const mesh = k.cam >= 0 && !Doubted(p.slot) ? MeshOf(p.mesh) : nullptr;
        if (!mesh || !p.joints) continue;
        const Next* n = nullptr;            // the model its block lies in: the nearest before it
        for (const Next& x : b->next)
            if (x.h.slot == p.slot && x.h.model <= mesh->head.address && (!n || x.h.model > n->h.model)) n = &x;
        if (!n) continue;
        const float* const now = b->f.joints.data() + size_t(pb[i].joint_at) * 16;
        auto id = [&](uint32_t j) { uint16_t v; std::memcpy(&v, mesh->head.block + 0x30 + 2 * j, 2); return uint32_t(v) - 1; };
        bool all = !Wild(now);
        for (uint32_t j = 0; j < p.joints; ++j) all = all && id(j) < n->h.n;
        if (!all || Wild(&n->matrices[id(0) * 16])) continue;
        // it is seen by its first matrix, then the figure's place (nmlPacketAddParts): both one step on
        Mat first, place;
        if (!xsgmid::Invert(Matrix(now), &first) || !xsgmid::Invert(Matrix(n->h.now[0]), &place)) continue;
        const Mat w = xsgmid::Mul(Clip(p), cams_[size_t(k.cam)].unseen_b);
        const Mat to = xsgmid::Mul(xsgmid::Mul(Matrix(&n->matrices[id(0) * 16]), xsgmid::Mul(first, w)), xsgmid::Mul(place, Matrix(n->h.next[0])));
        k.on = 1;
        k.onward = Motion(w, to);
        for (uint32_t j = 0; j < p.joints; ++j) {
            const float *const x = now + 16 * j, *const y = &n->matrices[id(j) * 16];
            if (!std::memcmp(x, y, 64)) continue;
            Onward g = {(pb[i].joint_at + j) * 16, Wild(x) || Wild(y), x, y, {}, p.slot};
            if (!g.wild) g.way = Motion(Matrix(x), Matrix(y));
            onward_.push_back(g);
        }
    }
}

/* The figures whose forecast is not to be believed: it was wrong (Step.doubted), or it turns them at once by far more than they turned in the
   step before (the player's when the stick turns her aside, as it may) */
void Way::Doubt() {
    doubted_ = b->doubted;
    for (const Next& n : b->next) {
        if (n.h.slot - 1 >= 64 || n.h.leader == 2) continue;
        double last = 0;
        for (const Next& o : a->next) if (o.h.slot == n.h.slot && o.h.model == n.h.model) last = Turned(o.h.now, n.h.now);
        const double turn = Turned(n.h.now, n.h.next);
        if (turn > 0.35 && turn > 2 * last + 0.15) doubted_ |= 1ull << (n.h.slot - 1);
    }
}

/* The figures by their first part that has a place */
void Way::Figures() {
    for (uint32_t i = 0; i < b->f.parts.size(); ++i) {
        const EgPart& p = b->f.parts[i].p;
        Track& k = tracks_[i];
        if (!p.slot || !(p.status & 1) || k.cam < 0) continue;
        for (size_t f = 0; f < figures_.size(); ++f) if (figures_[f].slot == p.slot) k.figure = int(f);
        if (k.figure >= 0) continue;
        k.figure = int(figures_.size());
        Figure g = {p.slot, i, xsgmid::From(p.place), {}, kNothing, {}, {}, {}, float(kOtherMs), false, false};
        g.now = g.b;
        g.way = k.old >= 0 ? k.place : Motion(g.b, g.b);
        for (const Next& n : b->knows || b->s.looks ? b->next : std::vector<Next>()) {         // (the first of a slot is the figure itself, the others are fastened to it)
            if (n.h.slot != p.slot) continue;
            if (n.h.leader) g.ms = float(kLeaderMs);
            Mat inv;
            if (Doubted(p.slot) || !xsgmid::Invert(Matrix(n.h.now[0]), &inv)) break;
            g.onward = Motion(g.b, xsgmid::Mul(g.b, xsgmid::Mul(inv, Matrix(n.h.next[0]))));
            g.on = true;
            break;
        }
        figures_.push_back(g);
    }
}

void Way::Viewer(double at[4]) const {
    const Mat& m = cams_[size_t(main_)].now;
    std::copy_n(m.m[3], 3, at), at[3] = std::atan2(m.m[2][0], m.m[2][2]);
}

void Way::Leader(double at[4]) const {
    for (const Figure& g : figures_)
        if (g.ms == float(kLeaderMs)) std::copy_n(g.now.m[3], 3, at), at[3] = std::atan2(g.now.m[2][0], g.now.m[2][2]);
}

void Way::Carry(const Way& was, double t, int64_t ns) {
    offs_.clear(), cam_offs_ = false;
    Put(t, nullptr, ns);
    Mat off;
    if (Offset(was.cams_[size_t(was.main_)].now, cams_[size_t(main_)].now, &off)) cam_offs_ = true, cam_off_ = Motion(off, kNothing);
    for (uint32_t i = 0; i < b->f.parts.size(); ++i) {
        const Track& k = tracks_[i];
        // (the parts of the way before are numbered as its newer step's, which is our older one)
        if (k.old < 0 || k.cam < 0 || size_t(k.old) >= was.b->f.parts.size() || was.b != a) continue;
        const EgPart& p = b->f.parts[i].p;
        tracks_[i].off = -1;
        bool leader = false;
        for (const Next& n : b->next) leader |= n.h.leader && n.h.slot == p.slot;
        const float ms = float(leader ? kLeaderMs : kOtherMs);
        Mat off;
        if (Offset(was.tracks_[size_t(k.old)].now, k.now, &off)) tracks_[i].off = int(offs_.size()), offs_.push_back({i, false, ms, Motion(off, kNothing)});
        if (was.b->f.parts[size_t(k.old)].p.joints != p.joints) continue;
        const float *const x = was.now_.joints.data() + size_t(was.b->f.parts[size_t(k.old)].joint_at) * 16, *const y = now_.joints.data() + size_t(b->f.parts[i].joint_at) * 16;
        for (uint32_t j = 0; j < p.joints; ++j)
            if (std::memcmp(x + 16 * j, y + 16 * j, 64) && !Wild(x + 16 * j) && !Wild(y + 16 * j) && Offset(Matrix(x + 16 * j), Matrix(y + 16 * j), &off))
                offs_.push_back({(b->f.parts[i].joint_at + j) * 16, true, ms, Motion(off, kNothing)});
    }
    for (Figure& g : figures_)
        for (const Figure& o : was.figures_) {
            Mat off;
            if (o.slot == g.slot && Offset(o.now, g.now, &off)) g.offs = true, g.off = Motion(off, kNothing);
        }
    off_at_ = ns;
}

/* What only the older step has: put behind what it came after there. */
void Way::Alone(const std::vector<int>& of_a) {
    std::vector<int32_t> newer(a->f.parts.size(), -1);
    for (size_t i = 0; i < tracks_.size(); ++i) if (tracks_[i].old >= 0) newer[size_t(tracks_[i].old)] = int32_t(i);
    std::vector<std::vector<uint32_t>> behind(b->f.parts.size() + 1);
    size_t last = 0;                // 0: before everything, else the newer part's number + 1
    for (const Item& i : a->f.items) {
        if (i.kind != Item::kPart) continue;
        if (newer[i.index] >= 0) { last = size_t(newer[i.index]) + 1; continue; }
        const Part& p = a->f.parts[i.index];
        const int cam = of_a[i.index];
        if (cam < 0) continue;
        behind[last].push_back(uint32_t(now_.parts.size()));
        Track k;
        k.cam = cam;
        k.lone_a = true;
        const Mat w = xsgmid::Mul(Clip(p.p), cams_[size_t(cam)].unseen_a);
        k.way = Motion(w, w);
        tracks_.push_back(k);
        now_.parts.push_back(p);
        for (size_t n = 0; n < b->f.parts.size(); ++n)
            if (tracks_[n].cam == cam) { now_.parts.back().p.camera = b->f.parts[n].p.camera; break; }
        now_.parts.back().joint_at = uint32_t(now_.joints.size() / 16);
        const float* const j = a->f.joints.data() + size_t(p.joint_at) * 16;
        now_.joints.insert(now_.joints.end(), j, j + size_t(p.p.joints) * 16);
    }
    items_[0] = b->f.items;
    for (int all = 0; all < 2; ++all) {
        auto add = [&](size_t at) {
            for (const uint32_t n : behind[at]) if (all || !now_.parts[n].p.slot) items_[1 + all].push_back({Item::kPart, n});
        };
        add(0);
        for (const Item& i : b->f.items) {
            items_[1 + all].push_back(i);
            if (i.kind == Item::kPart) add(size_t(i.index) + 1);
        }
    }
}

/* Where in the world a prim's vertices are (in b).  False: it is no such prim, it lies on the screen. */
bool Way::Unseen(const Step& s, const Prim& p, const EgCamera& cam, const xsgmid::View& v, std::vector<Corner>& to) const {
    if (p.copy || (p.source >= 0 && !p.own) || !Bits(p.s.test, 16, 1) || Bits(p.s.test, 17, 2) < 2) return false;
    const double ofx = Bits(p.s.xyoffset, 0, 16) / 16.0, ofy = Bits(p.s.xyoffset, 32, 16) / 16.0;
    const PrimVertex* const q = s.f.prim_vertices.data() + p.first;
    to.resize(p.n);
    float zlo = 2, zhi = -1;
    for (uint32_t i = 0; i < p.n; ++i) {
        const double z = (double(q[i].z) * 16777216.0 - cam.offset[2]) / cam.scale[2];
        const double d = v.zb / (v.s * z - v.za), w = v.s * d;      // how far before the camera
        if (!(d > 1e-3 && d < 1e5)) return false;
        const double at[3] = {((q[i].x + ofx - cam.offset[0]) / cam.scale[0] * w - v.cx * d) / v.fx, ((q[i].y + ofy - cam.offset[1]) / cam.scale[1] * w - v.cy * d) / v.fy, d};
        Point(v.at, at, to[i].b);
        to[i].w = w;
        zlo = std::min(zlo, q[i].z), zhi = std::max(zhi, q[i].z);
    }
    return p.n && zlo > 0 && zhi < 1;
}

/* The sprites of an effect in a and in b: which vertex of a's each of b's was, ~0u none (a new sprite).  The game draws its particles in
   the order of their places in the line's list (sefDrawParticleList), where each keeps its place while it lives and a new one takes a free
   one: those in both steps come in the same order, the new and the gone ones between them.  A sprite (triangles that share sides) goes
   with one of the same shape and about its size that lies nearer than that size to where the effect as a whole went (the middle of what
   went, found with a looser reach first); the rest stand.  False: none went with any. */
bool Way::Pieces(const PrimVertex* u, const Corner* there, uint32_t un, const PrimVertex* v, const Corner* here, uint32_t vn, uint32_t* from) {
    struct Sprite { uint32_t first, n; double c[3], size; };
    auto sprites = [](const PrimVertex* p, const Corner* w, uint32_t n) {
        auto same = [](const PrimVertex& x, const PrimVertex& y) { return x.x == y.x && x.y == y.y && x.z == y.z; };
        std::vector<Sprite> out;
        for (uint32_t t = 0; t + 3 <= n; t += 3) {
            int shared = 0;
            for (uint32_t i = 0; t && i < 3; ++i)
                for (uint32_t j = t - 3; j < t; ++j) shared += same(p[t + i], p[j]);
            if (shared >= 2) out.back().n += 3;
            else out.push_back({t, 3, {0, 0, 0}, 0});
        }
        for (Sprite& s : out) {
            for (uint32_t i = 0; i < s.n; ++i)
                for (int l = 0; l < 3; ++l) s.c[l] += w[s.first + i].b[l] / s.n;
            for (uint32_t i = 0; i < s.n; ++i) s.size = std::max(s.size, 2 * Apart(s.c, w[s.first + i].b));
        }
        return out;
    };
    std::fill_n(from, vn, ~0u);
    const std::vector<Sprite> sa = sprites(u, there, un), sb = sprites(v, here, vn);
    const size_t m = sa.size(), n = sb.size(), w = n + 1;
    if (!m || !n || m * n > 1u << 16) return false;
    double drift[3] = {0, 0, 0};
    std::vector<double> d((m + 1) * w);
    std::vector<std::array<double, 3>> went;
    bool any = false;
    for (const double reach : {2.0, 1.0}) {
        auto cost = [&](size_t i, size_t j) {       // 2 or more: not the same one (as much as leaving both out)
            const Sprite &x = sa[i], &y = sb[j];
            if (x.n != y.n || !(x.size > 0) || !(y.size > 0) || x.size > 2 * y.size || y.size > 2 * x.size) return 2.0;
            const double e[3] = {x.c[0] + drift[0], x.c[1] + drift[1], x.c[2] + drift[2]}, r = Apart(e, y.c) / y.size;
            return r < reach ? r / reach : 2.0;
        };
        for (size_t i = 0; i <= m; ++i) d[i * w] = double(i);
        for (size_t j = 0; j <= n; ++j) d[j] = double(j);
        for (size_t i = 1; i <= m; ++i)
            for (size_t j = 1; j <= n; ++j) d[i * w + j] = std::min({d[(i - 1) * w + j] + 1, d[i * w + j - 1] + 1, d[(i - 1) * w + j - 1] + cost(i - 1, j - 1)});
        went.clear();
        for (size_t i = m, j = n; i && j;) {
            if (const double c = cost(i - 1, j - 1); c < 2 && d[i * w + j] == d[(i - 1) * w + j - 1] + c) {
                --i, --j;
                went.push_back({sb[j].c[0] - sa[i].c[0], sb[j].c[1] - sa[i].c[1], sb[j].c[2] - sa[i].c[2]});
                if (reach == 1.0) {
                    for (uint32_t k = 0; k < sb[j].n; ++k) from[sb[j].first + k] = sa[i].first + k;
                    any = true;
                }
            } else if (d[i * w + j] == d[(i - 1) * w + j] + 1) --i;
            else --j;
        }
        for (int l = 0; l < 3 && !went.empty(); ++l) {
            std::nth_element(went.begin(), went.begin() + ptrdiff_t(went.size() / 2), went.end(), [l](const auto& x, const auto& y) { return x[size_t(l)] < y[size_t(l)]; });
            drift[l] = went[went.size() / 2][size_t(l)];
        }
    }
    return any;
}

/* Shadows, effects: they come as they are on the screen.  With their depth they are put back into the world, and seen from there by the camera of the
   moment; what was there in the older step with as many vertices and the same state goes its way as well. */
void Way::Prims(const EgCamera& a_cam, const EgCamera& b_cam) {
    const Cam& c = cams_[size_t(main_)];
    auto key = [](const Prim& p, bool counted) {    // (the two screens take turns: a buffer counts by its width)
        uint64_t h = counted ? p.n : 0;
        const bool texture = p.image || p.source >= 0;      // (what it does not use is left over from others)
        for (const uint64_t v : {uint64_t(p.s.prim), Bits(p.s.prim, 6, 1) ? p.s.alpha & 0xff : 0, p.s.test, p.image ? p.s.tex0 & kTexels : p.source >= 0, texture ? p.s.clamp : 0,
                                 uint64_t(Bits(p.s.frame, 16, 6)) | p.s.frame >> 32 << 32}) h = (h ^ v) * 0x9e3779b97f4a7c15ull, h ^= h >> 29;
        return h;
    };
    std::unordered_map<uint64_t, std::vector<uint32_t>> have, kinds;     // kinds: by the state alone
    for (uint32_t i = 0; i < a->f.prims.size(); ++i) have[key(a->f.prims[i], true)].push_back(i), kinds[key(a->f.prims[i], false)].push_back(i);
    std::unordered_map<uint64_t, uint32_t> used, count, kinds_used, kinds_count;
    for (const Prim& p : b->f.prims) count[key(p, true)]++, kinds_count[key(p, false)]++;
    std::vector<Corner> here, there;
    std::array<double, 3> volume = {0, 0, 0};       // the pieces of a shadow volume so far: their corners' sum and number
    uint32_t run = ~0u;                             // the prim that would be its next piece
    size_t first = 0;                               // its first in loose_
    for (uint32_t i = 0; i < b->f.prims.size(); ++i) {
        const Prim& p = b->f.prims[i];
        const uint64_t k = key(p, true), kind = key(p, false);
        const uint32_t n = used[k]++, kn = kinds_used[kind]++;
        const auto it = have.find(k);
        bool same = it != have.end() && it->second.size() == count[k];
        if (!same && p.full && p.source < 0 && !p.image && !p.copy) cut_ = "an effect over all of one";
        const Prim* const q = same ? &a->f.prims[it->second[n]] : nullptr;
        const PrimVertex *const u = q ? a->f.prim_vertices.data() + q->first : nullptr, *const v = b->f.prim_vertices.data() + p.first;
        const bool world = Unseen(*b, p, b_cam, c.b, here);
        if (world && p.image) {         // an effect's sprites, sprite by sprite: their number changes
            const auto is = kinds.find(kind);
            const uint32_t o = is != kinds.end() && is->second.size() == kinds_count[kind] ? is->second[kn] : ~0u;
            const size_t at = froms_.size();
            froms_.resize(at + p.n);
            const Prim* const r = o != ~0u ? &a->f.prims[o] : nullptr;
            const uint32_t* f = froms_.data() + at;
            if (r && Unseen(*a, *r, a_cam, c.a, there) && Pieces(a->f.prim_vertices.data() + r->first, there.data(), r->n, v, here.data(), p.n, froms_.data() + at)) {
                bool tint = r->s.alpha != p.s.alpha;
                for (uint32_t j = 0; !tint && j < p.n; ++j) tint = f[j] != ~0u && a->f.prim_vertices[r->first + f[j]].rgba != v[j].rgba;
                if (tint) tints_.push_back({i, o, int32_t(at)});
            } else froms_.resize(at), f = nullptr;
            for (uint32_t j = 0; j < p.n; ++j) std::copy_n(f && f[j] != ~0u ? there[f[j]].b : here[j].b, 3, here[j].a);
            loose_.push_back({i, uint32_t(corners_.size()), -1});
            corners_.insert(corners_.end(), here.begin(), here.end());
            continue;
        }
        same = same && (!world || Unseen(*a, *q, a_cam, c.a, there));
        if (same && !p.copy) {
            bool tint = q->s.alpha != p.s.alpha;
            for (uint32_t j = 0; !tint && j < p.n; ++j) tint = u[j].rgba != v[j].rgba;
            if (tint) tints_.push_back({i, it->second[n], -1});
        }
        if (!world) continue;
        // A shadow: into the alpha bit, by it, or a dark disc, none of them with a texture.  It belongs to the figure that stands nearest, across
        // the ground; a volume with all of its pieces (they come one after the other) to one, or it would come apart.
        int figure = -1;
        if (!p.image) {
            const bool piece = Bits(p.s.frame, 32, 32) == 0x7fffffffu || p.own;
            if (!piece || run != i) volume = {0, 0, 0}, first = loose_.size();
            for (const Corner& q_ : here) volume[0] += q_.b[0], volume[1] += q_.b[2], volume[2]++;
            double best = 2;
            for (size_t f = 0; f < figures_.size(); ++f)
                if (const double d = std::hypot(figures_[f].b.m[3][0] - volume[0] / volume[2], figures_[f].b.m[3][2] - volume[1] / volume[2]); d < best) best = d, figure = int(f);
            if (piece) {
                for (size_t l = first; l < loose_.size(); ++l) loose_[l].figure = figure;
                run = i + 1;
            }
        }
        for (uint32_t j = 0; same && j < p.n; ++j) same = Apart(here[j].b, there[j].b) < 1;    // (further: another particle in its place)
        for (uint32_t j = 0; j < p.n; ++j) std::copy_n(same && figure < 0 && run != i + 1 ? there[j].b : here[j].b, 3, here[j].a);
        loose_.push_back({i, uint32_t(corners_.size()), figure});
        corners_.insert(corners_.end(), here.begin(), here.end());
    }
}

Way::Way(StepRef older, StepRef newer, double before) : a(std::move(older)), b(std::move(newer)) {
    std::vector<int> of_a, of_b;
    Cameras(of_a, of_b);
    if (cut_) return;
    if (a->s.looks && b->s.looks) {
        if (a->look.jump != b->look.jump) cut_ = "the camera was set anew";
    } else {
        // A cut: the camera is suddenly elsewhere.  Fast cameras are fast in the step before as well.
        const Cam& c = cams_[size_t(main_)];
        if (shift_ > (before < 0 ? 48 : 12 + 3 * before)) cut_ = "the camera jumps";
        else if (std::fabs(std::log(c.b.fx / c.a.fx)) > 0.15) cut_ = "another lens";
    }
    if (cut_) return;
    Match(of_a, of_b);
    if (cut_) return;
    now_ = b->f;
    Alone(of_a);
    now_.items = items_[0];
    Doubt();
    Figures();
    for (const Next& n : b->next) if (n.h.leader) leader_ = n.h.slot;
    Prims(*cam_a_, *cam_b_);
    if (b->knows) Known();
}

const Frame& Way::At(double t, const xsglook::Eye* eye, int64_t ns) {
    if (!offs_.empty() && double(ns - off_at_) * 1e-6 >= kOtherMs) {
        offs_.clear();
        for (Track& k : tracks_) k.off = -1;
        for (Figure& g : figures_) g.offs = false;
    }
    if (cam_offs_ && double(ns - off_at_) * 1e-6 >= kLeaderMs) cam_offs_ = false;
    if (!eye && offs_.empty() && !cam_offs_) {
        if (t == 1) return b->f;
        if (t <= 0) return a->f;
    }
    return Put(t, eye, ns);
}

const Frame& Way::Put(double t, const xsglook::Eye* eye, int64_t ns) {
    if (stops_) t = std::min(t, 1.0);
    const bool on = t > 1;
    const double u = on ? t - 1 : 0, far_ = t;
    t = std::min(t, 1.0);
    const double cam_left = cam_offs_ && !eye ? Left(double(ns - off_at_) * 1e-6 / kLeaderMs) : 0;
    const bool hold = on && held_ >= 0;
    const double kept = hold ? std::min(u, held_) : u;      // (Hold: how far past b the held ones are)
    last_u_ = u;
    for (size_t k = 0; k < cams_.size(); ++k) {
        Cam& c = cams_[k];
        const double w = hold && (c.follows || int(k) == main_) ? kept : u;
        xsgmid::View v = on && c.on && w > 0 ? xsgmid::Between(c.b, c.next, c.onward, w) : xsgmid::Between(c.a, c.b, c.way, t);
        if (cam_left > 0 && (c.follows || int(k) == main_)) v.at = xsgmid::Mul(cam_off_.At(1 - cam_left), v.at);
        Mat inv;
        // (whatever lies between that camera and the one of the draws stays as it is in the newer step)
        if (eye && c.follows && xsgmid::Invert(xsgmid::From(eye->newer), &inv)) {
            v = c.b;
            v.at = xsgmid::Mul(xsgmid::Mul(c.b.at, inv), xsgmid::From(eye->now));
            v.fx *= eye->zoom, v.fy *= eye->zoom;
        }
        c.now = v.at;
        c.vp = xsgmid::Join(v);
        std::copy_n(v.at.m[3], 3, c.at);
    }
    for (Figure& g : figures_) {
        const double w = hold && g.slot == leader_ ? kept : u;
        g.now = on ? g.on && w > 0 ? g.onward.At(w) : g.b : g.way.At(t);
        if (g.offs) g.now = xsgmid::Mul(g.off.At(1 - Left(double(ns - off_at_) * 1e-6 / g.ms)), g.now);
        Mat inv;
        g.moved = xsgmid::Invert(g.b, &inv) ? xsgmid::Mul(inv, g.now) : kNothing;
    }
    // (what goes out of the picture is left out by the game: until the newer step the older one's scenery there is still to be seen)
    const int show = t >= 1 ? 0 : t >= 0.5 ? 1 : 2;
    if (show != shown_) now_.items = items_[show], shown_ = show;
    for (size_t i = 0; i < tracks_.size(); ++i) {
        Track& k = tracks_[i];
        if ((k.cam < 0 && !k.flat) || (k.lone_a && !show)) continue;
        EgPart& p = now_.parts[i].p;
        if (k.flat) {
            const Mat x = Clip(a->f.parts[size_t(k.old)].p), y = Clip(b->f.parts[i].p);
            for (int r = 0; r < 4; ++r)
                for (int l = 0; l < 4; ++l) p.q[kM + uint32_t(r)][l] = float(x.m[r][l] + (y.m[r][l] - x.m[r][l]) * t);
            Constants(a->f.parts[size_t(k.old)].p, b->f.parts[i].p, t, p);
            continue;
        }
        const Cam& c = cams_[size_t(k.cam)];
        const double ku = hold && p.slot == leader_ ? kept : u;
        const bool onward = on && k.on == 1 && ku > 0;
        Mat w = onward ? k.onward.At(ku) : k.way.At(on && k.on == 2 ? far_ : t);
        if (k.off >= 0) w = xsgmid::Mul(offs_[size_t(k.off)].way.At(1 - Left(double(ns - off_at_) * 1e-6 / offs_[size_t(k.off)].ms)), w);
        k.now = w;
        xsgmid::To(xsgmid::Mul(w, c.vp), reinterpret_cast<float (&)[4][4]>(p.q[kM]));
        if (k.old >= 0) {
            Constants(a->f.parts[size_t(k.old)].p, b->f.parts[i].p, t, p);
            if (p.status & 1 && k.figure < 0) xsgmid::To(k.place.At(t), p.place);
        }
        if (k.figure >= 0) xsgmid::To(figures_[size_t(k.figure)].now, p.place);
        Mat inv;
        if (onward && xsgmid::Invert(k.onward.At(0), &inv)) {
            // the light stays where it is while the figure turns: its directions are the model's (973 to 975)
            const Mat turn = xsgmid::Mul(w, inv);
            const EgPart& was = b->f.parts[i].p;
            for (uint32_t r = 0; r < 3; ++r)
                for (int l = 0; l < 3; ++l) {
                    double v = 0;
                    for (uint32_t n = 0; n < 3; ++n) v += turn.m[r][n] * was.q[973 + n - EG_CONST_QW0][l];
                    p.q[973 + r - EG_CONST_QW0][l] = float(v);
                }
        }
        if (k.eye && xsgmid::Invert(w, &inv)) {
            double at[3];
            Point(inv, c.at, at);
            for (uint32_t l = 0; l < 3; ++l) p.q[976 - EG_CONST_QW0][l] = p.q[973 + l - EG_CONST_QW0][3] = float(at[l]);
        }
    }
    auto joint = [&](uint32_t at, bool wild, const float* x, const float* y, const Motion& way, double s) {
        float* const o = now_.joints.data() + at;
        if (wild) { std::memcpy(o, s < 0.5 ? x : y, 64); return; }
        const Mat m = way.At(s);
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 3; ++c) o[4 * r + c] = float(m.m[r][c]);
            o[4 * r + 3] = xsgmid::Mix(x[4 * r + 3], y[4 * r + 3], std::min(s, 1.0));
        }
    };
    for (const Joint& j : joints_) joint(j.at, j.wild, j.a, j.b, j.way, t);
    for (const Onward& j : onward_) {
        if (const double ju = hold && j.slot == leader_ ? kept : u; on && ju > 0) joint(j.at, j.wild, j.b, j.next, j.way, ju);
        else if (was_on_) std::memcpy(now_.joints.data() + j.at, j.b, 64);
    }
    was_on_ = on;
    for (const Off& o : offs_) {
        if (!o.joint) continue;
        float* const p = now_.joints.data() + o.at;
        const Mat m = xsgmid::Mul(o.way.At(1 - Left(double(ns - off_at_) * 1e-6 / o.ms)), Matrix(p));
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 3; ++c) p[4 * r + c] = float(m.m[r][c]);
    }
    auto mix = [t](uint64_t from, uint64_t to, uint32_t at) { return uint64_t(std::lround(Bits(from, at, 8) + (double(Bits(to, at, 8)) - Bits(from, at, 8)) * t)) << at; };
    for (const Fade& k : fades_)
        for (const uint32_t r : {kAlpha1, kAlpha2}) {
            const uint64_t x = a->f.parts[k.older].regs.r[r], y = b->f.parts[k.part].regs.r[r];
            if (!((x ^ y) & ~kFix)) now_.parts[k.part].regs.r[r] = (y & ~kFix) | mix(x, y, 32);
        }
    for (const Tint& k : tints_) {
        const Prim &x = a->f.prims[k.older], &y = b->f.prims[k.prim];
        now_.prims[k.prim].s.alpha = (y.s.alpha & ~(0xffull << 32)) | mix(x.s.alpha, y.s.alpha, 32);
        for (uint32_t i = 0; i < y.n; ++i) {
            const uint32_t was = k.from < 0 ? i : froms_[size_t(k.from) + i];
            if (was == ~0u) continue;
            const uint32_t from = a->f.prim_vertices[x.first + was].rgba, to = b->f.prim_vertices[y.first + i].rgba;
            now_.prim_vertices[y.first + i].rgba = uint32_t(mix(from, to, 0) | mix(from, to, 8) | mix(from, to, 16) | mix(from, to, 24));
        }
    }
    // the cameras the parts are drawn with, at the numbers they name
    for (size_t i = 0; i < tracks_.size() && now_.cams.size() >= 64; ++i) {
        if (tracks_[i].cam < 0) continue;
        const Cam& c = cams_[size_t(tracks_[i].cam)];
        EgCamera& e = now_.cams[now_.parts[i].p.camera & 63];
        xsgmid::To(c.vp, e.vp);
        for (int l = 0; l < 3; ++l) e.pos[l] = float(c.at[l]);
    }
    const Mat& vp = cams_[size_t(main_)].vp;
    for (const Loose& l : loose_) {
        const Prim& p = now_.prims[l.prim];
        const double ofx = Bits(p.s.xyoffset, 0, 16) / 16.0, ofy = Bits(p.s.xyoffset, 32, 16) / 16.0;
        for (uint32_t i = 0; i < p.n; ++i) {
            const Corner& k = corners_[l.first + i];
            const PrimVertex& was = b->f.prim_vertices[p.first + i];
            PrimVertex& v = now_.prim_vertices[p.first + i];
            double at[3], o[4];
            if (l.figure >= 0) Point(figures_[size_t(l.figure)].moved, k.b, at);
            else for (int n = 0; n < 3; ++n) at[n] = k.a[n] + (k.b[n] - k.a[n]) * far_;
            for (int n = 0; n < 4; ++n) o[n] = at[0] * vp.m[0][n] + at[1] * vp.m[1][n] + at[2] * vp.m[2][n] + vp.m[3][n];
            const double w = std::max(o[3], 1e-3), far_ = k.w / w;       // (behind the camera: as far out as that puts it)
            // (on sixteenths of a pixel, as the GS has them: the corners that two of them share stay together)
            v.x = float(std::nearbyint((cam_b_->offset[0] + o[0] / w * cam_b_->scale[0] - ofx) * 16) / 16);
            v.y = float(std::nearbyint((cam_b_->offset[1] + o[1] / w * cam_b_->scale[1] - ofy) * 16) / 16);
            v.z = float((cam_b_->offset[2] + o[2] / w * cam_b_->scale[2]) / 16777216.0);
            if (p.own) {        // it reads the picture where it is itself
                v.s = was.s + (v.x - was.x) * was.q / float(1u << std::min(10u, Bits(p.s.tex0, 26, 4)));
                v.t = was.t + (v.y - was.y) * was.q / float(1u << std::min(10u, Bits(p.s.tex0, 30, 4)));
            } else if (std::fabs(was.q * k.w - 1) < 0.02) v.s = float(was.s * far_), v.t = float(was.t * far_), v.q = float(was.q * far_);
        }
    }
    return now_;
}

/* ---- Which moment -------------------------------------------------------------------------------------- */

void Time::Message(uint32_t kind, const uint8_t* payload, uint32_t len) {
    if (kind == EG_LOOK) {
        std::memcpy(&look_next_, payload, sizeof look_next_);
        knows_ = true;
    } else if (kind == EG_VIEW) {
        views_.resize(len / sizeof(EgView));
        std::memcpy(views_.data(), payload, views_.size() * sizeof(EgView));
    } else if (kind == EG_NEXT) {
        Next n;
        std::memcpy(&n.h, payload, sizeof n.h);
        n.matrices.resize(std::min(size_t(n.h.n) * 16, (len - sizeof n.h) / 4));
        n.h.n = uint32_t(n.matrices.size() / 16);
        std::memcpy(n.matrices.data(), payload + sizeof n.h, n.matrices.size() * 4);
        next_.push_back(std::move(n));
    }
}

void Time::Came(StepRef s, const xsgrate::GameClock& c) {
    last_ = s;
    s->look_next = look_next_;
    s->next = std::move(next_);
    s->views = std::move(views_);
    next_.clear(), views_.clear();
    // What the game said of its cameras in the step before against where they are.  Wrong once (she turned) is let go like her own figure's
    // error; wrong by half of the way they went three times in a row, something else moves them (a script): drawn between the two last steps
    // for a while.  A cut no forecast could know.
    if (!steps_.empty() && !s->s.looks) {
        const Step& p = *steps_.back();
        bool wrong = false;
        for (size_t k = 0; k < std::min(p.views.size(), s->views.size()); ++k) {
            const EgView& v = s->views[k];
            const EgCamera* cam = nullptr;
            for (const EgCamera& e : s->cams) if (!std::memcmp(e.vp, v.now, sizeof v.now)) cam = &e;
            xsgmid::View at;
            if (!cam || !xsgmid::Split(v.now, &at)) continue;
            const Mat real = xsgmid::From(v.now);
            const double moved = Moved(at, xsgmid::From(p.views[k].now), real, *cam);
            if (moved > 48) continue;
            wrong |= Moved(at, xsgmid::From(p.views[k].next), real, *cam) > 0.5 + 0.5 * moved;
        }
        missed_ = wrong ? missed_ + 1 : 0;
        if (missed_ >= 3) {
            if (!distrust_) misses++;
            distrust_ = 30;
        }
    }
    if (distrust_ > 0) --distrust_;
    // The same of each figure's: where it said it would be against where it is, turned by far more or less than it turned (something turns it
    // after its pose: a script, its own look-at).  Twice in a row: its forecast is not shown for half a second.
    uint64_t wrong = 0;
    if (!steps_.empty())
        for (const Next& o : steps_.back()->next)
            for (const Next& x : s->next)
                if (x.h.slot == o.h.slot && x.h.model == o.h.model && x.h.slot - 1 < 64 && Turned(o.h.next, x.h.now) > 0.15 + 0.5 * Turned(o.h.now, x.h.now))
                    wrong |= 1ull << (x.h.slot - 1);
    for (uint32_t k = 0; k < 64; ++k) {
        figure_missed_[k] = wrong >> k & 1 ? uint8_t(std::min(figure_missed_[k] + 1, 9)) : 0;
        if (figure_missed_[k] >= 2) doubt_[k] = 15;
        if (doubt_[k] > 0) s->doubted |= 1ull << k, --doubt_[k];
    }
    s->knows = s->s.looks ? knows_ : !s->views.empty() && !distrust_;
    knows_ = false;
    if (!steps_.empty() && s->s.pad <= steps_.back()->s.pad) steps_.clear();        // (the game began anew)
    lates_.push_back({c.period ? c.Vblank(s->came) - s->s.pad : 0, steps_.empty() ? 0 : s->s.pad - steps_.back()->s.pad});
    if (lates_.size() > 40) lates_.pop_front();
    steps_.push_back(std::move(s));
    while (steps_.size() > 6) steps_.pop_front();
}

Moment Time::At(int64_t ns, const xsgrate::GameClock& c, const double mouse[2]) {
    Moment m;
    if (steps_.empty()) return m;
    const double went = at_ && c.period ? double(ns - at_) / c.period : 0;          // vblanks since the last one
    const int64_t before = at_;
    at_ = ns;
    const uint32_t newest = steps_.back()->s.pad;
    const bool ahead = steps_.back()->knows && c.period >= 12000000;     // nothing has to wait for the step after: it is known
    uint32_t apart = 1;
    if (c.period < 12000000) {              // it runs faster than time: the newest, as soon as it is there
        shown_ = newest, delay_ = -1;
    } else {
        std::vector<double> late_;
        for (const Late& l : lates_) {
            late_.push_back(std::min(l.late, 1.5));
            if (l.apart <= 4) apart = std::max(apart, l.apart);                     // (more: it was loading, or stood still)
        }
        // what the slowest of them take to come; where the next step is known one in ten may come later, for until then it goes on by that
        const size_t nth = ahead ? late_.size() * 9 / 10 : late_.size() - 1;
        std::nth_element(late_.begin(), late_.begin() + ptrdiff_t(nth), late_.end());
        const double late = late_[nth];
        const double want = (ahead ? 0 : apart) + late + 0.1;
        // (nobody sees time go a tenth slower for a moment, or a fiftieth faster; from one way to the other it is a tenth, too, and at a cut at once)
        const bool cut = way_ && way_->b == steps_.back() && way_->Cut();
        delay_ = delay_ < 0 || cut ? want : delay_ + std::clamp(want - delay_, (delay_ - want > 0.5 ? -0.1 : -0.02) * went, 0.1 * went);
        // (a step that is late: a little on; one that no longer says what comes next: it waits where the picture is, never back, unless the game began anew)
        const double most = newest + (ahead ? 0.8 * apart + 0.8 : 0.0);
        shown_ = shown_ > most && shown_ < newest + 2.0 * apart + 2 ? shown_ : std::min(std::max(c.Vblank(ns) - delay_, shown_), most);
        // Waiting at the newest step with nothing known past it (the forecast stopped): the wait is taken into the delay at once, up to what
        // it has to be, so that the time goes on evenly from here instead of standing still at every step until the delay has grown.
        if (!ahead && !cut) delay_ = std::max(delay_, std::min(want, c.Vblank(ns) - shown_));
    }
    while (steps_.size() > 2 && steps_[1]->s.pad <= shown_) steps_.pop_front();     // (the newest and the one before it stay)

    const StepRef &a = steps_.front(), &b = steps_.size() > 1 ? steps_[1] : a;
    double t = 0;
    std::shared_ptr<Way> carry;
    if (a != b) {
        // after a pause the older one stays until as long before the newer one as they usually are apart
        const double from = std::max<double>(a->s.pad, double(b->s.pad) - apart);
        t = shown_ > b->s.pad ? 1 + (shown_ - b->s.pad) / apart : std::max((shown_ - from) / (b->s.pad - from), 0.0);
        if (c.period) m.faster = 1.0 / ((b->s.pad - from) * c.period);
        if (!way_ || way_->a != a || way_->b != b) {
            const std::shared_ptr<Way> was = std::move(way_);
            way_ = std::make_shared<Way>(a, b, was && was->b == a && !was->Cut() ? was->Shift() : -1);
            if (way_->Cut()) cuts++, distance_ = -1, eyed_ = false;
            // where all of it would have been at the last picture: what differs from what was shown is let go from here on
            // (a picture still before this way began lies on the way before, which ends where this one begins)
            else if (was && was->b == a && !was->Cut() && (t_ > 1 || was->Corrects()) && shown_was_ >= a->s.pad) carry = was;
        }
    }
    m.older = a->s.frame, m.newer = b->s.frame, m.t = std::min(t, 2.0);
    if (a == b || way_->Cut()) {
        const StepRef& one = t >= 1 || ahead ? b : a;      // (what comes after a cut is known as soon as it is there)
        m.frame = &one->f;
        m.sign = 0;
        Remember(m, nullptr, one);
        return m;
    }
    const bool turned = a->s.looks && b->s.looks && c.period >= 12000000;
    // (the stick changed after b read it: Way::Hold; the third-person camera goes with her)
    const bool steered = c.period >= 12000000 && c.Vblank(steered_) > b->s.pad;
    way_->Hold(steered);
    auto look = [&](double s, const double* mouse, double* distance, double ms) { return EyeAt(a, b, steered ? std::min(s, 1 + way_->Held()) : s, mouse, distance, ms); };
    if (carry) {
        const double from = std::max<double>(a->s.pad, double(b->s.pad) - apart), then = std::max((shown_was_ - from) / (b->s.pad - from), 0.0);
        way_->Carry(*carry, then, before);
        if (turned && eyed_) {
            double same = distance_;
            Mat off;
            const xsglook::Eye e = look(then, mouse_was_, &same, 0);
            eye_off_at_ = Offset(xsgmid::From(eye_.now), xsgmid::From(e.now), &off) ? before : 0;
            if (eye_off_at_) eye_off_ = Motion(off, kNothing);
        }
    }
    xsglook::Eye eye;
    if (turned) {
        eye = look(t, mouse, &distance_, double(ns - before) * 1e-6);
        if (const double left = double(ns - eye_off_at_) * 1e-6 / kLeaderMs; left < 1)
            xsgmid::To(xsgmid::Mul(eye_off_.At(1 - Left(left)), xsgmid::From(eye.now)), eye.now);
        eye_ = eye;
        mouse_was_[0] = mouse[0], mouse_was_[1] = mouse[1];
    }
    eyed_ = turned;
    t_ = t, shown_was_ = shown_;
    m.frame = &way_->At(t, turned ? &eye : nullptr, ns);
    m.between = m.frame != &a->f && m.frame != &b->f;
    m.sign = t + (turned ? eye.now[3][0] + 3.7 * eye.now[2][0] + 7.3 * eye.now[2][1] : 0);
    Remember(m, way_.get(), m.frame == &a->f ? a : b);
    // [debug] frame_rate_log: beside it, FILE.eg: when (ms), the moment shown in vblanks, how far between or past the steps, the camera's place and heading, the leader's
    static FILE* const trace = xsgcfg::CStr("debug.frame_rate_log") ? std::fopen((xsgcfg::Get("debug.frame_rate_log") + ".eg").c_str(), "w") : nullptr;
    if (trace) {
        double at[4] = {0, 0, 0, 0}, cam[4];
        way_->Leader(at);
        way_->Viewer(cam);
        std::fprintf(trace, "%.3f %.4f %.4f %.4f %.4f %.4f %.5f %.4f %.4f %.4f %.5f\n", double(ns) * 1e-6, shown_, t, cam[0], cam[1], cam[2], cam[3], at[0], at[1], at[2], at[3]);
    }
    return m;
}

/* m as it is drawn, and where its parts were in the last picture that was seen. */
void Time::Remember(Moment& m, const Way* way, const StepRef& of) {
    const Frame& f = *m.frame;
    asked_.of = of, asked_.way = m.between ? way : nullptr;
    asked_.parts.resize(f.parts.size());
    for (size_t i = 0; i < f.parts.size(); ++i) {
        std::memcpy(asked_.parts[i].clip, f.parts[i].p.q[kM], 64);
        asked_.parts[i].joint_at = int32_t(f.parts[i].joint_at);
        asked_.parts[i].seen = true;
    }
    asked_.joints = f.joints;

    // The numbers of the parts are the step's.  From one step to the next the way between them tells.
    was_.assign(f.parts.size(), {});
    auto older = [&](size_t i) -> int64_t {
        if (drawn_.of == of && (i < of->f.parts.size() || drawn_.way == asked_.way)) return int64_t(i);
        if (way && way->a == drawn_.of && way->b == of) return way->Older(uint32_t(i));
        return -1;
    };
    for (size_t i = 0; i < was_.size(); ++i)
        if (const int64_t o = older(i); o >= 0 && size_t(o) < drawn_.parts.size()) was_[i] = drawn_.parts[size_t(o)];
    m.was = &was_;
    m.was_joints = &drawn_.joints;
}
void Time::Presented() { std::swap(drawn_, asked_); }
Moment Time::Pinned(double t) {
    Moment m;
    if (steps_.size() < 2) return m;
    pinned_ = std::make_shared<Way>(steps_[steps_.size() - 2], steps_.back(), -1);
    if (pinned_->Cut()) return m;
    const StepRef &a = pinned_->a, &b = pinned_->b;
    m.older = a->s.frame, m.newer = b->s.frame, m.t = std::clamp(t, 0.0, b->knows ? 2.0 : 1.0);
    if (a->s.looks && b->s.looks) {     // the third-person camera's eye as At places it, the mouse where the newer step had it
        const double mouse[2] = {double(b->look.used[0]), double(b->look.used[1])};
        double distance = -1;
        const xsglook::Eye eye = EyeAt(a, b, m.t, mouse, &distance, 0);
        m.frame = &pinned_->At(m.t, &eye, 0);
    } else {
        m.frame = &pinned_->At(m.t);
    }
    return m;
}

/* ---- [debug] engine_mid -------------------------------------------------------------------------------- */

namespace {
std::vector<uint8_t> Pixels(Vulkan::Device& dev, const Vulkan::Image& img) {
    const uint32_t w = img.get_width(), h = img.get_height();
    Vulkan::BufferCreateInfo bi = {};
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    bi.domain = Vulkan::BufferDomain::CachedHost;
    bi.size = VkDeviceSize(w) * h * 4;
    auto buf = dev.create_buffer(bi);
    auto cmd = dev.request_command_buffer();
    cmd->copy_image_to_buffer(*buf, img, 0, {}, {w, h, 1}, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
    cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_HOST_BIT, VK_ACCESS_HOST_READ_BIT);
    Vulkan::Fence fence;
    dev.submit(cmd, &fence);
    fence->wait();
    const auto* p = static_cast<const uint8_t*>(dev.map_host_buffer(*buf, Vulkan::MEMORY_ACCESS_READ_BIT));
    return {p, p + bi.size};
}
/* The largest of a pixel's three differences: their mean, and how many are over 8, in percent */
void Differ(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, double* mean, double* over) {
    uint64_t sum = 0, n = 0;
    for (size_t i = 0; i + 3 < a.size(); i += 4) {
        const int d = std::max({std::abs(a[i] - b[i]), std::abs(a[i + 1] - b[i + 1]), std::abs(a[i + 2] - b[i + 2])});
        sum += uint64_t(d), n += d > 8;
    }
    *mean = double(sum) / double(a.size() / 4), *over = 100.0 * double(n) / double(a.size() / 4);
}
void Dump(const char* what, uint32_t frame, const Vulkan::Image& like, std::initializer_list<const std::vector<uint8_t>*> pictures) {
    if ((',' + xsgcfg::Get("debug.engine_mid") + ',').find(',' + std::to_string(frame) + ',') == std::string::npos) return;
    char name[64];
    std::snprintf(name, sizeof name, "/%s_%06u_%ux%u.rgba", what, frame, like.get_width(), like.get_height());
    if (std::FILE* f = std::fopen((xsgcfg::Get("debug.native_dir") + name).c_str(), "wb")) {
        for (const auto* v : pictures) std::fwrite(v->data(), 1, v->size(), f);
        std::fclose(f);
    }
}
}  // namespace

namespace {
/* Where a vertex of a part is on the screen, in pixels of 1440 lines, by its first bone */
bool OnScreen(const Frame& f, uint32_t part, const EgCamera& cam, const Mesh& m, size_t vertex, double o[2]) {
    const EgPart& p = f.parts[part].p;
    const Vertex& v = m.v[vertex];
    double at[3] = {v.p[0], v.p[1], v.p[2]};
    if (m.layout == kSkin) {
        const int bone = (int(v.b[0] & 0x3ff) - 732) / 4;
        if (bone < 0 || uint32_t(bone) >= p.joints) return false;
        const float* const j = f.joints.data() + (size_t(f.parts[part].joint_at) + size_t(bone)) * 16;
        if (Wild(j)) return false;
        const double x[3] = {at[0], at[1], at[2]};
        Point(Matrix(j), x, at);
    }
    const Mat c = Clip(p);
    double q[4];
    for (int i = 0; i < 4; ++i) q[i] = at[0] * c.m[0][i] + at[1] * c.m[1][i] + at[2] * c.m[2][i] + c.m[3][i];
    if (!(q[3] > 1e-3)) return false;
    o[0] = q[0] / q[3] * cam.scale[0] * 1440 / 448, o[1] = q[1] / q[3] * cam.scale[1] * 1440 / 448;
    return std::fabs(o[0]) < 900 && std::fabs(o[1]) < 720;
}
/* `made` for the step `is`, of the parts of `was`: how far off its points are, those of the leader, of other figures, of the room; and how far they were in `was` itself */
void Points(const Frame& made, const StepRef& was, const StepRef& is) {
    const Way way(was, is, 1e9);
    std::vector<double> off[3][2];
    std::unordered_map<uint32_t, std::array<double, 3>> slots;
    uint32_t leader = 0;
    for (const Next& n : was->next) if (n.h.leader) leader = n.h.slot;
    for (uint32_t i = 0; i < is->f.parts.size(); ++i) {
        const int32_t o = way.Older(i);
        const EgPart& p = is->f.parts[i].p;
        const Mesh* const m = o >= 0 ? MeshOf(p.mesh) : nullptr;
        if (!m || m->v.empty() || p.status & 0x8000) continue;
        const int who = !p.slot ? 2 : p.slot == leader ? 0 : 1;
        const EgCamera& cam = is->cams[p.camera & 63];
        for (size_t k = 0; k < m->v.size(); k += std::max<size_t>(1, m->v.size() / 12)) {
            double a[2], b[2], c[2];
            if (!OnScreen(is->f, i, cam, *m, k, a) || !OnScreen(made, uint32_t(o), cam, *m, k, b) || !OnScreen(was->f, uint32_t(o), cam, *m, k, c)) continue;
            off[who][0].push_back(std::hypot(a[0] - b[0], a[1] - b[1]));
            off[who][1].push_back(std::hypot(a[0] - c[0], a[1] - c[1]));
            auto& s = slots[p.slot];
            s[0] = std::max(s[0], off[who][0].back()), s[1] = std::max(s[1], off[who][1].back()), s[2]++;
        }
    }
    std::fprintf(stderr, "[engine] points %u:", is->s.frame);
    for (auto& w : off)
        for (auto& v : w) {
            std::sort(v.begin(), v.end());
            std::fprintf(stderr, " %.2f %.2f", v.empty() ? 0 : v[v.size() / 2], v.empty() ? 0 : v[v.size() * 19 / 20]);
        }
    for (const auto& [slot, s] : slots) std::fprintf(stderr, " | %u%s: %.1f of %.1f", slot, std::any_of(was->next.begin(), was->next.end(), [&, n = slot](const Next& x) { return x.h.slot == n; }) ? "" : "-", s[0], s[1]);
    std::fputc('\n', stderr);
}
}  // namespace

void MidTest(Vulkan::Device& dev, const StepRef& s, const Vulkan::ImageHandle& picture) {
    static StepRef step[2];
    static std::vector<uint8_t> seen[2];
    static double before = -1;
    std::vector<uint8_t> now;
    if (picture) now = Pixels(dev, *picture);
    if (const auto twice = picture ? DrawFrame(s->f, picture->get_width(), picture->get_height()) : Vulkan::ImageHandle()) {
        double mean, over;
        Differ(Pixels(dev, *twice), now, &mean, &over);
        if (mean > 0) std::fprintf(stderr, "[engine] twice %u: off by %.4f, %.3f %% over 8\n", s->s.frame, mean, over);
    }
    if (step[0] && step[1] && !now.empty() && seen[0].size() == now.size() && seen[1].size() == now.size()) {
        Way w(step[0], s, before);
        before = w.Cut() ? -1 : w.Shift();
        if (w.Cut()) {
            std::fprintf(stderr, "[engine] mid %u: %s\n", step[1]->s.frame, w.Cut());
        } else if (const auto made = DrawFrame(w.At(0.5), picture->get_width(), picture->get_height())) {
            std::vector<uint8_t> ours = Pixels(dev, *made);
            double m[2], o[2];
            Differ(ours, seen[1], &m[0], &o[0]);
            Differ(seen[0], seen[1], &m[1], &o[1]);
            std::fprintf(stderr, "[engine] mid %u: ours off by %.2f, %.2f %% over 8; the older again %.2f, %.2f %%; way %.1f\n", step[1]->s.frame, m[0], o[0], m[1], o[1], w.Shift());
            Dump("mid", step[1]->s.frame, *picture, {&seen[1], &ours, &seen[0]});
        }
    }
    // what was said of this step when the one before it came, at its end, where it is farthest off
    if (step[0] && step[1] && step[1]->knows && s->s.looks && !now.empty() && seen[1].size() == now.size()) {
        Way w(step[0], step[1], -1);
        const HudLook &x = step[1]->look, &y = step[1]->look_next;
        const double mouse[2] = {double(s->look.used[0]), double(s->look.used[1])};
        if (w.Cut() || x.jump != s->look.jump) {
            std::fprintf(stderr, "[engine] next %u: %s\n", s->s.frame, w.Cut() ? w.Cut() : "the camera is set anew");
        } else {
            double distance = x.dist, same = x.dist;
            xsglook::Eye eye = xsglook::Between(x, y, 1, mouse, &distance, 33.3);
            std::memcpy(eye.newer, xsglook::Between(x, x, 1, mouse, &same, 0).newer, sizeof eye.newer);
            double at = 0;
            float real[4][4];
            std::memcpy(real, xsglook::Between(s->look, s->look, 1, mouse, &(same = s->look.dist), 0).newer, sizeof real);
            for (int c = 0; c < 3; ++c) at = std::max(at, double(std::fabs(real[3][c] - eye.now[3][c])));
            Points(w.At(2, &eye, 1), step[1], s);
            if (const auto made = DrawFrame(w.At(2, &eye, 1), picture->get_width(), picture->get_height())) {
                std::vector<uint8_t> ours = Pixels(dev, *made);
                double m[2], o[2];
                Differ(ours, now, &m[0], &o[0]);
                Differ(seen[1], now, &m[1], &o[1]);
                std::fprintf(stderr, "[engine] next %u: ours off by %.2f, %.2f %% over 8; the older again %.2f, %.2f %%; camera %.3f m; %zu figures\n", s->s.frame, m[0], o[0], m[1], o[1], at,
                             step[1]->next.size());
                Dump("next", s->s.frame, *picture, {&now, &ours, &seen[1]});
            }
        }
    }
    step[0] = std::move(step[1]), step[1] = s;
    seen[0] = std::move(seen[1]), seen[1] = std::move(now);
}

}  // namespace eg
