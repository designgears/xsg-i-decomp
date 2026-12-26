/*
 * [renderer] engine = new, the game's side of time (eg_next.h): xgl_render.c says when the pad is read and when a picture is built.
 *
 * The next pose of a figure is made by the game's own functions: the motion's clock was moved on right after the pose was taken, so asking
 * for a pose once more gives the next one.  All that this writes to is kept before and put back afterwards (all of the game's memory compared
 * before and after, 2026-12-25: no difference but in the emulated registers and in what other threads write).
 */
#include "eg_next.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <ctime>
#include <vector>

#include "eg_ipc.h"
#include "gpu_client.h"

extern "C" {
#include "vu0.h"
#include "xsg_settings.h"
extern volatile unsigned xsg_frame;
extern HudShared* xsg_hud_shared(void);
extern int xsg_freecam_next(const float* feet, HudLook* to);
extern unsigned char GameLoopState[], actor[];
extern struct { unsigned char *origin, *cursor; unsigned bound; } *actMatrixHeap;       /* act_1.c: where all pose buffers lie */
extern void ACT_updateMotion(void* actor);
extern void JNT_animSetFlags(int flags), JNT_setFlags(int flags), JNT_setModel(void* model, void* move), JNT_setMatrix(void* matrices), JNT_setModelMatrix(void);
extern void MATRIX_convert4(void* to, const void* from);
extern unsigned char tcamera[], asStudioSource[], CfCameraDefine[];
extern void* pCurrentStudio;
extern int camDisp;
extern void TCAMERA_update(void), GameCamera(void), xglStudioMove(void), xsg_play_camera(void);
extern int xsg_freecam_on(void);
extern unsigned xsg_wide_show(void);     /* wide_frame.c */
extern "C" unsigned xsg_scene_shape(void);       /* scene_shape.c */
extern "C" void xsg_scene_shape_next(void);
extern "C" int xsg_scene_cutscene(void);         /* scene_shape.c */
extern char xsg_room_scene[16];         /* rooms.c */
extern unsigned xsg_eg_cameras;     /* PLAY_ctrl 1, TCAMERA_update 2, game.c's GameCamera 4: they have moved the cameras in this step */
extern unsigned xsg_eg_steered;     /* GameCfPlayerMove has turned the player in this step */
}

