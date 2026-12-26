/* Native mouse, the game's side: xsg_mouse.h, port/docs/MOUSE.md. */
#include "xsg_mouse.h"
#include "field_path.h"
#include "field_use.h"
#include "gpu_ipc.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "xsg_rt.h"
#include "xsg_settings.h"
extern void* xglStudioGetCamera2(int camera_id);
extern void xglSoundEffectNormalID(int sound_id, int variant);
extern char CfCameraDefine[];
extern char actor[];   // ActRecord actor[64] (src/main/act_1.h)
extern char MapUnit[]; // MapUnitSlot MapUnit[64] (src/main/map_2.h)
}

extern "C" void* xsg_gpu_shm_base(void);   // gpu_client.cpp
extern "C" int xsg_freecam_yaw(float* yaw); // freecam.c

namespace {

// ActRecord (src/main/act_1.h)
constexpr int kActors = 64;
constexpr size_t kActStride = 0xa70;

constexpr uint32_t kHoverFrames = 20;   // "moved" lasts a third of a second
constexpr int kCarryFrames = 2;         // an unclaimed press stays offered this many more frames

XsgMouse g_m;
uint32_t g_frame = ~0u;
bool g_have;                 // a snapshot was read before
uint32_t g_down[5], g_up[5];
int32_t g_wheel_sum;
uint32_t g_moves;
uint32_t g_last_move;        // the frame the pointer last moved
int g_fresh;                 // presses new this frame (g_m.pressed adds the carried ones)
int g_carry, g_carry_rel;    // presses nobody claimed, offered again next frame (and their releases)
int g_carry_age[5];
int g_claimed;               // presses claimed this frame
bool g_wheel_claimed;        // ... and the wheel (xsg_mouse_claim_wheel): no UP / DOWN of it
int g_log = -1;
bool g_hot;                  // this frame: over something clickable
int g_outline[2];
uint32_t g_use;              // GpuMouse g_use: a door or a terminal under the pointer, for the tag beside it
uint32_t g_hoverable[8];   // ids (bit = id - 1): actors, then hooks' objects
uint32_t g_skip;           // GpuMouse g_skip (xsg_skip_hold), as of g_skip_frame
uint32_t g_skip_frame = ~0u - 100;
char g_caption[256];       // GpuMouse g_caption (xsg_caption_set), as of g_caption_frame
uint32_t g_caption_len;
uint32_t g_caption_frame = ~0u - 100;
bool g_list_seen, g_list_seen_prev;   // a menu had the pointer this frame / the last (xsg_mouse_capture)

// pad taps: masks waiting, one in flight (pressed for 2 reads, released for 2)
unsigned g_tap_q[16];
int g_tap_n;
unsigned g_tap_mask;
int g_tap_left;

// hand cursor: this frame's brightest, and last frame's
int g_hand_x, g_hand_y, g_hand_a = -1, g_hand_depth;
int g_last_hand_x, g_last_hand_y;
bool g_last_hand;

bool Log() {
    if (g_log < 0) g_log = std::getenv("XSG_MOUSE_LOG") != nullptr;
    return g_log != 0;
}

void Tap(unsigned m) {
    if (g_tap_n < 16) g_tap_q[g_tap_n++] = m;
    if (Log()) std::fprintf(stderr, "[mouse] tap %04x (frame %u)\n", m, unsigned(xsg_frame));
}


// The frame that just ended: a rebuilt prompt under a new left press presses its button (even
// over a list); presses nobody claimed are offered again for kCarryFrames frames (the game's
// logic may run every other vblank), then become pad buttons.
void EndFrame() {
    int pressed = g_m.pressed;
    if ((g_fresh & XSG_MB_LEFT) && g_m.ui_kind == XSG_UI_PROMPT && g_m.ui_index) {
        Tap(unsigned(g_m.ui_index));
        pressed &= ~XSG_MB_LEFT;
    }
    // a left click on nothing in an open menu does nothing (it must not confirm its selection)
    const int free = pressed & ~(g_claimed | (g_list_seen ? XSG_MB_LEFT : 0));
    int fall = 0;
    g_carry = 0;
    for (int i = 0; i < 5; ++i) {
        const int b = 1 << i;
        if (!(free & b)) g_carry_age[i] = 0;
        else if (g_carry_age[i] < kCarryFrames) g_carry |= b, g_carry_age[i]++;
        else fall |= b, g_carry_age[i] = 0;
    }
    g_carry_rel = g_m.released & g_carry;
    if ((fall & XSG_MB_LEFT) && g_m.advances) Tap(XSG_PAD_CIRCLE);   // advance text, talk, confirm
    if (fall & XSG_MB_RIGHT) Tap(XSG_PAD_CROSS);                     // back
    if (fall & XSG_MB_MIDDLE) Tap(XSG_PAD_TRIANGLE);
    if (fall & XSG_MB_BACK) Tap(XSG_PAD_L1);
    if (fall & XSG_MB_FORWARD) Tap(XSG_PAD_R1);
    for (int i = 0; i < g_m.wheel && i < 4 && !g_wheel_claimed; ++i) Tap(XSG_PAD_UP);
    for (int i = 0; i < -g_m.wheel && i < 4 && !g_wheel_claimed; ++i) Tap(XSG_PAD_DOWN);
}

void Publish() {
    void* const base = xsg_gpu_shm_base();
    if (!base) return;
    GpuMouse* p = reinterpret_cast<GpuMouse*>(static_cast<uint8_t*>(base) + XSG_GPU_MOUSE_OFF);
    const uint32_t s = p->g_seq;
    __atomic_store_n(&p->g_seq, s + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    p->g_hot = g_hot;
    p->g_outline[0] = g_outline[0];
    p->g_outline[1] = g_outline[1];
    p->g_use = g_use;
    for (int i = 0; i < 8; ++i) p->g_hoverable[i] = g_hoverable[i];
    p->g_skip = xsg_frame - g_skip_frame <= 3 ? g_skip : 0;   // a cutscene at 30 fps calls every other vblank
    const uint32_t cl = xsg_frame - g_caption_frame <= 3 ? g_caption_len : 0;   // stale (paused, skipped, over): none
    std::memcpy(p->g_caption, g_caption, cl);
    p->g_caption_len = cl;
    __atomic_store_n(&p->g_seq, s + 2, __ATOMIC_RELEASE);
}

bool Read(GpuMouse* s) {
    void* const base = xsg_gpu_shm_base();
    if (!base) return false;
    const GpuMouse* p = reinterpret_cast<const GpuMouse*>(static_cast<const uint8_t*>(base) + XSG_GPU_MOUSE_OFF);
    for (int tries = 0; tries < 1000; ++tries) {
        const uint32_t s0 = __atomic_load_n(&p->seq, __ATOMIC_ACQUIRE);
        if (s0 & 1) continue;
        std::memcpy(s, const_cast<const GpuMouse*>(p), sizeof *s);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&p->seq, __ATOMIC_RELAXED) == s0) return true;
    }
    return false;
}

