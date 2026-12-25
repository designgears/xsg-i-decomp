/*
 * The time of the new renderer (port/docs/spec/RENDER2.md A5): the game's steps as they come (port/runtime/eg_next.h), and what there is
 * to be drawn at a moment.
 *
 * A step is the world as it is at the time its pad was read.  What is drawn for a moment lies between two of them: every part goes its
 * way from its place in the older one to that in the newer as a screw (between.h), its joints likewise, and the camera.  At a step
 * itself it is the game's own picture, untouched.
 *
 * Where the game says what will be next (EG_NEXT, EG_LOOK) nothing waits for the newer step: the moment lies after the newest one, on the
 * way to that.  When the real one comes and differs, the difference is let go over some pictures.
 *
 * Not for two threads at once: eg_scene.cpp's lock is around all of it.
 */
#ifndef XSG_EG_TIME_H
#define XSG_EG_TIME_H

#include <algorithm>
#include <deque>
#include <memory>
#include <vector>

#include "../../runtime/eg_next.h"
#include "../frame_rate.h"
#include "../eye.h"
#include "../between.h"
#include "eg_frame.h"

namespace eg {

struct Next {                       /* a model in the step after (EgNext) */
    EgNext h;
    std::vector<float> matrices;
};
struct Step {
    Frame f;
    EgCamera cams[64];
    EgStep s;
    HudLook look;                   /* s.looks: the third-person camera's account */
    bool knows = false;             /* where the camera will be in the step after: `look_next` or `views`, and the figures: `next` */
    HudLook look_next;
    std::vector<Next> next;
    uint64_t doubted = 0;           /* the figures (bit slot - 1) whose `next` is not shown: it was wrong (Time::Came) */
    std::vector<EgView> views;      /* without the third-person camera: the game's own */
    int64_t came;
    std::vector<float> went;        /* how far each part came since the step before; < 0: not known */
    ~Step();                        /* its frame's lists go to the next one (TakeFrame) */
};
using StepRef = std::shared_ptr<Step>;

/* Where a part was in the last picture that was presented: the first four of its constants (model -> clip) and its joints. */
struct Was { float clip[4][4]; int32_t joint_at; bool seen; };    /* seen false: it was not there, or somewhere else */

/* The way from one step to the next. */
class Way {
public:
    Way(StepRef a, StepRef b, double before);
    const char* Cut() const { return cut_; }        /* why nothing lies between them; null: it does */
    void Leader(double at[4]) const;    /* where the player's figure is: its place and heading */
    void Viewer(double at[4]) const;    /* where the main camera is: its place and heading */
    /* The main camera in the newer step, taken apart and as the game set it (photo mode: eg_photo.cpp); not with Cut */
    const xsgmid::View& Main() const { return cams_[size_t(main_)].b; }
    const EgCamera& MainCamera() const { return *cams_[size_t(main_)].eb; }
    bool Corrects() const { return !offs_.empty(); }
    /* The walking input changed after b read the pad: what b says comes next is wrong for the leader, and the step after finds her nearest
       where b has her.  Past b she and the cameras that go with the main one stay where the last picture had them (everything else goes on):
       at b, or as far on as that picture was when it changed, never back. */
    void Hold(bool on) { held_ = on ? held_ < 0 ? last_u_ : held_ : -1; }
    double Held() const { return std::max(held_, 0.0); }   /* how far past b they stay, steps */
    double Shift() const { return shift_; }         /* how far what is seen goes on the screen, pixels of 512 x 448 */
    /* What is to be drawn at t, 0 the older, 1 the newer, up to 2 what is next (b->knows).  eye: the camera is there instead.  ns: when that is
       seen.  Good until the next call. */
    const Frame& At(double t, const xsglook::Eye* eye = nullptr, int64_t ns = 0);
    /* The way before this one had everything at the places it was last asked for, which are not quite ours at t: from there it goes over to ours. */
    void Carry(const Way& before, double t, int64_t ns);
    int32_t Older(uint32_t part) const { return part < tracks_.size() ? tracks_[part].old : -1; }
    const StepRef a, b;
private:
    /* on: it goes on to `next` after b (EgView) */
    struct Cam { xsgmid::View a, b, next; xsgmid::Motion way, onward; xsgmid::Mat vp, unseen_a, unseen_b, now; double at[3]; uint32_t parts = 0; bool follows = false, on = false; const EgCamera* eb; };
    struct Joint { uint32_t at; bool wild; const float *a, *b; xsgmid::Motion way; };
    struct Onward { uint32_t at; bool wild; const float *b, *next; xsgmid::Motion way; uint32_t slot; };      /* from b to what is next */
    /* A difference that is let go: from it to none, before the place itself */
    struct Off { uint32_t at; bool joint; float ms; xsgmid::Motion way; };
    /* A vertex of a prim that lies in the world: where, in both steps, and the depth it had for its texture */
    struct Corner { double a[3], b[3], w; };
    struct Loose { uint32_t prim, first; int figure; };     /* in now_.prims, corners_; figures_: it is that one's shadow, -1: nobody's */
    /* Where a figure stands: its shadow goes with it as a whole */
    struct Figure { uint32_t slot, part; xsgmid::Mat b, now, moved; xsgmid::Motion way, onward, off; float ms; bool on, offs; };
    struct Tint { uint32_t prim, older; int32_t from; };    /* prims that fade: in b, in a; from: in froms_, -1 vertex by vertex */
    struct Fade { uint32_t part, older; };          /* parts that fade by the blend's fixed alpha (effects): in b, in a */
    struct Track {
        int32_t old = -1;           /* in a->f.parts */
        int cam = -1;               /* -1: none that could be taken apart: it stays as it is */
        bool eye = false;           /* its constants hold where the camera is */
        bool lone_a = false;        /* only the older step has it */
        bool flat = false;          /* no camera, but its own older self: a silhouette, seen from the light */
        int on = 0;                 /* after b: 0 it stays, 1 `onward`, 2 as it went before */
        int off = -1, figure = -1;  /* in offs_, figures_ */
        xsgmid::Motion way, place, onward;
        xsgmid::Mat now;            /* model -> world, as it was asked for last */
    };
    void Known();
    void Figures();
    void Doubt();
    bool Doubted(uint32_t slot) const { return slot - 1 < 64 && doubted_ >> (slot - 1) & 1; }
    const Frame& Put(double t, const xsglook::Eye* eye, int64_t ns);
    void Cameras(std::vector<int>& of_a, std::vector<int>& of_b);
    void Match(const std::vector<int>& of_a, const std::vector<int>& of_b);
    void Alone(const std::vector<int>& of_a);
    void Prims(const EgCamera& a, const EgCamera& b);
    bool Unseen(const Step& s, const Prim& p, const EgCamera& cam, const xsgmid::View& v, std::vector<Corner>& to) const;
    static bool Pieces(const PrimVertex* u, const Corner* there, uint32_t un, const PrimVertex* v, const Corner* here, uint32_t vn, uint32_t* from);
    std::vector<Cam> cams_;
    std::vector<Track> tracks_;     /* one a part of now_ */
    std::vector<Joint> joints_;
    std::vector<Onward> onward_;
    std::vector<Off> offs_;
    xsgmid::Motion cam_off_;        /* the same for the game's own camera */
    bool cam_offs_ = false;
    int64_t off_at_ = 0;
    std::vector<Loose> loose_;
    std::vector<Corner> corners_;
    std::vector<Tint> tints_;
    std::vector<uint32_t> froms_;   /* an effect's vertices in b: which of the older prim's each was, ~0u a new sprite */
    std::vector<Fade> fades_;
    std::vector<Figure> figures_;
    const EgCamera *cam_a_ = nullptr, *cam_b_ = nullptr;    /* the main one's */
    std::vector<Item> items_[3];    /* without what only the older one has, with the scenery of it, with all */
    int main_ = -1, shown_ = 0;
    bool was_on_ = false, stops_ = false;      /* stops: a cut comes in the step after b, nothing goes on beyond b */
    double held_ = -1, last_u_ = 0;            /* Hold: where they stay past b, -1 not held; how far past b the last picture was */
    uint32_t leader_ = 0;                       /* the leader's slot, 0 none */
    uint64_t doubted_ = 0;                      /* the figures that stay at b: Step.doubted, and those whose forecast is unlikely */
    const char* cut_ = nullptr;
    double shift_ = 0;
    Frame now_;
};

struct Moment {
    const Frame* frame = nullptr;                   /* null: there is nothing yet */
    uint32_t older = 0, newer = 0;                  /* EgStep.frame of the steps around it */
    double t = 0, faster = 0;                       /* between them, past 1 on the way to what is next; how much t grows in a ns */
    double sign = 0;                                /* the same number and the same frame: the same picture */
    bool between = false;
    const std::vector<Was>* was = nullptr;          /* one a part of the frame */
    const std::vector<float>* was_joints = nullptr;
};

class Time {
public:
    /* EG_NEXT, EG_LOOK, EG_VIEW: they belong to the step that comes after them. */
    void Message(uint32_t kind, const uint8_t* payload, uint32_t len);
    void Came(StepRef s, const xsgrate::GameClock& c);
    /* What is seen at `ns` (CLOCK_MONOTONIC), asked in order; mouse: the third-person camera's, as it is now (xsg_input.h LookSums). */
    Moment At(int64_t ns, const xsgrate::GameClock& c, const double mouse[2]);
    void Steered(int64_t ns) { steered_ = ns; }     /* when the walking input last changed (xsg_input.h Steered) */
    /* The test link's shot at t between the last two steps (past 1: on to what is next), as a fast screen would show it then; the time goes
       on as it was.  frame null: they are not two of one way. */
    Moment Pinned(double t);
    /* The last Moment has reached the screen: it is what `was` says from now on. */
    void Presented();
    const StepRef& Last() const { return last_; }
    double Delay() const { return delay_; }         /* vblanks from a pad being read to its step being shown */
    uint32_t cuts = 0, misses = 0;     /* misses: the game's own camera went elsewhere than it said */
private:
    void Remember(Moment& m, const Way* way, const StepRef& of);
    std::deque<StepRef> steps_;
    StepRef last_;
    std::shared_ptr<Way> way_;
    std::shared_ptr<Way> pinned_;   /* Pinned's */
    struct Late { double late; uint32_t apart; };
    std::deque<Late> lates_;
    std::vector<Next> next_;
    std::vector<EgView> views_;
    int distrust_ = 0;              /* steps until the game's forecast of its cameras is taken again: it was wrong */
    int missed_ = 0;                /* steps in a row it was wrong in */
    uint8_t doubt_[64] = {}, figure_missed_[64] = {};     /* the same of each figure's (Step.doubted) */
    HudLook look_next_;
    bool knows_ = false;
    xsglook::Eye eye_ = {};       /* of the last moment, */
    bool eyed_ = false;
    xsgmid::Motion eye_off_;        /* and what is still to be let go of it */
    int64_t eye_off_at_ = 0;
    double t_ = 0, shown_was_ = 0, mouse_was_[2] = {0, 0};
    double delay_ = -1, shown_ = 0, distance_ = -1;
    int64_t at_ = 0, steered_ = 0;
    /* as drawn: of the picture presented last, and of the one asked for last */
    struct Drawn { StepRef of; const Way* way = nullptr; std::vector<Was> parts; std::vector<float> joints; } drawn_, asked_;
    std::vector<Was> was_;
};

/* eg_scene.cpp: a frame, or a copy of one with its parts moved, w x h pixels large. */
Vulkan::ImageHandle DrawFrame(const Frame& f, uint32_t w, uint32_t h, const std::vector<Was>* was = nullptr, const std::vector<float>* was_joints = nullptr);

/* [debug] engine_mid = 1: every step made again from the two beside it and measured against its own picture, in the log.  = v,..: those of
   these numbers (EgStep.frame) into native_dir as well, raw: its own, ours, the older one's. */
void MidTest(Vulkan::Device& dev, const StepRef& s, const Vulkan::ImageHandle& picture);

}  // namespace eg

#endif