namespace {
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;

/* an actor (src/main/act_2.h) */
enum { kActors = 64, kSize = 0xa70, kPosition = 0x10, kRotation = 0x50, kInUse = 0x84, kKind = 0x82, kClock = 0x6f0, kJoints = 0x824, kJointsWas = 0x828, kModel = 0x8d0,
       kMove = 0x8d8, kParent = 0x8fc, kChildren = 0x900, kAim = 0x9e4 };
/* a model: how many matrices of its own and of its skin, and where: its own, their inverses, the skin's rest pose, the skin's, one after the other */
enum { kParts = 0x40, kSamples = 0x48, kMatrices = 0x50 };
u8* const kScratch = reinterpret_cast<u8*>(std::uintptr_t(0x70000000));
constexpr u32 kScratchSize = 0x4000;

template <class T> T Get(const void* p, std::size_t off) { T v; std::memcpy(&v, static_cast<const u8*>(p) + off, sizeof v); return v; }
template <class T> void Put(void* p, std::size_t off, T v) { std::memcpy(static_cast<u8*>(p) + off, &v, sizeof v); }

long long Ns() {
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000000000LL + t.tv_nsec;
}

/* the cameras: 4 studios of a light and 8 cameras (xgl_studio.c); tcamera.c's tracks; game_camera.c's own */
enum { kStudio = 0xf0 + 8 * 0x5f0, kStudioLight = 0xf0, kCamera = 0x5f0, kCamActive = 0, kCamState = 4, kViewMatrix = 0x470, kTracks = 8 * 0x12c0, kLoopState = 0x2a030,
       kCameraDefine = 0x14a0 };

u32 Matrices(const u8* model) { return 2 * (Get<u32>(model, kParts) + Get<u32>(model, kSamples)); }

u32 g_pad;
long long g_pad_ns;
u32 g_looks;        /* HudShared.look_n at the last step */

/* The field rooms whose set ends beside 4:3 somewhere, by the game's camera where she comes in, at 16:9 or 21:9 (.work/tools/edges/scan.py,
   2026-12-26): only there are the side targets drawn for the edges alone (eg_edges.cpp), which on a chip in the processor cost a third of a
   millisecond a picture */
bool SetEnds(const char* scene) {
    static const char kRooms[] =
        "0010 0060 0100 0110 0160 0260 0261 0269 0330 0339 0349 0360 0369 0370 0379 0520 0521 0530 0531 0536 0580 0581 0670 0860 0869 "
        "1040 1049 1430 1439 1440 1449 1500 1509 1520 1529 1770 1800 1801 1802 1803 1805 2050 2051 2130 2160 2190 2410 2419 2420 2429 "
        "2500 2509 2510 2519 2550 2559 2720 2729 2840 2849 2860 2869 3140 ";
    for (const char* r = kRooms; *r; r += 5)
        if (!std::strncmp(r, scene + 2, 4) && !scene[6]) return true;
    return false;
}
u32 g_steps_at;     /* xsg_frame then */
u32 g_ahead_at;     /* xsg_frame at the last step that said what comes next (EG_LOOK, EG_VIEW) */
std::vector<EgView> g_views;

/* Memory as it was */
struct Kept {
    struct Piece { void* p; std::size_t at, n; };
    std::vector<Piece> pieces;
    std::vector<u8> bytes;
    void Add(void* p, std::size_t n) {
        pieces.push_back({p, bytes.size(), n});
        bytes.insert(bytes.end(), static_cast<u8*>(p), static_cast<u8*>(p) + n);
    }
    void Back() {
        for (const Piece& k : pieces) std::memcpy(k.p, bytes.data() + k.at, k.n);
        pieces.clear(), bytes.clear();
    }
} g_kept, g_pool;       /* of one figure; what all of them share */

/* Where an actor was in the last step, its motion's clock, and by how much it turned then */
struct Was { u32 in_use, frame, clock[6]; float at[3], turn[3], turned[3]; } g_was[kActors];

float Turned(float a) { return std::remainder(a, 6.2831853f); }

/* Its own memory: the record, its pose buffers (act_1.c ACT_allocMatrix), its model's matrices.  False: none, or not one to be asked. */
bool Keep(u8* a) {
    u8 *const move = Get<u8*>(a, kMove), *const model = Get<u8*>(a, kModel), *const joints = std::min(Get<u8*>(a, kJoints), Get<u8*>(a, kJointsWas));
    g_kept.Add(a, kSize);
    if (!move || !joints || !model) return false;
    const u32 count = Get<u16>(move, 6), n = Matrices(model);
    if (!count || count > 512 || !n || n > 512) return false;
    g_kept.Add(joints, count * (a[kKind] == 1 ? 192 : 128));
    g_kept.Add(model + Get<int>(model, kMatrices), n * 64);
    return true;
}

void Send(u8* a, u32 slot, u32 leader, const float now[4][4]) {
    u8* const model = Get<u8*>(a, kModel);
    JNT_animSetFlags(Get<int>(a, kClock));
    JNT_setFlags(0x8000);
    JNT_setModel(model, Get<void*>(a, kMove));
    JNT_setMatrix(Get<void*>(a, kJoints));
    JNT_setModelMatrix();
    alignas(16) float next[4][4];
    MATRIX_convert4(next, Get<void*>(a, kJoints));
    EgNext e = {slot, u32(reinterpret_cast<std::uintptr_t>(model)), leader, Matrices(model), {}, {}};
    std::memcpy(e.now, now, 64), std::memcpy(e.next, next, 64);
    const u32 len = u32(sizeof e) + e.n * 64;
    u8* const o = static_cast<u8*>(xsggpu::EngineBegin(len));
    std::memcpy(o, &e, sizeof e);
    std::memcpy(o + sizeof e, model + Get<int>(model, kMatrices), e.n * 64);
    xsggpu::EngineEnd(EG_NEXT, 0, len);
}

/* The figures one step on: those whose clock runs or that go somewhere */
void Figures(const u8* player, bool steered, float feet[3]) {
    g_pool.Add(kScratch, kScratchSize);
    g_pool.Add(&xsg_vu0, sizeof xsg_vu0);
    if (actMatrixHeap) g_pool.Add(actMatrixHeap->origin, std::min<std::size_t>(std::size_t(actMatrixHeap->cursor - actMatrixHeap->origin), actMatrixHeap->bound));
    for (int i = 0; i < kActors; ++i) {
        u8* const a = actor + i * kSize;
        Was& w = g_was[i];
        const u32 in_use = Get<u32>(a, kInUse);
        Was n = {in_use, xsg_frame, {}, {}, {}, {}};
        std::memcpy(n.clock, a + kClock, sizeof n.clock), std::memcpy(n.at, a + kPosition, sizeof n.at), std::memcpy(n.turn, a + kRotation, sizeof n.turn);
        const Was old = w;
        for (int c = 0; c < 3; ++c) n.turned[c] = Turned(n.turn[c] - old.turn[c]);
        w = n;
        if (a == player) std::memcpy(feet, n.at, sizeof n.at);
        if (!in_use || Get<u8*>(a, kParent) || Get<u32>(a, 0) & 0x1008 || !Get<u8*>(a, kModel) || old.in_use != in_use || n.frame - old.frame > 4) continue;
        float way[3], turn[3];
        bool runs = std::memcmp(n.clock, old.clock, sizeof n.clock) != 0, elsewhere = false;
        for (int c = 0; c < 3; ++c) {
            way[c] = n.at[c] - old.at[c], turn[c] = n.turned[c];
            runs |= way[c] != 0 || turn[c] != 0, elsewhere |= !(std::fabs(way[c]) < 1);
        }
        // (it was put somewhere else; or a motion is over and the next one waits: that one is begun by the update itself)
        if (!runs || elsewhere || (n.clock[0] & 0x1000 && Get<u16>(a, kClock + 0x16) != 0xffff)) continue;

        const int children = std::clamp(Get<int>(a, kChildren), 0, 7);
        u8* all[8] = {a};
        for (int k = 0; k < children; ++k) all[k + 1] = Get<u8*>(a, kChildren + 4 + 4 * std::size_t(k));
        bool have[8] = {}, waits = false;
        alignas(16) float now[8][4][4];
        for (int k = 0; k <= children; ++k) {
            if (!all[k]) continue;
            have[k] = Keep(all[k]);
            waits |= k && Get<u32>(all[k], kClock) & 0x1000 && Get<u16>(all[k], kClock + 0x16) != 0xffff;
            if (have[k]) MATRIX_convert4(now[k], Get<void*>(all[k], kJoints));
        }
        if (have[0] && !waits) {
            // Some move or turn after they have taken their pose: then what stands in the record is what comes next already.
            bool moved = false;
            for (int c = 0; c < 3; ++c) moved |= std::fabs(now[0][3][c] - n.at[c]) > 1e-4f;
            const bool faces = std::fabs(Turned(std::atan2(now[0][2][0], now[0][2][2]) - n.turn[1])) < 1e-3f;
            for (int c = 0; c < 3; ++c) {
                if (moved) way[c] = 0;
                // (they turn by a part of what is left to turn, mostly: so the next turn is to this one as this one was to the last)
                const float was = old.turned[c];
                turn[c] = !faces ? 0 : std::fabs(was) > 1e-4f && was * turn[c] > 0 ? turn[c] * std::min(turn[c] / was, 1.0f) : turn[c];
            }
            for (int c = 0; c < 3; ++c) Put(a, kPosition + 4 * std::size_t(c), n.at[c] + way[c]);
            // the player turns by a quarter of what is left (GameCfPlayerMove), after a sixth of it in the actors' update if that has yet to come;
            // if that turned her in this step: in a scene the aim is the last one of the field, and a script turns her
            if (a == player && steered) Put(a, kRotation + 4, Turned(n.turn[1] + Turned(Get<float>(a, kAim) - n.turn[1]) * (faces ? 0.375f : 0.25f)));
            else for (int c = 0; c < 3; ++c) Put(a, kRotation + 4 * std::size_t(c), Turned(n.turn[c] + turn[c]));
            ACT_updateMotion(a);
            for (int k = 0; k <= children; ++k)
                if (have[k]) Send(all[k], u32(i + 1), a != player ? 0 : steered ? 2 : 1, now[k]);
            if (a == player) for (int c = 0; c < 3; ++c) feet[c] = n.at[c] + way[c];
        }
        g_kept.Back();
    }
    g_pool.Back();
}
/* [display] frame_rate asks for pictures between two steps */
bool Between() {
    const char* const v = xsg_cfg("display.frame_rate");
    return v && *v && std::strcmp(v, "original");
}

/* What a step on the camera code that ran in this one writes to */
void KeepCameras() {
    for (int s = 0; s < 4; ++s) g_pool.Add(asStudioSource + s * kStudio + kStudioLight, 8 * kCamera);
    g_pool.Add(&pCurrentStudio, sizeof pCurrentStudio);
    g_pool.Add(tcamera, kTracks);
    g_pool.Add(GameLoopState, kLoopState);
    g_pool.Add(CfCameraDefine, kCameraDefine);
    g_pool.Add(&camDisp, sizeof camDisp);
    g_pool.Add(xsg_ee_gpr, sizeof xsg_ee_gpr);
}

/* The game's cameras one step on, by the same code as in this step (xsg_eg_cameras): where they will be if nobody intervenes.  feet: where
   the player will be (Figures); the cameras that follow her go after that. */
void Views(u8* player, const float feet[3]) {
    const u32 ran = xsg_eg_cameras;
    xsg_eg_cameras = 0;
    std::vector<EgView>& v = g_views;
    v.clear();
    if (!ran) return;
    for (int s = 0; s < 4; ++s)
        for (int c = 0; c < 8; ++c) {
            const u8* const cam = asStudioSource + s * kStudio + kStudioLight + c * kCamera;
            if (Get<u32>(cam, kCamActive) == 1) v.push_back({}), std::memcpy(v.back().now, cam + kViewMatrix, 64);
        }
    if (v.empty()) return;
    g_pool.Add(kScratch, kScratchSize);
    g_pool.Add(&xsg_vu0, sizeof xsg_vu0);
    KeepCameras();
    if (player) {
        g_pool.Add(player + kPosition, 3 * sizeof(float));
        for (int c = 0; c < 3; ++c) Put(player, kPosition + 4 * std::size_t(c), feet[c]);
    }
    if (ran & 1) xsg_play_camera();
    if (ran & 2) TCAMERA_update();
    if (ran & 4) GameCamera();
    xglStudioMove();        // (GameDrawSync's, or the studio thread's: what makes their matrices)
    size_t k = 0;
    for (int s = 0; s < 4; ++s)
        for (int c = 0; c < 8; ++c) {
            const u8* const cam = asStudioSource + s * kStudio + kStudioLight + c * kCamera;
            if (Get<u32>(cam, kCamActive) == 1 && k < v.size()) std::memcpy(v[k++].next, cam + kViewMatrix, 64);
        }
    g_pool.Back();
    const u32 len = u32(v.size() * sizeof(EgView));
    std::memcpy(xsggpu::EngineBegin(len), v.data(), len);
    xsggpu::EngineEnd(EG_VIEW, 0, len);
    __atomic_store_n(&g_ahead_at, xsg_frame, __ATOMIC_RELAXED);
}
}  // namespace