void SyncCounters(const GpuMouse& s) {
    for (int i = 0; i < 5; ++i) g_down[i] = s.down[i], g_up[i] = s.up[i];
    g_wheel_sum = s.wheel;
    g_moves = s.moves;
}

void Update() {
    if (g_frame == xsg_frame) return;
    if (g_frame != ~0u) {
        EndFrame();
        Publish();
    }
    g_hot = false;
    g_outline[0] = g_outline[1] = 0;
    g_use = 0;
    std::memset(g_hoverable, 0, sizeof g_hoverable);
    g_list_seen_prev = g_list_seen;
    g_list_seen = false;
    g_last_hand = g_hand_a >= 0;
    g_last_hand_x = g_hand_x;
    g_last_hand_y = g_hand_y;
    g_hand_a = -1;
    g_frame = xsg_frame;
    g_claimed = 0;
    g_wheel_claimed = false;
    g_fresh = 0;
    GpuMouse s;
    if (!Read(&s)) {   // xsg-gpu gone, or its write kept meeting this read: last frame's pointer, no new events
        if (!xsg_gpu_shm_base()) std::memset(&g_m, 0, sizeof g_m);
        g_m.pressed = g_m.active ? g_carry : 0;
        g_m.released = g_m.active ? g_carry_rel : 0;
        g_m.wheel = 0;
        return;
    }
    std::memset(&g_m, 0, sizeof g_m);
    if (!g_have) {   // the first snapshot: counters as they are, no events
        SyncCounters(s);
        g_have = true;
    }
    if (!s.active) {   // counters still advance, so nothing pressed meanwhile replays later
        SyncCounters(s);
        g_carry = g_carry_rel = 0;
        return;
    }
    g_m.active = 1;
    g_m.x = s.x >> 4;
    g_m.y = s.y >> 4;
    g_m.held = int(s.held);
    for (int i = 0; i < 5; ++i) {
        if (s.down[i] != g_down[i]) g_fresh |= 1 << i;
        if (s.up[i] != g_up[i]) g_m.released |= 1 << i;
    }
    g_m.pressed = g_fresh | g_carry;
    g_m.released |= g_carry_rel;
    g_m.wheel = s.wheel - g_wheel_sum;
    // "moved": within the last third of a second, so a menu that takes input every other frame
    // (or opens a moment later) still follows a pointer that just moved
    if (s.moves != g_moves) g_last_move = xsg_frame;
    if (s.wheel != g_wheel_sum) g_last_move = xsg_frame - 1000;   // the wheel moved the cursor: hover waits for motion
    g_m.moved = xsg_frame - g_last_move < kHoverFrames;
    SyncCounters(s);
    g_m.hover = (s.flags & 1) != 0;
    g_m.advances = (s.flags & 2) != 0;
    g_m.field = int(s.field);
    g_m.run_radius = int(s.walk_radius ? s.walk_radius : 96);
    g_m.pick = s.pick;
    g_m.over_ui = int(s.ui_over);
    if (Log()) {
        static int lp = -99;
        if (s.pick != lp) lp = s.pick, std::fprintf(stderr, "[mouse] pick %d (frame %u)\n", s.pick, unsigned(xsg_frame));
    }
    g_m.ui_kind = s.ui_kind;
    g_m.ui_index = s.ui_index;
    if (Log() && (g_m.pressed || g_m.wheel))
        std::fprintf(stderr, "[mouse] frame %u at %d,%d pressed %x (carried %x) wheel %d ui %d/%d\n", unsigned(xsg_frame), g_m.x,
                     g_m.y, g_m.pressed, g_carry, g_m.wheel, g_m.ui_kind, g_m.ui_index);
}