unsigned xsg_eg_cameras, xsg_eg_steered;

/* iop_sound.c, its thread: the voices of a scene.  A PS2 shows a step 66 ms after its pad was read; here it is 47 between two steps, and 21
   on the way to the next one (eg_time.cpp). */
extern "C" int xsg_eg_earlier(void) {
    const u32 steps = __atomic_load_n(&g_steps_at, __ATOMIC_RELAXED), ahead = __atomic_load_n(&g_ahead_at, __ATOMIC_RELAXED);
    return !steps || xsg_frame - steps >= 60 ? 0 : ahead && xsg_frame - ahead < 8 ? 45 : 19;
}

/* photo.c: the vblank of the last step, to let the game go on by exactly one */
extern "C" unsigned xsg_eg_steps_at(void) { return __atomic_load_n(&g_steps_at, __ATOMIC_RELAXED); }

/* xglRenderEntry: the pad has been read for the step that begins */
extern "C" void xsg_eg_pad(void) { g_pad = xsg_frame, g_pad_ns = Ns(); }

/* xglRenderMove: its packet has been sent */
extern "C" void xsg_eg_step(void) {
    const HudShared* const hud = xsg_hud_shared();
    const u32 n = hud ? hud->look_n : 0;
    const bool looks = hud && n != g_looks;
    g_looks = n;
    __atomic_store_n(&g_steps_at, xsg_frame, __ATOMIC_RELAXED);
    const long long t0 = Ns();
    const bool steered = xsg_eg_steered;
    float feet[3];
    if (looks) {
        Figures(Get<u8*>(GameLoopState, 4), steered, feet);
        static HudLook next;
        if (xsg_freecam_next(feet, &next)) {
            std::memcpy(xsggpu::EngineBegin(sizeof next), &next, sizeof next);
            xsggpu::EngineEnd(EG_LOOK, 0, sizeof next);
            __atomic_store_n(&g_ahead_at, xsg_frame, __ATOMIC_RELAXED);
        }
    } else if (!xsg_freecam_on() && Between()) {
        u8* const player = Get<u8*>(GameLoopState, 4);
        Figures(player, steered, feet);
        Views(player, feet);
    }
    xsg_eg_cameras = 0, xsg_eg_steered = 0;
    const long long t1 = Ns();
    const EgStep s = {xsg_frame, g_pad ? g_pad : xsg_frame, u32((t1 - g_pad_ns) / 1000), u32((t1 - t0) / 1000), looks, xsg_wide_show(),
                     !looks && !xsg_freecam_on() && !std::strncmp(xsg_room_scene, "cf", 2) ? 1u + SetEnds(xsg_room_scene) : 0u, xsg_scene_shape(), u32(xsg_scene_cutscene())};
    const u32 len = u32(sizeof s + (looks ? sizeof(HudLook) : 0));
    auto* const o = static_cast<u8*>(xsggpu::EngineBegin(len));
    std::memcpy(o, &s, sizeof s);
    if (looks) std::memcpy(o + sizeof s, &hud->look[(n - 1) % HUD_LOOKS], sizeof(HudLook));
    xsggpu::EngineEnd(EG_STEP, 0, len);
    xsg_scene_shape_next();
}