// --- field: the camera's projection (MMathRotTransPers: row vector * viewMatrix, /w, *scale + offset)
struct V2 { float x, y; bool ok; };
V2 Project(const uint8_t* cam, float x, float y, float z) {
    const float* m = reinterpret_cast<const float*>(cam + 0x470);
    const float* off = reinterpret_cast<const float*>(cam + 0x70);
    const float* sc = reinterpret_cast<const float*>(cam + 0x80);
    const float v[4] = {x, y, z, 1.0f};
    float r[4];
    for (int c = 0; c < 4; ++c) r[c] = v[0] * m[c] + v[1] * m[4 + c] + v[2] * m[8 + c] + v[3] * m[12 + c];
    // behind the camera (w <= 0) a point lands mirrored on screen: a door behind the camera in cf1751 then had a
    // column across the whole picture and took every click
    if (!(r[3] > 1e-5f)) return {0, 0, false};
    // GS coordinates: 2048 is the frame's centre and scale (2048, -1792) already gives pixels -> 512 x 448
    const float gx = r[0] / r[3] * sc[0] + off[0] - 2048.0f + 256.0f, gy = r[1] / r[3] * sc[1] + off[1] - 2048.0f + 224.0f;
    return {gx, gy, std::isfinite(gx) && std::isfinite(gy)};
}

// Project's inverse onto the level y: where on her floor the pointer (gx, gy) points.  The click's spot by it: the ground's
// screen Jacobian at her (what holding steers by) is off by metres at the far end of a room under the game's perspective
bool Unproject(const uint8_t* cam, float gx, float gy, float y, float* x, float* z) {
    const float* m = reinterpret_cast<const float*>(cam + 0x470);
    const float* off = reinterpret_cast<const float*>(cam + 0x70);
    const float* sc = reinterpret_cast<const float*>(cam + 0x80);
    if (sc[0] == 0 || sc[1] == 0) return false;
    const float X = (gx - off[0] + 2048.0f - 256.0f) / sc[0], Y = (gy - off[1] + 2048.0f - 224.0f) / sc[1];
    // r[c] - X r[3] = 0 and r[1] - Y r[3] = 0, linear in x and z
    const float a = m[0] - X * m[3], b = m[8] - X * m[11], e = -(y * (m[4] - X * m[7]) + m[12] - X * m[15]);
    const float c = m[1] - Y * m[3], d = m[9] - Y * m[11], f = -(y * (m[5] - Y * m[7]) + m[13] - Y * m[15]);
    const float det = a * d - b * c;
    if (std::fabs(det) < 1e-9f) return false;
    *x = (e * d - b * f) / det, *z = (a * f - e * c) / det;
    return *x * m[3] + y * m[7] + *z * m[11] + m[15] > 1e-5f && std::isfinite(*x) && std::isfinite(*z);   // ahead of the camera
}

// The pointer's ray, from just ahead of the camera to `below` metres under the level y: where a click lands on a floor over or
// under hers (a gallery, the stairs down from the spaceport's ship) is its first crossing of the walk mesh
bool Ray(const uint8_t* cam, float gx, float gy, float y, float below, float* a, float* b) {
    const float* m = reinterpret_cast<const float*>(cam + 0x470);
    float x0, z0, x1, z1;
    if (!Unproject(cam, gx, gy, y, &x0, &z0) || !Unproject(cam, gx, gy, y - 1.0f, &x1, &z1)) return false;
    // w (the depth) along the ray, from the first point by the metre downward: start where it is just ahead of the camera
    const float w0 = x0 * m[3] + y * m[7] + z0 * m[11] + m[15];
    const float w1 = x1 * m[3] + (y - 1.0f) * m[7] + z1 * m[11] + m[15];
    if (!(w1 > w0)) return false;
    const float from = std::max(-below, (1e-3f - w0) / (w1 - w0));
    a[0] = x0 + (x1 - x0) * from, a[1] = y - from, a[2] = z0 + (z1 - z0) * from;
    b[0] = x0 + (x1 - x0) * below, b[1] = y - below, b[2] = z0 + (z1 - z0) * below;
    return true;
}

// click-to-walk / walk-and-use state
struct Walk {
    bool on = false;
    float tx = 0, tz = 0;    // world target
    float ty = 0;            // ... its height (a person on a gallery over her floor)
    FieldUse use;            // what to use there (field_use.h; kind 0: a spot)
    uint32_t start = 0, best_t = 0, face = 0;   // face: when she arrived and turned to it (0: still walking)
    uint32_t leg = 0;             // when she set out for the point she walks to now
    float best = 1e9f;
    float way[XSG_PATH_MAX][3];   // the points to walk through (field_path.c: x, z, how near she turns to the next), the last where she stops
    int ways = 0, at = 0;         // how many, and the one she walks to now
    bool again = false;           // planned again once, after she got stuck
} g_walk;
uint32_t g_press_frame;
bool g_pressing;
bool g_dragged;
// a right click in the field: she turns toward the pointer for kShotTurn frames, then SQUARE shoots
constexpr uint32_t kShotTurn = 4;
uint32_t g_shot;           // when the turn began (0: none)
float g_shot_x, g_shot_z;  // the pointer from her feet, in world x / z
// on a ladder (xsg_mouse_ladder): the left button's press, and a click's way kept until she is off
struct Ladder {
    bool pressing = false, on = false;
    uint32_t press = 0;
    int up = 0, side = 0;
} g_ladder;

// the usable thing under the pointer (field_use.cpp), none over the HUD
FieldUse UseAt(const uint8_t* cam, const float* player) {
    return g_m.over_ui ? FieldUse() : FieldUseAt(cam, player, g_m.pick, float(g_m.x), float(g_m.y));
}

int g_cur_tag;                    // object ids: the actor (+ 1) whose models are entered now
unsigned char g_slot_tag[512];    // ... and of each model slot this frame (act_2.c, nml_model_set.c)
uint32_t g_id_frame[256];         // ... and the frame each id last drew (field_use.cpp: an invisible one has no pixels)

}  // namespace

bool FieldProject(const uint8_t* cam, float x, float y, float z, float* sx, float* sy) {
    const V2 p = Project(cam, x, y, z);
    *sx = p.x, *sy = p.y;
    return p.ok;
}
bool FieldIdDrawn(int id) { return id > 0 && id < 256 && xsg_frame - g_id_frame[id] <= 4; }

extern "C" {

void xsg_mouse_hot(void) { Update(); g_hot = true; }

int xsg_mouse_actor_index(const void* a) {
    const std::ptrdiff_t off = static_cast<const char*>(a) - actor;
    return (a && off >= 0 && off < std::ptrdiff_t(kActors * kActStride) && off % std::ptrdiff_t(kActStride) == 0)
               ? int(off / std::ptrdiff_t(kActStride))
               : -1;
}
void xsg_mouse_model_actor(const void* a) { g_cur_tag = xsg_mouse_actor_index(a) + 1; }
void xsg_mouse_object_begin(int id) { g_cur_tag = id >= XSG_OBJ_FIRST && id <= XSG_OBJ_LAST ? id : 0; }
void xsg_mouse_object_end(void) { g_cur_tag = 0; }
void xsg_mouse_unit_begin(int index) { g_cur_tag = index >= 0 && index < 64 ? XSG_OBJ_UNIT + index : 0; }

int xsg_mouse_object_pick(const int* ids, int n, int sel) {
    Update();
    if (!g_m.active || n <= 0) return sel;
    g_list_seen = true;   // a click off the objects does nothing
    int best = -1;
    if (!g_m.over_ui && g_m.pick > 0)
        for (int i = 0; i < n; ++i)
            if (ids[i] > 0 && ids[i] == g_m.pick) best = i;
    for (int i = 0; i < n; ++i)   // the renderer outlines these under the pointer at once
        if (ids[i] > 0) xsg_mouse_hoverable(ids[i] - 1);
    g_outline[0] = sel >= 0 && sel < n && ids[sel] > 0 ? ids[sel] : 0;
    g_outline[1] = best >= 0 && best != sel ? ids[best] : 0;
    if (best < 0) return sel;
    g_hot = true;
    if (xsg_mouse_click(XSG_MB_LEFT)) {
        if (Log()) std::fprintf(stderr, "[mouse] object %d (choice %d of %d) clicked, current %d\n", ids[best], best, n, sel);
        if (best == sel) Tap(XSG_PAD_CIRCLE);   // the current one again: confirm
        return best;
    }
    return best != sel && g_m.hover && g_m.moved ? best : sel;
}
void xsg_mouse_model_slot(int slot) {
    if (slot >= 0 && slot < 512) g_slot_tag[slot] = static_cast<unsigned char>(g_cur_tag);
    if (g_cur_tag > 0 && g_cur_tag < 256) g_id_frame[g_cur_tag] = xsg_frame;
}
int xsg_mouse_model_tag(int slot) { return slot >= 0 && slot < 512 ? g_slot_tag[slot] : 0; }

void xsg_mouse_outline(int selected_actor, int hovered_actor) {
    Update();
    g_outline[0] = selected_actor >= 0 ? selected_actor + 1 : 0;
    g_outline[1] = hovered_actor >= 0 ? hovered_actor + 1 : 0;
}
void xsg_mouse_hoverable(int actor_index) {
    Update();
    if (actor_index >= 0 && actor_index < 256) g_hoverable[actor_index >> 5] |= 1u << (actor_index & 31);
}

const XsgMouse* xsg_mouse(void) {
    Update();
    return &g_m;
}

int xsg_mouse_in(int x, int y, int w, int h) {
    Update();
    if (!g_m.active) return 0;
    const int px = g_m.x;
    const bool in = px >= x && px < x + w && g_m.y >= y && g_m.y < y + h;
    if (in) g_hot = true;
    return in;
}

int xsg_mouse_click(int button) {
    Update();
    if (!(g_m.pressed & button) || (g_claimed & button)) return 0;
    g_claimed |= button;
    return 1;
}

void xsg_mouse_claim(int button) {
    Update();
    g_claimed |= button;
}

void xsg_mouse_claim_wheel(void) {
    Update();
    g_wheel_claimed = true;
}

void xsg_mouse_capture(void) {
    Update();
    if (g_m.active) g_list_seen = true;
}

void xsg_mouse_tap(unsigned mask) { Tap(mask); }

void xsg_caption_set(const char* utf8) {
    size_t n = utf8 ? std::strlen(utf8) : 0;
    if (n > sizeof g_caption) n = sizeof g_caption;
    std::memcpy(g_caption, utf8, n);
    g_caption_len = uint32_t(n);
    g_caption_frame = xsg_frame;
}

int xsg_skip_hold(unsigned held) {
    constexpr uint32_t kSkipHold = 60;      // vblanks (1 s) of holding
    constexpr uint32_t kSkipShow = 180;     // the prompt shows for 3 s after any input
    static uint32_t start, last_input = ~0u - 1000;
    static bool down;                       // a hold in progress, since `start`
    bool fresh = false;                     // ... that began this frame
    static bool rearm;                      // after a skip: released first (a held button skips one scene)
    constexpr uint32_t kSkipGone = 90;      // vblanks the button stays away after a skip (its fade-out)
    static uint32_t skipped_at = ~0u - 1000, last_call = ~0u - 1000;
    static bool gone;                       // hidden after a skip
    Update();
    if (xsg_frame - skipped_at < kSkipGone) {   // the skip is under way: the button is gone (scenes may follow
                                                // at once, so only for a while)
        last_call = xsg_frame;
        gone = true;
        g_skip = 0;
        g_skip_frame = xsg_frame;
        return 0;
    }
    // a skippable scene starts (not called for a while), or one still plays after a skip's pause:
    // the button stays hidden until a button press or mouse movement during the scene (#8); input
    // from before the scene (the press that ended the last line) does not count
    if (xsg_frame - last_call > 10 || gone) last_input = xsg_frame - kSkipShow;
    last_call = xsg_frame;
    gone = false;
    bool on_button = false;
    if (g_m.active && g_m.ui_kind == XSG_UI_SKIP) {
        xsg_mouse_claim(XSG_MB_LEFT);       // a click on the button never advances the scene
        on_button = (g_m.held & XSG_MB_LEFT) != 0;
    }
    const bool shown = xsg_frame - last_input < kSkipShow;  // the prompt was up before this frame's input
    const char* how = xsg_cfg("game.skip");                  // press: a press skips once the prompt is up (the first shows it)
    const bool press = how && !std::strcmp(how, "press");
    bool holding = (held & XSG_PAD_TRIANGLE) || on_button;
    if (!holding) rearm = false;
    if (rearm) holding = false;
    if (held || g_m.pressed || g_m.moved) last_input = xsg_frame;
    if (!holding) down = false;
    else if (!down) down = true, start = xsg_frame, fresh = true;
    const uint32_t t = down ? xsg_frame - start : 0;
    const uint32_t progress = down ? std::min<uint32_t>(255, t * 255 / kSkipHold) : 0;
    g_skip = progress | 0x100u | (xsg_frame - last_input < kSkipShow ? 0x200u : 0);
    g_skip_frame = xsg_frame;
    if (down && (t >= kSkipHold || (press && fresh && (shown || on_button)))) {
        down = false;
        rearm = true;
        skipped_at = xsg_frame;
        last_input = xsg_frame - kSkipShow;   // the hold's own input does not bring it back
        g_skip = 0;
        if (std::getenv("XSG_MOUSE_LOG")) std::fprintf(stderr, "[mouse] skip held (frame %u)\n", xsg_frame);
        return 1;
    }
    return 0;
}

int xsg_mouse_grid(int x, int y, int w, int pitch, int cols, int first_row, int visible, int count, int sel, int* activate) {
    Update();
    if (activate) *activate = 0;
    if (!g_m.active || pitch <= 0 || count <= 0 || cols <= 0 || w <= 0) return sel;
    g_list_seen = true;
    const int px = g_m.x;
    if (px < x || px >= x + w || g_m.y < y) return sel;
    const int r = (g_m.y - y) / pitch, c = (px - x) * cols / w;
    if (r >= visible || c >= cols) return sel;
    const int item = (first_row + r) * cols + c;
    if (item < 0 || item >= count) return sel;
    g_hot = true;
    if (xsg_mouse_click(XSG_MB_LEFT)) {
        if (activate) *activate = 1;
        if (Log()) std::fprintf(stderr, "[mouse] grid %d,%d %dx%d (%d cols): click on item %d of %d\n", x, y, w, pitch, cols, item, count);
        return item;
    }
    if (g_m.moved && g_m.hover) return item;
    return sel;
}

int xsg_mouse_list(int x, int y, int w, int pitch, int first, int visible, int count, int sel, int* activate) {
    return xsg_mouse_grid(x, y, w, pitch, 1, first, visible, count, sel, activate);
}

int xsg_mouse_ui_pick(int kind, int count, int sel, int* activate) {
    Update();
    if (activate) *activate = 0;
    if (!g_m.active) return sel;
    g_list_seen = true;
    if (g_m.ui_kind != kind || g_m.ui_index < 0 || g_m.ui_index >= count) return sel;
    g_hot = true;
    const bool click = xsg_mouse_click(XSG_MB_LEFT);
    const int now = click || (g_m.moved && g_m.hover) ? g_m.ui_index : sel;
    if (now != sel && !activate) xglSoundEffectNormalID(3, 0);
    if (click) {
        if (activate) *activate = 1;
        else Tap(XSG_PAD_CIRCLE);
    }
    return now;
}

int xsg_mouse_rects(const short (*r)[4], int n, int sel) {
    Update();
    if (!g_m.active) return sel;
    g_list_seen = true;   // a screen of choices has the pointer: a click off them does nothing
    int hit = -1;
    for (int i = 0; i < n; ++i)
        if (r[i][2] > 0 && xsg_mouse_in(r[i][0], r[i][1], r[i][2], r[i][3])) hit = i;
    if (hit < 0) return sel;
    g_hot = true;
    if (xsg_mouse_click(XSG_MB_LEFT)) {
        if (Log()) std::fprintf(stderr, "[mouse] rects: click on %d of %d\n", hit, n);
        Tap(XSG_PAD_CIRCLE);
        return hit;
    }
    return g_m.moved && g_m.hover ? hit : sel;
}

int xsg_mouse_grid_pick(int x, int y, int w, int pitch, int cols, int first_row, int visible, int count, int sel) {
    int act = 0;
    const int ns = xsg_mouse_grid(x, y, w, pitch, cols, first_row, visible, count, sel, &act);
    if (ns != sel) xglSoundEffectNormalID(3, 0);
    if (act) Tap(XSG_PAD_CIRCLE);   // confirm through the caller's own CIRCLE
    return ns;
}

void xsg_mouse_hand(int x, int y, int alpha, int depth) {
    Update();
    if (alpha < 0x40 || alpha < g_hand_a) return;
    if (x < 0 || x >= 512 || y < 0 || y >= 448) return;   // parked off screen (a window slid away)
    if (alpha == g_hand_a && depth > g_hand_depth) return;  // a popup's hand over a list's parked one
    g_hand_a = alpha;
    g_hand_depth = depth;
    g_hand_x = x;
    g_hand_y = y;
}

int xsg_mouse_last_hand(int* x, int* y) {
    Update();
    if (!g_last_hand) return 0;
    *x = g_last_hand_x;
    *y = g_last_hand_y;
    return 1;
}

unsigned xsg_mouse_pad_buttons(void) {
    Update();
    if (!g_tap_left && g_tap_n) {
        g_tap_mask = g_tap_q[0];
        std::memmove(g_tap_q, g_tap_q + 1, sizeof(unsigned) * size_t(--g_tap_n));
        g_tap_left = 4;
    }
    if (!g_tap_left) return 0;
    return g_tap_left-- > 2 ? g_tap_mask : 0;
}

unsigned xsg_mouse_tapping(void) { return g_tap_left ? g_tap_mask : 0; }

void xsg_mouse_pad_used(void) {
    Update();
    g_last_move = xsg_frame - 1000;   // the keyboard / pad moved the cursor: hover waits for motion
    g_m.moved = 0;
}

void xsg_mouse_field_cancel(void) {
    g_walk.on = false;
    g_pressing = false;
    g_shot = 0;
    g_ladder = {};
}

int xsg_mouse_ladder(const float* pos, int lateral_z, int pad_used, int* up, int* side) {
    Update();
    if (g_walk.on) xsg_mouse_field_cancel();   // a click-walk that took her onto the ladder is done
    if (pad_used || !g_m.active || !g_m.field || g_list_seen || g_list_seen_prev) { g_ladder = {}; return 0; }
    if (float yaw; xsg_freecam_yaw(&yaw)) { g_ladder = {}; return 0; }   // the third-person camera has the mouse
    const uint8_t* cam = static_cast<const uint8_t*>(xglStudioGetCamera2(0));
    if (!cam) return 0;
    // her feet, her head and a metre along the ladder's wall, on screen
    const V2 feet = Project(cam, pos[0], pos[1], pos[2]), head = Project(cam, pos[0], pos[1] + 1.6f, pos[2]);
    const V2 lat = Project(cam, pos[0] + (lateral_z ? 0.0f : 1.0f), pos[1], pos[2] + (lateral_z ? 1.0f : 0.0f));
    if (!feet.ok || !head.ok || !lat.ok) return 0;
    // by her own up on screen (feet to head), which a camera looking down at a slant tilts: above her head climbs, below
    // her feet goes down, more than 12 game pixels off that line to the wall's one side or the other steps off there
    const auto at = [&](int* u, int* s) {
        const float vx = head.x - feet.x, vy = head.y - feet.y, vl = std::sqrt(vx * vx + vy * vy);
        if (vl < 1e-3f) { *u = *s = 0; return; }
        const float mx = float(g_m.x) - feet.x, my = float(g_m.y) - feet.y;
        const float high = (mx * vx + my * vy) / vl, off = (mx * vy - my * vx) / vl;     // along her up, across it
        const float lat_off = ((lat.x - feet.x) * vy - (lat.y - feet.y) * vx) / vl;     // the wall's way, across it
        *u = high > vl ? 1 : high < 0.0f ? -1 : 0;
        *s = std::fabs(off) > 12.0f && std::fabs(lat_off) > 1e-3f ? (off * lat_off > 0.0f ? 1 : -1) : 0;
    };
    if ((g_m.pressed & XSG_MB_LEFT) && !g_m.over_ui && !(g_claimed & XSG_MB_LEFT)) {
        g_claimed |= XSG_MB_LEFT;
        g_ladder = {};
        g_ladder.pressing = true;
        g_ladder.press = xsg_frame;
    }
    if (g_ladder.pressing && (g_m.held & XSG_MB_LEFT)) {
        if (xsg_frame - g_ladder.press <= 10) return 0;   // a click, perhaps
        at(up, side);                                    // held: where the pointer is now
        return 1;
    }
    if (g_ladder.pressing && (g_m.released & XSG_MB_LEFT)) {
        g_ladder.pressing = false;
        if (xsg_frame - g_ladder.press <= 10) {           // a click: that way until she is off
            at(&g_ladder.up, &g_ladder.side);
            g_ladder.on = g_ladder.up || g_ladder.side;
        }
    }
    if (!g_ladder.on) return 0;
    *up = g_ladder.up, *side = g_ladder.side;
    return 1;
}

// The way to the walk's target (field_path.c): once per click, and once more when something stops her on it
static void Plan(const float* pos, bool blocked) {
    const FieldUse& u = g_walk.use;
    const bool unit = u.kind == kUseSymbol || u.kind == kUseBox || u.kind == kUseDoor;
    int straight = 1;
    g_walk.ways = xsg_path_plan(reinterpret_cast<const char*>(pos) - 0x10, g_walk.tx, g_walk.ty, g_walk.tz,   // the leader's actor
                                u.kind == kUsePerson ? u.index : -1, unit ? u.index : -1, blocked, g_walk.way, &straight);
    g_walk.at = 0;
    g_walk.best = 1e9f, g_walk.best_t = g_walk.leg = xsg_frame;
    if (!g_walk.ways && u.kind) g_walk.face = xsg_frame;   // as near as she gets already: turn to it
}

int xsg_mouse_field_stick(const float* pos, signed char* sx, signed char* sy) {
    Update();
    g_ladder = {};   // she walks: off any ladder
    if (!g_m.active || !g_m.field) { xsg_mouse_field_cancel(); return 0; }
    // a menu list live now or in the last frame has the pointer (a choice over the field)
    if (g_list_seen || g_list_seen_prev) { xsg_mouse_field_cancel(); return 0; }
    // the third-person camera has the mouse to itself (xsg_input.cpp LookMouse)
    if (float yaw; xsg_freecam_yaw(&yaw)) { xsg_mouse_field_cancel(); return 0; }
    const uint8_t* cam = static_cast<const uint8_t*>(xglStudioGetCamera2(0));
    if (!cam) return 0;
    const float yaw = *reinterpret_cast<const float*>(CfCameraDefine + 0x34);
    // the ground's screen Jacobian at the player (a metre along x and z)
    const V2 p0 = Project(cam, pos[0], pos[1], pos[2]);
    const V2 px = Project(cam, pos[0] + 1, pos[1], pos[2]);
    const V2 pz = Project(cam, pos[0], pos[1], pos[2] + 1);
    if (!p0.ok || !px.ok || !pz.ok) return 0;
    const float a = px.x - p0.x, b = pz.x - p0.x, c = px.y - p0.y, d = pz.y - p0.y;
    const float det = a * d - b * c;
    if (std::fabs(det) < 1e-4f) return 0;
    // the pointer (centre anchor: the picture) relative to the player's feet, in world x / z
    const float mx = float(g_m.x) - p0.x, my = float(g_m.y) - p0.y;
    const float wx = (d * mx - b * my) / det, wz = (-c * mx + a * my) / det;
    const float sdist = std::sqrt(mx * mx + my * my);
    FieldUseIds(pos, g_hoverable);   // what the renderer outlines at once under the pointer
    {   // a usable thing under the pointer: the hand cursor and an outline around its model
        const FieldUse u = UseAt(cam, pos);
        if (u.kind) {
            g_hot = true;
            g_outline[1] = u.id;
            g_use = u.kind == kUseDoor ? 1 : u.kind == kUseSpot ? 2 : 0;
        }
    }

    // press / release: a short click goes somewhere (or uses what it is on), holding walks
    if ((g_m.pressed & XSG_MB_LEFT) && !g_m.over_ui && !(g_claimed & XSG_MB_LEFT)) {
        g_claimed |= XSG_MB_LEFT;
        g_pressing = true;
        g_dragged = false;
        g_press_frame = xsg_frame;
        g_walk.on = false;
    }
    if (g_pressing && (g_m.held & XSG_MB_LEFT) && (xsg_frame - g_press_frame > 10)) g_dragged = true;
    if (g_pressing && (g_m.released & XSG_MB_LEFT)) {
        g_pressing = false;
        const FieldUse u = g_dragged ? FieldUse() : UseAt(cam, pos);
        // hold mode: a click on nothing usable does nothing (never CIRCLE: that would use whatever she faces)
        if (!g_dragged && (u.kind || g_m.field != 1)) {
            g_walk.on = true;
            g_walk.use = u;
            g_walk.tx = u.kind ? u.x : pos[0] + wx, g_walk.tz = u.kind ? u.z : pos[2] + wz;
            g_walk.ty = u.kind == kUsePerson ? *reinterpret_cast<const float*>(actor + u.index * 0xA70 + 0x14)
                      : u.kind == kUseSymbol || u.kind == kUseBox || u.kind == kUseDoor
                          ? *reinterpret_cast<const float*>(MapUnit + u.index * 0x300 + 0x14)
                          : pos[1];
            if (float a[3], b[3], hit[3]; !u.kind && Ray(cam, float(g_m.x), float(g_m.y), pos[1], 20.0f, a, b) &&
                                          xsg_path_hit(reinterpret_cast<const char*>(pos) - 0x10, a, b, hit))
                g_walk.tx = hit[0], g_walk.ty = hit[1], g_walk.tz = hit[2];
            else if (!u.kind)
                Unproject(cam, float(g_m.x), float(g_m.y), pos[1], &g_walk.tx, &g_walk.tz);
            g_walk.start = g_walk.best_t = xsg_frame;
            g_walk.face = 0;
            g_walk.best = 1e9f;
            g_walk.again = false;
            if (Log()) std::fprintf(stderr, "[mouse] walk to %.2f,%.2f (use kind %d #%d)\n", g_walk.tx, g_walk.tz, u.kind, u.index);
            Plan(pos, false);
            if (!g_walk.ways && !u.kind) g_walk.on = false;   // nowhere nearer to go
        }
    }
    // right press: turn to the pointer and shoot (crates, statues, the Gnosis attack's rescues); the overhead camera
    // leaves the mouse no other way to aim, the third-person one sends SQUARE itself (xsg_input.cpp LookMouse)
    if ((g_m.pressed & XSG_MB_RIGHT) && !g_m.over_ui && !(g_claimed & XSG_MB_RIGHT)) {
        g_claimed |= XSG_MB_RIGHT;
        g_walk.on = g_pressing = false;
        g_shot = xsg_frame;
        g_shot_x = sdist < 6.0f ? 0 : wx, g_shot_z = sdist < 6.0f ? 0 : wz;   // on her: the way she faces
    }
    float dx, dz, mag;
    if (g_shot) {
        if (xsg_frame - g_shot >= kShotTurn || (g_shot_x == 0 && g_shot_z == 0)) {
            Tap(XSG_PAD_SQUARE);
            g_shot = 0;
            *sx = 0, *sy = 0;
            return 1;
        }
        dx = g_shot_x, dz = g_shot_z;
        mag = 72.0f;
    } else if (g_pressing && g_dragged && (g_m.held & XSG_MB_LEFT)) {   // hold: toward the pointer
        if (sdist < 6.0f) { *sx = 0, *sy = 0; return 1; }
        dx = wx, dz = wz;
        mag = sdist < float(g_m.run_radius) ? 72.0f : 127.0f;
    } else if (g_walk.on) {
        const FieldUse& u = g_walk.use;
        if (u.kind && (!FieldUseStill(u, pos) || FieldUseReady(u, pos))) {   // gone, or CIRCLE now uses just it
            const bool use = FieldUseStill(u, pos);
            if (use) Tap(XSG_PAD_CIRCLE);
            if (Log()) std::fprintf(stderr, "[mouse] walk ends: %s after %u frames\n", use ? "used" : "gone", unsigned(xsg_frame - g_walk.start));
            g_walk.on = false;
            return 0;
        }
        if (g_walk.face) {   // arrived: turn to it (a step into it; a symbol is stood on), then give up quietly
            if (xsg_frame - g_walk.face > 24) {
                if (Log()) std::fprintf(stderr, "[mouse] walk ends: not usable from here\n");
                g_walk.on = false;
                return 0;
            }
            if (u.kind == kUseSymbol) { *sx = 0, *sy = 0; return 1; }
            dx = u.fx - pos[0], dz = u.fz - pos[2];
            mag = 72.0f;
        } else {
            float dist, left = 0;
            for (;;) {   // past a corner of the way (near enough: she cuts it short): on to the next point
                dx = g_walk.way[g_walk.at][0] - pos[0], dz = g_walk.way[g_walk.at][1] - pos[2];
                dist = std::sqrt(dx * dx + dz * dz);
                if (g_walk.at >= g_walk.ways - 1 || dist >= g_walk.way[g_walk.at][2]) break;
                ++g_walk.at;
                g_walk.best = 1e9f, g_walk.best_t = g_walk.leg = xsg_frame;
            }
            const bool last = g_walk.at >= g_walk.ways - 1;
            // the end of a way longer than the table holds (field_path.c keeps its first points): the rest from here
            if (last && g_walk.ways == XSG_PATH_MAX && dist < 0.35f) {
                Plan(pos, false);
                *sx = 0, *sy = 0;
                return 1;
            }
            if (dist < g_walk.best - 0.05f) g_walk.best = dist, g_walk.best_t = xsg_frame;
            const bool stuck = xsg_frame - g_walk.best_t > 40 || xsg_frame - g_walk.leg > 600;
            // stopped by something the plan did not know of (not just short of what she walks up to): once more, round it
            if (stuck && !g_walk.again && (!last || dist > 1.0f)) {
                if (Log()) std::fprintf(stderr, "[mouse] walk blocked at point %d of %d, %.2f away: once more\n", g_walk.at + 1, g_walk.ways, dist);
                g_walk.again = true;
                Plan(pos, true);
                if (!g_walk.ways && !u.kind) {
                    g_walk.on = false;
                    return 0;
                }
                *sx = 0, *sy = 0;
                return 1;
            }
            if ((last && dist < (u.kind ? u.arrive : 0.35f)) || stuck) {
                if (Log()) std::fprintf(stderr, "[mouse] walk arrives: %.2f away from point %d of %d after %u frames\n", dist, g_walk.at + 1, g_walk.ways, unsigned(xsg_frame - g_walk.start));
                if (!u.kind) {
                    g_walk.on = false;
                    return 0;
                }
                g_walk.face = xsg_frame;
                *sx = 0, *sy = 0;
                return 1;
            }
            for (int k = g_walk.at + 1; k < g_walk.ways; ++k)
                left += std::hypot(g_walk.way[k][0] - g_walk.way[k - 1][0], g_walk.way[k][1] - g_walk.way[k - 1][1]);
            mag = dist + left > 2.5f ? 127.0f : 72.0f;
        }
    } else {
        return 0;
    }
    // world direction -> the stick (GameCfPlayerMove: angle = atan2(x, y) + yaw)
    const float ang = std::atan2(dx, dz) - yaw;
    if (Log() && xsg_frame % 15 == 0)
        std::fprintf(stderr, "[mouse] field: player %.2f,%.2f,%.2f at %.0f,%.0f (J %.1f %.1f %.1f %.1f) d %.2f,%.2f yaw %.2f ang %.2f\n",
                     pos[0], pos[1], pos[2], p0.x, p0.y, a, b, c, d, dx, dz, yaw, ang);
    *sx = static_cast<signed char>(std::lround(std::sin(ang) * mag));
    *sy = static_cast<signed char>(std::lround(std::cos(ang) * mag));
    return 1;
}

}  // extern "C"
