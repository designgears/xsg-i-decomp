/*
 * The third-person camera ([game] camera = free): behind the leader while the player walks, turned with the right stick
 * or the mouse, the wheel for its distance.
 *
 * The game's own camera runs as ever (game_camera.c GameCamera): it follows the rooms' camera areas, sets the fog and
 * the depth of field, and scripts talk to it.  Where it has the picture while she walks, its place and direction are
 * replaced afterwards.  Everything else keeps the camera it has: events, scripts that place it, battles, minigames.
 *
 * Walking goes by this camera then (look_at_player.c adds xsg_freecam_yaw to the stick's direction).
 *
 * Walls: it is a ball that is pushed from her head to where it should be, and what is drawn stops it
 * (freecam_walls.cpp).  Where a side of a room is open, with nothing drawn behind it, it stays over the ground she can
 * walk on, a mesh of triangles that know their neighbours, or a little beyond its edge.
 *
 * Open sides: many rooms are built like a stage, with nothing where the game's own camera stands.  How much of the
 * picture would be empty is measured all around her with rays, a few directions a frame, and it does not turn to where
 * that is too much.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "freecam.h"
#include "freecam_look.h"
#include "hud_shared.h"
#include "xsg_rt.h"
#include "xsg_settings.h"

extern HudShared *xsg_hud_shared(void);         /* hud.c */
extern int XTK_getWindowOwner(void);
extern void *xglStudioGetCamera2(int index);
extern void *UnduDataGetHeader(int map_index, int unit_index);
extern unsigned char GameLoopState[], PadData[], enepc[];

#define F32(p, off) (*(float *)((char *)(p) + (off)))
#define U32(p, off) (*(unsigned *)((char *)(p) + (off)))
#define U16(p, off) (*(unsigned short *)((char *)(p) + (off)))
#define PTR(p, off) (*(char **)((char *)(p) + (off)))

/* GameLoopState (game_camera.c GameLoopCameraView) */
enum { GLS_PLAYER = 0x04, GLS_FLAGS = 0x10, GLS_CAMERA_MODE = 0xC0, GLS_CAMERA_FLAGS = 0xC1 };
/* the leader (look_at_player.c GCPlayer) */
enum { PL_POSITION = 0x10, PL_FACING = 0x54, PL_NUMBER = 0x80 };
/* ... and what she does on a ladder (get_ladder.c LadderWork): 1 to 6 from the jump to the last rung */
enum { WORK = 0x38B0, WORK_STATE = 0x3830, WORK_FACING = 0x3850 };
/* ... and any actor (act_2.h) */
enum { ACT_TYPE = 0x86, ACT_JOINTS = 0x824, ACT_MODEL = 0x840, ACT_CHILDREN = 0x900 };
/* the camera (game_camera.c CameraView, from +0x90 on) */
enum { CAM_LENS = 0x94, CAM_ROTATION = 0xA0, CAM_POSITION = 0xD0, CAM_FOCUS = 0x110, CAM_LOOK_AT = 0x120 };
/* the ground (Undulate.c UnduDataHeader, UnduTriangle) */
enum { GROUND_COUNT = 0x00, GROUND_VERTICES = 0x04, GROUND_TRIANGLES = 0x0C, TRI = 0x18, TRI_CORNER = 0x08, TRI_NEIGHBOUR = 0x10 };

static const float kPi = 3.1415927f, kDown = -1.05f, kUp = 0.55f;      /* how far it tilts: from above, from below */
static const float kBowed = -0.70f;     /* ... and of itself at her when she walks at it (`toward`), outside a dead end: 40 degrees */
static const float kLevel = -0.24f;         /* ... and how it starts */
static const float kBeyond = 0.30f;         /* over the edge of the ground */
static const float kBall = 0.22f;           /* its own size */
static const float kGone = 0.30f, kWhole = 0.62f;       /* this near to her the leader is gone, this far all there */

enum { DIRS = 24 };
static struct {
    float empty[DIRS];          /* how much of the picture has nothing in it with the camera at yaw 2 pi / DIRS * i */
    int next;                   /* the one to be measured next */
    int busy;                   /* any of them is not nearly 0 */
} around;
static unsigned jumps;          /* HudLook.jump */
static struct {
    int still;                  /* frames since the player turned it */
    int on;                     /* it has the picture */
    float yaw, pitch;
    float far_;                 /* its distance now: at once nearer, slowly away again */
    float out;                  /* ... how fast it goes away again, steps: it sets off gently */
    float in;                   /* ... and how fast it comes nearer */
    int stays;                  /* ... and so many frames more it stays before it goes away again */
    float over;                 /* how much more it looks down by itself, risen over a low wall; */
    int over_stays;             /* ... and so many frames more before it comes down again */
    float room;                 /* how much higher it may go there, gliding; below 0: not felt yet */
    int low;                    /* so many frames more there has to be room without a break before it rises again */
    float feet[3];              /* where she was the last time */
    float spin, tip, go[3];     /* how far it turned and tipped and she went in the last frame: feel() looks ahead by them */
    float zoom;                /* the wheel's part of it */
    float lens, was;            /* the angle it sets, and the game's own */
    float highest;              /* how far up it may look here */
    float shows;                /* how much of the leader: 1 all, 0 nothing */
    float at[3];                /* where it is */
    int enters;                 /* the first frames in a room */
    int map;                    /* the room's map */
    int look_x, look_y, wheel;  /* the mouse's sums as they were taken last */
    float hangs, back[2];       /* on a ladder: 0 not, 1 all; and the way from its wall */
    int turns;                  /* ... it comes round behind her there, until the player turns it */
    int centres;                /* the button that puts it behind her was pressed: so many frames more it goes there */
    unsigned held;              /* the pad's buttons the last time */
    float toward;               /* she faces it, a wall holding it near: 0 not, 1 all; it looks at her rather than over her */
    int side;                   /* the way it comes round to more room: 1 or -1, 0 not */
    int boxed;                  /* ... and she faces it with no room to either side either (a dead end) */
    int bowed;                  /* the look down is `toward`'s: up and down again in about a second, not held as `rise`'s */
    int steers;                 /* into a room: 1 the stick not yet seen there, 2 she walks by `steer` while it is held so */
    float steer, steer_at;      /* ... the direction the stick goes by then, and the stick's own as it was held coming in */
    int loose;                  /* ... so many frames it has not been held */
    float swung, held_at;       /* how far `clear` has come round by itself while the stick is held about at held_at */
} cam;

/* The settings, read again only when the file has changed: the renderer's bridge asks for every batch whether this camera
   is on */
static const struct Settings {
    int free_, between, follow;     /* between: pictures between two of the game's are wanted (display.frame_rate) */
    unsigned centre;                /* PadData's bit of the button that puts it behind her, 0 none */
    float distance, lens, speed, mouse, curve, up, side;
} *settings(void)
{
    static struct Settings s;
    static unsigned gen;
    static int has;

    if (!has || gen != xsg_cfg_gen) {
        const char *v;
        gen = xsg_cfg_gen, has = 1;
        s.free_ = (v = xsg_cfg("game.camera")) != 0 && !strcmp(v, "free");
        s.between = (v = xsg_cfg("display.frame_rate")) != 0 && strcmp(v, "original");
        s.follow = xsg_cfg_on("game.camera_follow");
        s.distance = (float)xsg_cfg_int("game.camera_distance", 32) / 10.0f;
        s.lens = (float)xsg_cfg_int("game.camera_fov", 50) * kPi / 180.0f;
        s.speed = (float)xsg_cfg_int("game.camera_speed", 100);
        s.mouse = (float)xsg_cfg_int("game.camera_mouse", 100);
        v = xsg_cfg("game.camera_curve");
        s.curve = v && !strcmp(v, "linear") ? 1.0f : v && !strcmp(v, "precise") ? 3.0f : 2.0f;
        s.up = xsg_cfg_on("game.camera_invert") ? -1.0f : 1.0f;
        s.side = xsg_cfg_on("game.camera_invert_x") ? -1.0f : 1.0f;
        v = xsg_cfg("game.camera_center_button");
        s.centre = !v || !strcmp(v, "r3") ? 0x0400u : !strcmp(v, "l3") ? 0x0200u : 0;
    }
    return &s;
}
static int wanted(void) { return settings()->free_; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float turned(float a)
{
    while (a > kPi) a -= 2 * kPi;
    while (a < -kPi) a += 2 * kPi;
    return a;
}

/* ---- the ground --------------------------------------------------------------------------------------- */

static const float *corner(const char *ground, const char *tri, int i)
{
    return (const float *)(PTR(ground, GROUND_VERTICES) + U16(tri, TRI_CORNER + 2 * (i % 3)));
}
static float side(const float *a, const float *b, float x, float z)
{
    return (b[0] - a[0]) * (z - a[2]) - (b[2] - a[2]) * (x - a[0]);
}
static int over(const char *ground, const char *tri, float x, float z)
{
    const float s0 = side(corner(ground, tri, 0), corner(ground, tri, 1), x, z);
    const float s1 = side(corner(ground, tri, 1), corner(ground, tri, 2), x, z);
    const float s2 = side(corner(ground, tri, 2), corner(ground, tri, 0), x, z);
    return (s0 >= 0 && s1 >= 0 && s2 >= 0) || (s0 <= 0 && s1 <= 0 && s2 <= 0);
}
static float height(const char *ground, const char *tri, float x, float z)
{
    const float *a = corner(ground, tri, 0), *b = corner(ground, tri, 1), *c = corner(ground, tri, 2);
    const float area = side(a, b, c[0], c[2]);
    if (area > -1e-6f && area < 1e-6f)
        return a[1];
    return a[1] + (b[1] - a[1]) * side(c, a, x, z) / area + (c[1] - a[1]) * side(a, b, x, z) / area;
}

/* What is the same for every direction from one place, until the next frame */
static struct {
    int has_over, has_on;
    float feet[3], head, middle[3]; /* place(): the point it turns round */
    float p[3];                     /* standing(): the triangle p is on */
    const char *ground, *on;
} here;
/* ... and until something changes: what measure() and publish() have found, for these */
static struct {
    struct { float feet[3], head, want, pitch, lens; } from;
    int has[DIRS];
    float empty[DIRS];
    struct { float yaw, pitch; } at;
    int has_reach;
    float reach[HUD_REACH_YAW][HUD_REACH_PITCH];
} known;
static void remember(const float *feet, float head, float want)
{
    if (xsg_walls_same() && known.from.head == head && known.from.want == want && known.from.pitch == cam.pitch &&
        known.from.lens == cam.lens && !memcmp(known.from.feet, feet, sizeof known.from.feet))
        return;
    memset(&known, 0, sizeof known);
    memcpy(known.from.feet, feet, sizeof known.from.feet);
    known.from.head = head, known.from.want = want, known.from.pitch = cam.pitch, known.from.lens = cam.lens;
}

/* The triangle she stands on: of those one above the other the one nearest to her height */
static const char *standing(const char *ground, const float *p)
{
    const char *t = PTR(ground, GROUND_TRIANGLES), *best = 0;
    float off = 1e9f;
    int i;

    if (here.has_on && here.ground == ground && !memcmp(here.p, p, sizeof here.p))
        return here.on;
    for (i = 0; i < U16(ground, GROUND_COUNT); i++, t += TRI) {
        float d;
        if (!over(ground, t, p[0], p[2]))
            continue;
        d = height(ground, t, p[0], p[2]) - p[1];
        if (d < 0)
            d = -d;
        if (d < off)
            off = d, best = t;
    }
    here.on = best, here.ground = ground, here.has_on = 1;
    memcpy(here.p, p, sizeof here.p);
    return best;
}

/* From p along (dx, dz), a unit long: how far the ground goes, at most `far_`; *floor: its height there */
static float reach(const char *ground, const float *p, float dx, float dz, float far_, float *floor_)
{
    const char *t = standing(ground, p), *from = 0;
    float at = 0;
    int n;

    *floor_ = p[1];
    for (n = 0; t && n < 256; n++) {
        float out = far_ + 1;
        int i, edge = -1;

        for (i = 0; i < 3; i++) {       /* the edge the ray leaves this one by */
            const float *a = corner(ground, t, i), *b = corner(ground, t, i + 1);
            const float ex = b[0] - a[0], ez = b[2] - a[2], den = dx * ez - dz * ex;
            float along, on;
            const short next = *(const short *)(t + TRI_NEIGHBOUR + 2 * i);
            if (den > -1e-7f && den < 1e-7f)
                continue;
            along = ((a[0] - p[0]) * ez - (a[2] - p[2]) * ex) / den;
            on = ((a[0] - p[0]) * dz - (a[2] - p[2]) * dx) / den;
            if (on < -1e-4f || on > 1.0001f || along < at - 1e-4f || (next != -1 && PTR(ground, GROUND_TRIANGLES) + next == from))
                continue;
            if (along < out)
                out = along, edge = i;
        }
        if (edge < 0 || out >= far_) {
            *floor_ = height(ground, t, p[0] + dx * far_, p[2] + dz * far_);
            return edge < 0 ? at : far_;
        }
        at = out;
        *floor_ = height(ground, t, p[0] + dx * at, p[2] + dz * at);
        {
            const short next = *(const short *)(t + TRI_NEIGHBOUR + 2 * edge);
            if (next == -1)
                return at;
            from = t;
            t = PTR(ground, GROUND_TRIANGLES) + next;
        }
    }
    return t ? at : far_;
}

/* ---- the camera --------------------------------------------------------------------------------------- */

int xsg_freecam_on(void)
{
    return cam.on && wanted();
}
/* Its direction */
int xsg_freecam_yaw(float *yaw)
{
    if (!xsg_freecam_on())
        return 0;
    *yaw = cam.yaw;
    return 1;
}
/* look_at_player.c: the direction the stick (x, y: -128..127, down positive) goes by.  Walking goes by the camera's, but into a
   room with the stick held she walks on as she came in, until it is let go or turned: the camera there is behind her or to the
   side, and with the stick held to the right as she went through the door (it was at her right) she turned right after it and
   walked along the wall (cf0030 to cf0040).  Let go for a moment is not let go: the game has no stick for a frame of the room's
   first ones.  Nor does she turn as it comes round by itself (`clear`) while the stick is held as it was: walking at it, a wall
   behind it, she turned with it and went on round along the wall with it at her head (cf0241's hangar) */
int xsg_freecam_walk(float x, float y, float *yaw)
{
    const char *player = PTR(GameLoopState, GLS_PLAYER);
    const float a = atan2f(x, y);
    const int held = x * x + y * y > 48.0f * 48.0f;

    if (!xsg_freecam_on())
        return 0;
    cam.loose = held ? 0 : cam.loose + 1;
    if (cam.steers == 1 && held && player)
        cam.steer = turned(F32(player, PL_FACING) - a), cam.steer_at = a, cam.steers = 2;
    else if (cam.steers == 2 && (cam.loose > 8 || (held && fabsf(turned(a - cam.steer_at)) > 0.6f)))
        cam.steers = 0;
    else if (cam.steers == 1 && cam.loose > 8)
        cam.steers = 0;             /* (she came in standing) */
    if (cam.loose > 8 || (held && fabsf(turned(a - cam.held_at)) > 0.6f))
        cam.swung = 0, cam.held_at = a;
    *yaw = cam.steers == 2 ? cam.steer : turned(cam.yaw - cam.swung);
    return 1;
}
/* act_2.c: the leader and what she carries fade when it comes near her head; anybody else and what they carry when it is in them
   or about to be: people and units are no walls to it, and a security robot walking into it filled the picture (cf0241).  The
   machines (type 1618 on, as in tall()) are wider */
float xsg_freecam_shows(const void *actor, const void *parent)
{
    const char *player = PTR(GameLoopState, GLS_PLAYER), *who = parent ? (const char *)parent : (const char *)actor;
    float x, y, z, wide;

    if (!xsg_freecam_on() || !player)
        return 1.0f;
    if (actor == player || parent == player)
        return cam.shows;
    x = cam.at[0] - F32(who, PL_POSITION), y = cam.at[1] - F32(who, PL_POSITION + 4), z = cam.at[2] - F32(who, PL_POSITION + 8);
    wide = *(const short *)(who + ACT_TYPE) >= 1618 ? 1.2f : 0.45f;
    if (y < -0.5f || y > 2.5f * wide + 1.0f)
        return 1.0f;
    return clampf((sqrtf(x * x + z * z) - wide) / 0.7f, 0.0f, 1.0f);
}

/* She runs to one side, by dx, dz, and nobody turns it: it comes round behind her, slowly */
static void behind(float dx, float dz)
{
    const float go = sqrtf(dx * dx + dz * dz);
    if (go > 0.02f && go < 1.0f && cam.still > 24 && settings()->follow) {
        const float off = turned(atan2f(dx, dz) + kPi - cam.yaw);       /* behind her: the other way */
        cam.yaw = turned(cam.yaw + sinf(off) * clampf(go / 0.12f, 0.0f, 1.0f) * 0.028f);
    }
}

static float place(const float *feet, float head, float yaw, float pitch, float want, float *middle, int *what, int *open_);

/* A wall behind her, and nobody turns it: it would stay at her head as long as she stands there (she walked back into
   it, or against it towards the camera).  It comes round to the side with more room, slowly; where both sides are
   alike, to behind her, and where she faces it, one way.  Walking at it, a third of the time sooner: with the stick held
   toward it she turns as it turns (the stick goes by the camera), and where both sides were alike it stood still, and she
   walked on until it was a third of a metre from her, over her head and she out of the picture (the Woglinde's walkway,
   cf0241).  Once going it keeps its way until the other side has clearly more room: the room each
   side changes as it turns, and she with it, and by the nearer of the two it went to and fro a quarter turn every few
   frames, her face and the top of her head in turn (against the wall in cf0241's hangar).  She walking at it, it goes by the
   room at the player's own tilt: its look down at her takes it out, and by that it stopped coming round and looked at her
   from 60 degrees above, the ground filling the picture and her way not in it */
static void clear(const char *player, const float *feet, float head, float want)
{
    float middle[3];
    int what, open_;
    const float own = cam.pitch + (cam.bowed ? cam.over : 0);
    const float near_ = own != cam.pitch ? place(feet, head, cam.yaw, own, want, middle, &what, &open_) : cam.far_;
    const float k = clampf((0.5f * want - near_) / (0.25f * want), 0.0f, 1.0f);

    cam.boxed = 0;
    if (k > 0 && cam.far_ > 0 && cam.still > (cam.toward > 0.3f ? 6 : 45) && settings()->follow) {
        const float left = place(feet, head, turned(cam.yaw + 0.35f), own, want, middle, &what, &open_);
        const float right = place(feet, head, turned(cam.yaw - 0.35f), own, want, middle, &what, &open_);
        const float back = sinf(turned(F32(player, PL_FACING) + kPi - cam.yaw));
        const float more = cam.side > 0 ? left - right : right - left;
        const float to = cam.side && more > -0.3f ? (float)cam.side
                         : left - right > 0.05f ? 1.0f : right - left > 0.05f ? -1.0f : fabsf(back) > 0.3f ? back : 1.0f;
        cam.side = fabsf(to) < 1 ? 0 : to > 0 ? 1 : -1;   /* (to behind her it eases as it nears it) */
        if (cam.toward > 0)
            cam.boxed = place(feet, head, turned(cam.yaw + 1.2f), own, want, middle, &what, &open_) < 0.5f * want &&
                        place(feet, head, turned(cam.yaw - 1.2f), own, want, middle, &what, &open_) < 0.5f * want;
        cam.yaw = turned(cam.yaw + to * k * (cam.toward > 0.3f ? 0.04f : 0.028f));
        cam.swung = turned(cam.swung + to * k * (cam.toward > 0.3f ? 0.04f : 0.028f));
    } else
        cam.side = 0;
}
static void follow(const char *player)
{
    static float x, z;
    const float dx = F32(player, PL_POSITION) - x, dz = F32(player, PL_POSITION + 8) - z;

    x = F32(player, PL_POSITION), z = F32(player, PL_POSITION + 8);
    behind(dx, dz);
}

/* A ladder.  She hangs so near to the wall that the point it turns round would be in the wall, and it at her head whatever
   its direction: it turns round the place before the ladder then, at her height, and looks at her back. */
static int ladder(const char *player, int fresh)
{
    const unsigned char *work = enepc + (unsigned char)player[PL_NUMBER] * WORK;
    const int state = *(const short *)(work + WORK_STATE), on = state >= 1 && state <= 6;

    if (on) {
        const float back = turned(F32(work, WORK_FACING) + kPi);
        if (cam.hangs <= 0)
            cam.turns = 1;
        if (cam.still == 0)
            cam.turns = 0;
        else if (cam.still > 45 && settings()->follow)
            cam.turns = 1;
        cam.back[0] = sinf(back), cam.back[1] = cosf(back);
        if (cam.turns)
            cam.yaw = turned(cam.yaw + clampf(turned(back - cam.yaw) * 0.14f, -0.16f, 0.16f));
    }
    cam.hangs = fresh ? (float)on : clampf(cam.hangs + (on ? 0.15f : -0.15f), 0.0f, 1.0f);
    return on;
}
static void stands(const float *feet, float *to)
{
    to[0] = feet[0] + cam.back[0] * cam.hangs * 0.5f;
    to[1] = feet[1];
    to[2] = feet[2] + cam.back[1] * cam.hangs * 0.5f;
}

static float stick(int axis)            /* -1..1; the dead zone is xsg-gpu's and the pad's already */
{
    const float v = (float)(signed char)PadData[0x64 + axis] / 127.0f;
    const float k = powf(v < 0 ? -v : v, settings()->curve);      /* ([game] camera_curve) the higher, the finer near the middle */
    return v < 0 ? -k : k;
}

/* The button that puts it behind her (PadData + 0x28: the buttons held; R3 is the key 3 too, and nothing in the field uses it):
   it turns there within a quarter of a second, and level, unless the player turns it on the way.  Where the room is open behind
   her (keep) it goes only to the edge, and gives up after half a second. */
static void centre(const char *player, int fresh)
{
    const unsigned held = *(const unsigned short *)(PadData + 0x28), button = settings()->centre;
    float off, tilt;

    if (button && held & button & ~cam.held && !fresh)
        cam.centres = 15, cam.still = 0;
    else if (cam.still == 0 || cam.centres > 0)
        cam.centres = cam.still == 0 ? 0 : cam.centres - 1;
    cam.held = held;
    if (!cam.centres)
        return;
    off = turned(F32(player, PL_FACING) + kPi - cam.yaw), tilt = kLevel - cam.pitch;
    cam.yaw = turned(cam.yaw + clampf(off * 0.4f, -0.35f, 0.35f));
    cam.pitch += tilt * 0.4f;
    if (fabsf(off) < 0.01f && fabsf(tilt) < 0.01f)
        cam.centres = 0;
}

/* Its distance toward `soft`: away again slowly and setting off gently, so that a wall it leaves behind does not pull it out with
   a jerk, never by more than 0.15 m a frame (0.26 was a jolt stepping off a ladder, cf0251), and only after a third of a second
   without coming nearer: going down stairs between walls it went in and out four times in 40 frames (cf1850).  Not within a
   metre, where she fades or fills the picture: held there, she was gone for that third of a second at the stairs.  Nearer faster,
   but setting off gently too and never by more than 0.2 m a frame (a quarter of the way at once was a jerk of 0.4 m a frame,
   cf0541).  `need`: at least so fast, to be where a wall feel() sees coming will put it in time.  Where the wall is nearer
   still, xsg_freecam takes it there at once */
static void away(float soft, float need)
{
    if (soft < cam.far_ || need > 0) {
        const float most = soft < cam.far_ ? clampf((cam.far_ - soft) * 0.25f, 0.0f, 0.2f) : 0;
        cam.in = clampf(cam.in + 0.05f, need, most > need ? most : need);
        cam.far_ -= cam.in, cam.out = 0, cam.stays = 20;
        return;
    }
    cam.in = 0;
    if (cam.stays > 0 && cam.far_ > 1.0f) {
        cam.stays--;
        return;
    }
    cam.out = clampf(cam.out + 0.012f, 0.0f, (soft - cam.far_) * 0.12f < 0.15f ? (soft - cam.far_) * 0.12f : 0.15f);
    cam.far_ += cam.out;
}

static void turn(HudShared *sh)
{
    const float speed = settings()->speed / 100.0f, mouse = settings()->mouse / 100.0f, up = settings()->up, side = settings()->side;

    cam.still++;
    if (PadData[0x64] || PadData[0x65] || (sh && (sh->back.look_x != cam.look_x || sh->back.look_y != cam.look_y)))
        cam.still = 0;
    cam.yaw -= stick(0) * 0.085f * speed * side;    /* 30 of these a second: 146 degrees */
    cam.pitch -= stick(1) * 0.050f * speed * up;
    if (sh) {
        const int x = sh->back.look_x, y = sh->back.look_y, w = sh->back.look_wheel;
        cam.yaw -= (float)(x - cam.look_x) * 0.001f * mouse * side;
        cam.pitch -= (float)(y - cam.look_y) * 0.001f * mouse * up;
        cam.zoom = clampf(cam.zoom - (float)(w - cam.wheel) * 0.25f, -2.0f, 3.0f);
    }
    cam.yaw = turned(cam.yaw);
    cam.pitch = clampf(cam.pitch, kDown, kUp);
}
static void taken(const HudShared *sh)
{
    if (sh)
        cam.look_x = sh->back.look_x, cam.look_y = sh->back.look_y, cam.wheel = sh->back.look_wheel;
}

static void leave(char *view)
{
    if (cam.on && view && F32(view, CAM_LENS) == cam.lens)
        F32(view, CAM_LENS) = cam.was;
    cam.on = 0;
}

/* For the tests (port/tools/agent): yaw, pitch, wanted, reached, what stopped it (a block; -1 a unit, -2 nothing),
   1 where the room is open behind it, triangles; and with xsg_freecam_probe how much of the picture has nothing drawn */
float xsg_freecam_info[8];
int xsg_freecam_probe;
float xsg_freecam_want[2];

/* How high the leader's head is over the ground: the highest joint of the body and of what is fastened to it (the head
   is a model of its own; Shion's is at 1.5).  The joints are where the body is, not where it stands */
static float tall(const char *player)
{
    static const void *who;
    static float high;
    static int wait;
    float top = 0;
    int i, k;

    if (who == PTR(player, ACT_MODEL) && wait-- > 0)
        return high;
    for (i = 0; i <= *(const int *)(player + ACT_CHILDREN) && i <= 7; i++) {
        const char *a = i ? PTR(player, ACT_CHILDREN + 4 * i) : player;
        const char *model = a ? PTR(a, ACT_MODEL) : 0, *joints = a ? PTR(a, ACT_JOINTS) : 0;
        if (!model || !joints)
            continue;
        for (k = 1; k < *(int *)(model + 0x40) && k < 128; k++)
            if (F32(joints, 64 * k + 52) > top)
                top = F32(joints, 64 * k + 52);
    }
    if (who != PTR(player, ACT_MODEL))
        high = 0;
    if (top > 0.8f && top < 8.0f) {
        who = PTR(player, ACT_MODEL);
        /* not with her breath: the camera's ball would graze an edge at one time and pass it at the next */
        if (high == 0)
            high = top;
        else if (fabsf(top - high) > 0.03f)
            high += (top - high) * 0.1f;
        wait = 10;
    }
    return high != 0 ? high : *(short *)(player + ACT_TYPE) >= 1618 ? 3.3f : 1.5f;
}

/* It feels to both sides, and above and below, and glides nearer before something is in its way, the more the nearer that
   is: otherwise it would jump where it grazes an edge.  Going down a ladder past a ledge it sat just over it, the ledge
   filling the picture, and then jumped under it; looking down on her from 3 m, the top of a post beside her came into its
   way for two frames as she walked past, 1 m nearer and out again (cf1850).  *need: how fast it has to come nearer to be in
   time for what is ahead */
static float feel(const float *feet, float head, float want, float got, float *need)
{
    static const float off[] = { 0.10f, -0.10f, 0.20f, -0.20f, 0.32f, -0.32f };
    const unsigned n = sizeof off / sizeof off[0];
    float middle[3];
    unsigned i;
    int what, open_;

    for (i = 0; i < 2 * n; i++) {
        const float o = off[i % n], up = i < n ? 0 : o;
        const float side_ = place(feet, head, cam.yaw + o - up, clampf(cam.pitch + up, kDown, kUp), want, middle, &what, &open_);
        const float k = (o < 0 ? -o : o) / 0.42f, limit = side_ + (want - side_) * k * k * (3 - 2 * k);
        if (limit < got)
            got = limit;
    }
    /* And where it will be in 2 to 20 frames, turning (for 12 at most: a player turning stops) and going on as now: a beam she walks
       under, or a wall it is turned into fast with it high over her, comes faster than the sides tell (cf0521, cf0241).  It goes
       there evenly to arrive in time, from a third of a second ahead: easing in as the sides do, it came too late and jumped the
       rest, 0.6 to 1.1 m in a frame where she went under a beam with it high above her (cf0239, cf3010).  Every second frame while
       it turns: at full speed a pillar passes between two looks 5 frames apart.  Her way ahead ends at a wall, not at a lintel over
       her head nor at a step at her feet, and where the ground does: turning onto cf1850's stairs at a slant, her way straight on
       went into their side wall, and it came in to 1 m behind her head for a wall she never came to.  And at the ground's height
       there: her climb up stairs taken straight on went on over their head into the ceiling, and it came in from 3 m to 1.3 m
       behind her all the way up the Woglinde's stairs (cf0241) for a ceiling it never came to */
    *need = 0;
    if (cam.spin != 0 || cam.tip != 0 || cam.go[0] != 0 || cam.go[1] != 0 || cam.go[2] != 0) {
        const float step = sqrtf(cam.go[0] * cam.go[0] + cam.go[1] * cam.go[1] + cam.go[2] * cam.go[2]);
        const char *ground = cam.hangs > 0 ? 0 : UnduDataGetHeader(0, 0x8000);
        float way = 0, dir[3] = { 0, 0, 0 }, flat = 0, floor_;
        if (step > 0.001f) {
            const float low[3] = { feet[0], feet[1] + head * 0.5f, feet[2] };
            float below;
            for (i = 0; i < 3; i++)
                dir[i] = cam.go[i] / step;
            place(feet, head, cam.yaw, cam.pitch, want, middle, &what, &open_);
            way = xsg_walls_sweep(middle, dir, 20 * step, kBall, 0, 0);
            below = xsg_walls_sweep(low, dir, 20 * step, kBall, 0, 0);
            if (below > way)
                way = below;
            flat = sqrtf(dir[0] * dir[0] + dir[2] * dir[2]);
            if (ground && flat > 0.1f) {
                const float on = reach(ground, feet, dir[0] / flat, dir[2] / flat, way * flat, &floor_) / flat;
                if (on < way)
                    way = on;
            }
        }
        for (i = 1; i <= 8; i++) {
            const float t = i <= 6 ? 2.0f * i : 4.0f * i - 12, turn_ = t < 12 ? t : 12, go = t * step < way ? t * step : way;
            float ahead[3] = { feet[0] + dir[0] * go, feet[1] + dir[1] * go, feet[2] + dir[2] * go }, there;
            if (ground && flat > 0.1f && go > 0)
                reach(ground, feet, dir[0] / flat, dir[2] / flat, go * flat, &floor_), ahead[1] = floor_;
            there = place(ahead, head, cam.yaw + cam.spin * turn_, clampf(cam.pitch + cam.tip * turn_, kDown, kUp), want, middle, &what, &open_);
            if ((cam.far_ - there) / t > *need)
                *need = (cam.far_ - there) / t;
        }
        if (*need > 0.2f)
            *need = 0.2f;
    }
    return got;
}

/* The part of the picture that has nothing in it, seen from there; fine: more rays.  hint: what each ray met the last
   time from about there (RAYS of them), or null */
enum { RAYS = 45 };
static float nothing(const float *from, float yaw, float pitch, int fine, int *hint)
{
    const int nx = fine ? 8 : 4, ny = fine ? 4 : 2;
    const float high = tanf(cam.lens / 2), sp = sinf(pitch), cp = cosf(pitch), sy = sinf(yaw), cy = cosf(yaw);
    int i, j, n = 0, none = 0;
    for (j = -ny; j <= ny; j++)
        for (i = -nx; i <= nx; i++) {
            const float x = (float)i / nx * high * 16 / 9, y = (float)j / ny * high, l = 1 / sqrtf(x * x + y * y + 1);
            const float y1 = y * cp + sp, z1 = y * sp - cp;
            const float d[3] = { (x * cy + z1 * sy) * l, y1 * l, (z1 * cy - x * sy) * l };
            none += !xsg_walls_any(from, d, 1000.0f, 1, hint ? hint + n++ : 0);
        }
    return (float)none / ((2 * ny + 1) * (2 * nx + 1));
}

/* Where it can be for somebody who stands at feet: the point it turns round, and how far it is from there */
static float place(const float *feet, float head, float yaw, float pitch, float want, float *middle, int *what, int *open_)
{
    const float flat = cosf(pitch), dir[3] = { sinf(yaw) * flat, -sinf(pitch), cosf(yaw) * flat };
    float got;

    if (!here.has_over || here.head != head || memcmp(here.feet, feet, sizeof here.feet)) {
        memcpy(middle, feet, 3 * sizeof *middle);
        middle[1] += head * 0.6f;
        middle[1] += xsg_walls_up(middle, head * 0.4f, kBall, feet[1] + head);
        memcpy(here.feet, feet, sizeof here.feet), memcpy(here.middle, middle, sizeof here.middle);
        here.head = head, here.has_over = 1;
    }
    memcpy(middle, here.middle, 3 * sizeof *middle);
    got = xsg_walls_sweep(middle, dir, want, kBall, 0, what);
    *open_ = 0;
    if (*what == -2) {
        static int behind;
        if (!xsg_walls_open() && !xsg_walls_any(middle, dir, 200.0f, 0, &behind)) {     /* nothing solid as far as one can see */
            const char *ground = UnduDataGetHeader(0, 0x8000);
            float floor_, far_ = want;
            *open_ = 1;
            if (ground)
                far_ = (reach(ground, feet, dir[0] / flat, dir[2] / flat, want * flat, &floor_) + kBeyond) / flat;
            if (far_ < got)
                got = far_;
            far_ = xsg_walls_sweep(middle, dir, got, kBall, 1, 0);       /* a window to the outside */
            if (far_ < got)
                got = far_;
        }
    }
    return got;
}

static void at(const float *middle, float yaw, float pitch, float far_, float *to)
{
    const float flat = cosf(pitch);
    to[0] = middle[0] + sinf(yaw) * flat * far_;
    to[1] = middle[1] - sinf(pitch) * far_;
    to[2] = middle[2] + cosf(yaw) * flat * far_;
}

static void measure(const float *feet, float head, float want, int all)
{
    static int seen_[DIRS][RAYS];
    int n = all ? DIRS : around.busy ? 4 : 1;

    if (xsg_walls_open()) {
        memset(&around, 0, sizeof around);
        return;
    }
    while (n--) {
        float v = known.empty[around.next];
        if (!known.has[around.next]) {
            const float yaw = (float)around.next * 2 * kPi / DIRS;
            float middle[3], from[3];
            int what, open_;
            const float got = place(feet, head, yaw, cam.pitch, want, middle, &what, &open_);
            at(middle, yaw, cam.pitch, got, from);
            known.empty[around.next] = v = nothing(from, yaw, cam.pitch, 0, seen_[around.next]);
            known.has[around.next] = 1;
        }
        around.empty[around.next] += (v - around.empty[around.next]) * (all ? 1.0f : 0.6f);
        if (++around.next == DIRS) {
            int i;
            around.next = around.busy = 0;
            for (i = 0; i < DIRS; i++)
                around.busy |= around.empty[i] > 0.04f;
        }
    }
}
static float empty(float yaw)
{
    const float d = (yaw < 0 ? yaw + 2 * kPi : yaw) * DIRS / (2 * kPi), part = d - floorf(d);
    const int i = (int)d % DIRS;
    return around.empty[i] * (1 - part) + around.empty[(i + 1) % DIRS] * part;
}
/* Not to where the room is open.  was: its direction before the player turned it */
static void keep(float was)
{
    float limit = 1, turn_ = turned(cam.yaw - was);
    int i;

    for (i = 0; i < DIRS; i++)
        if (around.empty[i] < limit)
            limit = around.empty[i];
    limit = clampf(limit + 0.08f, 0.14f, 1.0f);         /* under the open sky it is the same everywhere */
    if (empty(cam.yaw) <= limit)
        return;
    if (empty(was) <= limit) {                          /* up to the edge */
        for (i = 0; i < 8; i++) {
            turn_ *= 0.5f;
            if (empty(turned(was + turn_)) <= limit)
                was = turned(was + turn_);
        }
        cam.yaw = was;
        return;
    }
    for (i = 1; i <= 36; i++) {                         /* she walked, and it is there already: back to the nearest edge */
        const float step = (float)i * kPi / 36, left = empty(turned(was + step)), right = empty(turned(was - step));
        if (left <= limit || right <= limit) {
            const float to = left <= right ? 1.0f : -1.0f, over = clampf((empty(was) - limit) / 0.15f, 0.15f, 1.0f);
            if (turn_ * to < 0)
                turn_ = 0;
            cam.yaw = turned(was + turn_ + to * 0.055f * over);
            return;
        }
    }
}

static float seen(const float *feet, float head, float want, float pitch)
{
    static int hint[RAYS];
    float middle[3], from[3];
    int what, open_;
    at(middle, cam.yaw, pitch, place(feet, head, cam.yaw, pitch, want, middle, &what, &open_), from);
    return nothing(from, cam.yaw, pitch, 0, hint);
}
/* A low wall or a railing behind her, or the stairs she goes down: it rises over it, looking down a little more, rather than
   being pushed into her (at the head of cf1850's stairs she faded).  Only where looking down by at most 0.4 more helps, by at
   least 0.6 m and to three quarters of its distance (0.6 more was a look from above, at 45 degrees): a wall higher than that, a ceiling or a beam over her, it stays as it was, nearer.  How much
   more, at least, for her there; own: the tilt as the player has it */
static float rise_to(const float *feet, float head, float want, float own)
{
    static const float tries[] = { 0.1f, 0.2f, 0.3f, 0.4f };
    float middle[3], base;
    int what, open_;
    unsigned i;

    base = place(feet, head, cam.yaw, own, want, middle, &what, &open_);
    if (base >= 0.75f * want)
        return 0;
    for (i = 0; i < sizeof tries / sizeof tries[0] && own - tries[i] >= kDown; i++) {
        const float got = place(feet, head, cam.yaw, own - tries[i], want, middle, &what, &open_);
        if (got >= base + 0.6f && got >= 0.75f * want)
            return tries[i];
    }
    return 0;
}
/* Up by 0.02 a frame, the distance easing out after it, and for where she will be in 12 frames too: only for where she is, it
   came too late on cf1850's stairs and she faded all the same.  Down again after half a second, slower, and not where that
   would push it in.  was: how it was tilted before the player did; when they tilt it, it is theirs as it is */
static void rise(const float *feet, float head, float want, float was)
{
    const float own = cam.pitch + cam.over, step = sqrtf(cam.go[0] * cam.go[0] + cam.go[2] * cam.go[2]);
    float middle[3], to;
    int what, open_;

    if (cam.pitch != was || cam.hangs > 0) {
        cam.over = 0, cam.over_stays = 0, cam.bowed = 0;
        return;
    }
    if (cam.over <= 0)
        cam.bowed = 0;
    to = rise_to(feet, head, want, own);
    /* she faces it, near: down at her, where that does not bring it nearer (lift goes down with it, xsg_freecam), and
       steeper as long as each step takes it 0.2 m further out, to 1.2 m: with the wall right behind it only a steep look
       gets it out of her hair (cf0241's hangar: 0.45 m at 0.3, her head the whole picture).  To 40 degrees down, and steeper
       only in a dead end: from 60 degrees the ground filled the picture and her way was not in it; `clear` comes round to the
       freer side meanwhile */
    if (cam.toward > 0) {
        static const float deeper[] = { 0.15f, 0.3f, 0.45f, 0.6f, 0.8f };
        const float lowest = cam.boxed ? kDown : kBowed, room_ = own > lowest ? own - lowest : 0;
        float most = cam.far_ - 0.02f, best = 0;
        unsigned i;
        for (i = 0; i < sizeof deeper / sizeof deeper[0] && deeper[i] * cam.toward <= room_ && most < 1.2f * head / 1.35f; i++) {
            const float got = place(feet, head, cam.yaw, own - deeper[i] * cam.toward, want, middle, &what, &open_);
            if (got >= most + (best > 0 ? 0.2f : 0))
                best = deeper[i] * cam.toward, most = got;
        }
        if (best > to)
            to = best, cam.bowed = 1;
        if (to < cam.over && cam.bowed)     /* held as long as she does: let down, the room it got by it went again (cf0510) */
            to = fminf(cam.over, room_ * cam.toward);
    }
    if (step > 0.001f) {
        const float way[3] = { cam.go[0] / step, 0, cam.go[2] / step }, low[3] = { feet[0], feet[1] + head * 0.5f, feet[2] };
        const float go = xsg_walls_sweep(low, way, 12 * step, kBall, 0, 0);
        const float ahead[3] = { feet[0] + way[0] * go, feet[1] + cam.go[1] / step * go, feet[2] + way[2] * go };
        const float later = rise_to(ahead, head, want, own);
        if (later > to)
            to = later;
    }
    if (to >= cam.over) {
        if (to > 0)
            cam.over_stays = cam.bowed ? 0 : 30;
        cam.over += clampf(to - cam.over, 0.0f, cam.bowed ? 0.015f : 0.02f);
    } else if (cam.over_stays > 0) {
        cam.over_stays--;
    } else {
        const float lower = cam.over - clampf(cam.over - to, 0.0f, cam.bowed ? 0.015f : 0.006f);
        if (place(feet, head, cam.yaw, own - lower, want, middle, &what, &open_) >= cam.far_ - (cam.bowed ? 0.15f : 0.02f))
            cam.over = lower;
    }
    cam.pitch = own - cam.over;
}

/* Nor up to where a room has no ceiling: where more of the picture would be empty than when it looks as it starts.  was:
   how it was tilted before the player did.  When she walks on under the open part with it tilted up, or it is turned
   there, it comes down by itself */
static void tilt(const float *feet, float head, float want, float was)
{
    float now, limit;

    cam.highest = kUp;
    if (xsg_walls_open() || cam.pitch <= kLevel)
        return;
    now = seen(feet, head, want, cam.pitch);
    if (now <= 0.10f)
        return;
    limit = seen(feet, head, want, kLevel) + 0.03f;
    if (limit < 0.10f)
        limit = 0.10f;
    if (now <= limit)
        return;
    if (cam.pitch > was && (was <= kLevel || seen(feet, head, want, was) <= limit))
        cam.pitch = was > kLevel ? was : kLevel;
    else {      /* down from where it was, also while the player tilts it up */
        const float from = cam.pitch > was ? was : cam.pitch;
        cam.pitch = from - 0.03f > kLevel ? from - 0.03f : kLevel;
    }
    cam.highest = cam.pitch;
}

/* The tests: from up to 64 places all over the ground, in 16 directions, how much of the picture has nothing in it.
   One line a room in the log */
static void survey(float want)
{
    const char *ground = UnduDataGetHeader(0, 0x8000);
    const int n = ground ? U16(ground, GROUND_COUNT) : 0;
    int i, k, m, all = 0, some = 0, much = 0, bad_dir = 0, dirs[16] = { 0 }, places = 0;
    float sum = 0, best_sum = 0, worst = 0;

    for (i = 0; i < 64 && i < n; i++) {
        const char *t = PTR(ground, GROUND_TRIANGLES) + TRI * (n <= 64 ? i : (int)((long long)i * n / 64));
        const float *a = corner(ground, t, 0), *b = corner(ground, t, 1), *c = corner(ground, t, 2);
        const float feet[3] = { (a[0] + b[0] + c[0]) / 3, (a[1] + b[1] + c[1]) / 3, (a[2] + b[2] + c[2]) / 3 };
        float best = 1;
        for (k = 0; k < 16; k++) {
            const float yaw = (float)k * kPi / 8, pitch = -0.24f, flat = cosf(pitch);
            float middle[3], from[3], v, got;
            int what, open_;
            got = place(feet, 1.35f, yaw, pitch, want, middle, &what, &open_);
            from[0] = middle[0] + sinf(yaw) * flat * got, from[1] = middle[1] - sinf(pitch) * got, from[2] = middle[2] + cosf(yaw) * flat * got;
            v = nothing(from, yaw, pitch, 1, 0);
            all++, sum += v, some += v > 0.02f, much += v > 0.15f;
            if (v > 0.15f)
                dirs[k]++;
            if (v < best)
                best = v;
            if (v > worst)
                worst = v;
        }
        best_sum += best, places++;
    }
    for (m = 0; m < 16; m++)
        bad_dir += places && dirs[m] * 2 > places;
    fprintf(stderr, "[freecam] survey: map %d places %d nothing %.3f some %.3f much %.3f worst %.2f best %.3f bad %d dirs",
            *(short *)(GameLoopState + 0x50), places, all ? sum / all : 0, all ? (float)some / all : 0, all ? (float)much / all : 0, worst,
            places ? best_sum / places : 0, bad_dir);
    for (m = 0; m < 16; m++)
        fprintf(stderr, " %d", dirs[m]);
    fprintf(stderr, "\n");
}

/* For the pictures in between, which xsg-gpu makes on its own */
static void publish(HudShared *sh, const float *feet, const float *point, float head, float want, float room)
{
    HudLook *l = &sh->look[sh->look_n % HUD_LOOKS];
    const float speed = settings()->mouse * 0.00001f;
    float limit = 1;
    int i, k;

    if (!settings()->between)
        return;
    l->vblank = xsg_frame, l->jump = jumps;
    memcpy(l->point, point, sizeof l->point);
    l->size = head / 1.35f, l->yaw = cam.yaw, l->pitch = cam.pitch, l->dist = cam.far_, l->room = room, l->fov = cam.lens;
    l->used[0] = cam.look_x, l->used[1] = cam.look_y;
    l->per[0] = -speed * settings()->side, l->per[1] = -speed * settings()->up;
    l->pitch_lo = kDown, l->pitch_hi = cam.highest;
    for (i = 0; i < DIRS; i++)
        if (around.empty[i] < limit)
            limit = around.empty[i];
    limit = clampf(limit + 0.08f, 0.14f, 1.0f);
    l->yaw_lo = l->yaw_hi = 0;
    if (empty(cam.yaw) <= limit) {
        while (l->yaw_lo > -0.8f && empty(turned(cam.yaw + l->yaw_lo - 0.05f)) <= limit)
            l->yaw_lo -= 0.05f;
        while (l->yaw_hi < 0.8f && empty(turned(cam.yaw + l->yaw_hi + 0.05f)) <= limit)
            l->yaw_hi += 0.05f;
    }
    l->step_yaw = 0.12f, l->step_pitch = 0.14f;
    l->reach_yaw = cam.yaw - l->step_yaw * (HUD_REACH_YAW / 2), l->reach_pitch = cam.pitch - l->step_pitch * (HUD_REACH_PITCH / 2);
    if (!known.has_reach || known.at.yaw != cam.yaw || known.at.pitch != cam.pitch)
        for (i = 0; i < HUD_REACH_YAW; i++)
            for (k = 0; k < HUD_REACH_PITCH; k++) {
                float middle[3];
                int what, open_;
                known.reach[i][k] = place(feet, head, l->reach_yaw + l->step_yaw * i, clampf(l->reach_pitch + l->step_pitch * k, kDown, kUp), want, middle, &what, &open_);
            }
    known.has_reach = 1, known.at.yaw = cam.yaw, known.at.pitch = cam.pitch;
    memcpy(l->reach, known.reach, sizeof l->reach);
    __atomic_store_n(&sh->look_n, sh->look_n + 1, __ATOMIC_RELEASE);
}

/* What publish() will say of the next step if she goes to `feet` and nobody touches the mouse or the stick: for the new renderer, which shows
   that step before it is there (eg_next.cpp).  Nothing here is changed by it.  0: it is not known */
int xsg_freecam_next(const float *her, HudLook *to)
{
    const HudShared *sh = xsg_hud_shared();
    const char *player = PTR(GameLoopState, GLS_PLAYER);
    float feet[3];
    char was[sizeof cam];
    const HudLook *last;
    float middle[3], got, soft, need, head, want, turn_;
    int i, k, what, open_;

    if (!xsg_freecam_on() || !player || !sh || !sh->look_n || !settings()->between || cam.enters > 0 || xsg_freecam_probe == 5)
        return 0;
    last = &sh->look[(sh->look_n - 1) % HUD_LOOKS];
    memcpy(was, &cam, sizeof cam);
    here.has_over = here.has_on = 0;
    *to = *last;
    head = last->size * 1.35f, want = clampf(settings()->distance + cam.zoom, 1.0f, 8.0f);
    cam.still++;
    centre(player, 0);
    if (ladder(player, 0) | (cam.hangs > 0)) {
        stands(her, feet);
    } else {
        memcpy(feet, her, sizeof feet);
        behind(feet[0] - cam.feet[0], feet[2] - cam.feet[2]);
    }
    turn_ = turned(cam.yaw - last->yaw);
    if (turn_ < last->yaw_lo || turn_ > last->yaw_hi)
        cam.yaw = last->yaw, turn_ = 0;
    got = place(feet, head, cam.yaw, cam.pitch, want, middle, &what, &open_);
    soft = feel(feet, head, want, got, &need);
    away(soft, need);
    memcpy(to->point, middle, sizeof to->point);
    to->yaw = cam.yaw, to->yaw_lo -= turn_, to->yaw_hi -= turn_;
    to->dist = clampf(cam.far_, 0.05f, got > 0.05f ? got : 0.05f);
    to->reach_yaw = cam.yaw - to->step_yaw * (HUD_REACH_YAW / 2);
    if (memcmp(feet, cam.feet, sizeof cam.feet) || turn_ != 0)
        for (i = 0; i < HUD_REACH_YAW; i++)
            for (k = 0; k < HUD_REACH_PITCH; k++) {
                float at_[3];
                to->reach[i][k] = place(feet, head, to->reach_yaw + to->step_yaw * i, clampf(to->reach_pitch + to->step_pitch * k, kDown, kUp), want, at_, &what, &open_);
            }
    memcpy(&cam, was, sizeof cam);
    here.has_over = here.has_on = 0;
    return 1;
}

/* Into a room: behind her, or as near to that as it has some distance and sees the room (she often comes in with a
   closed door at her back) */
static float enter(const char *player, const float *feet, float head, float want)
{
    static const float off[] = { 0, 0.4f, -0.4f, 0.8f, -0.8f, 1.2f, -1.2f, 1.6f, -1.6f };
    const float behind = turned(F32(player, PL_FACING) + kPi);
    float best = -10, yaw = behind, middle[3];
    unsigned i;
    int what, open_;

    for (i = 0; i < sizeof off / sizeof off[0]; i++) {
        const float a = turned(behind + off[i]);
        const float got = place(feet, head, a, cam.pitch, want, middle, &what, &open_);
        const float good = clampf(got / 2.2f, 0.0f, 1.0f) - 0.22f * (off[i] < 0 ? -off[i] : off[i]) - 1.5f * empty(a);
        if (good > best + 0.01f)
            best = good, yaw = a;
    }
    return yaw;
}

/* game.c, every frame of the field: its walls are read while a script has the camera too */
void xsg_freecam_read(void)
{
    if (wanted())
        xsg_walls_ready();
}

/* game.c, after the game's own camera.  fresh: a room was entered, or the camera has been set anew. */
void xsg_freecam(int fresh)
{
    char *player = PTR(GameLoopState, GLS_PLAYER), *view = xglStudioGetCamera2(0);
    HudShared *sh = xsg_hud_shared();
    const unsigned flags = U32(GameLoopState, GLS_FLAGS);
    const int walks = !(flags & 0x8000) && !XTK_getWindowOwner();
    const float *her;
    float feet[3], middle[3], world[4][4], want, got, soft, need, head, was, tilted, lift, room = 0, before;
    int what, open_;

    /* mode 0xff, flag 8: a script has the camera */
    if (!wanted() || !player || !view || !xsg_walls_ready() || GameLoopState[GLS_CAMERA_MODE] == 0xff ||
        (GameLoopState[GLS_CAMERA_FLAGS] & 8)) {
        leave(view);
        return;
    }
    her = (const float *)(player + PL_POSITION);
    head = 0.9f * tall(player);
    want = clampf(settings()->distance + cam.zoom, 1.0f, 8.0f);
    if (fresh || !cam.on) {
        const float dx = her[0] - cam.feet[0], dy = her[1] - cam.feet[1], dz = her[2] - cam.feet[2];
        const int map = *(const short *)(GameLoopState + 0x50);
        /* back from a menu, a talk or a fight where she was (a fight puts her back 0.6 m off): it goes on from where it was.  Set
           anew, behind her at its whole distance, it moved 0.25 m in the first frames back from a fight and 0.9 m at once after the
           menu where a wall had held it nearer (cf0239).  Not while it is still finding its way into the room: set anew again,
           the room's first frames begin again */
        fresh = !(cam.far_ > 0 && cam.enters == 0 && map == cam.map && dx * dx + dy * dy + dz * dz < 1.0f);
        if (fresh && map != cam.map)
            cam.steers = 1;     /* (and not again in the room's first frames, set anew there) */
        cam.on = 1, cam.map = map, jumps++;
        taken(sh);
        if (fresh) {
            cam.pitch = kLevel, cam.over = 0, cam.over_stays = 0;
            cam.still = 0, cam.enters = 6;
            cam.lens = settings()->lens;
        }
    }
    was = cam.yaw, tilted = cam.pitch;
    ladder(player, fresh), stands(her, feet);
    xsg_walls_frame(feet, want + 3.0f);
    here.has_over = here.has_on = 0;
    remember(feet, head, want);
    measure(feet, head, want, fresh);
    if (cam.enters > 0) {                   /* (the doors are known one frame later than the room) */
        const float before = cam.yaw;
        cam.enters--;
        cam.yaw = enter(player, feet, head, want);
        /* put there anew at first, or when a door found late turns it away; otherwise it goes on from where it is: put anew
           every frame, it moved 0.25 m in the first two frames back from a fight, where she still steps (cf0239) */
        if (fresh || fabsf(turned(cam.yaw - before)) > 0.5f)
            cam.far_ = 0, jumps++;
        was = cam.yaw;
    }
    if (xsg_freecam_probe == 5) {       /* the direction the test wants, wherever the room is open */
        cam.yaw = was = xsg_freecam_want[0], cam.pitch = xsg_freecam_want[1];
        cam.far_ = 0, cam.enters = 0, cam.over = 0, cam.over_stays = 0;     /* (as it was before, its own tilt went on afterwards) */
    } else if (walks) {
        turn(sh);
        centre(player, fresh);
        if (cam.hangs <= 0)
            follow(player), clear(player, feet, head, want);
        if (sh)
            __atomic_store_n(&sh->look_frame, xsg_frame, __ATOMIC_RELEASE);     /* the mouse is wanted */
    }
    taken(sh);
    /* how the player (or the button) tipped it: not what tilt() and rise() do of themselves.  Taken to go on, rise()'s 0.02 a frame
       up was a look from above in 12 frames, which a lintel behind her stopped: feel() brought it in for it and rise() came back
       down, in and out between 0.5 and 1.05 m at the head of cf1850's stairs */
    cam.tip = cam.pitch - tilted;
    if (xsg_freecam_probe != 5)
        keep(was), tilt(feet, head, want, tilted), rise(feet, head, want, tilted);
    {
        int k;
        cam.spin = turned(cam.yaw - was);
        for (k = 0; k < 3; k++)
            cam.go[k] = feet[k] - cam.feet[k];
        /* put there anew (a room's first frame, a door found late), the test's own direction, or a jump (a lift's floor, a script
           putting her elsewhere): no way ahead */
        if (fresh || cam.far_ == 0 || xsg_freecam_probe == 5 || cam.go[0] * cam.go[0] + cam.go[1] * cam.go[1] + cam.go[2] * cam.go[2] > 0.25f)
            cam.spin = cam.tip = 0, cam.go[0] = cam.go[1] = cam.go[2] = 0;
    }

    got = place(feet, head, cam.yaw, cam.pitch, want, middle, &what, &open_);
    soft = feel(feet, head, want, got, &need);
    if (cam.far_ == 0)
        cam.far_ = soft, cam.room = -1, cam.out = cam.in = 0, cam.stays = 0, need = 0;
    before = cam.far_;
    away(soft, need);
    /* Turned into a wall faster than it may come in (a pillar's edge a few frames off when the player turns at full speed, too
       late for feel()): it turns only as far as brings it 0.2 m nearer this frame, and the rest in the next ones as it comes
       in.  It jumped 0.2 to 0.4 m in one frame there (cf1850, cf3010); left on the other side of the wall it would look
       through it */
    if (before - got > 0.2f && !fresh && xsg_freecam_probe != 5 && (cam.yaw != was || cam.pitch != tilted)) {
        const float turn_ = turned(cam.yaw - was), tip = cam.pitch - tilted;
        float lo = 0, hi = 1;
        int k;
        for (k = 0; k < 6; k++) {
            const float f = (lo + hi) / 2;
            if (place(feet, head, turned(was + turn_ * f), tilted + tip * f, want, middle, &what, &open_) >= before - 0.2f)
                lo = f;
            else
                hi = f;
        }
        cam.yaw = turned(was + turn_ * lo), cam.pitch = tilted + tip * lo, cam.spin = turned(cam.yaw - was);
        got = place(feet, head, cam.yaw, cam.pitch, want, middle, &what, &open_);
    }
    if (cam.far_ > got)
        cam.far_ = got, cam.out = cam.in = 0, cam.stays = 20;     /* at once: never on the other side of a wall */
    if (cam.far_ < 0.05f)
        cam.far_ = 0.05f;
    /* She faces it and a wall holds it near (she walks toward it, or stands so): it looks at her, not over her head.  Looking
       over her as it does behind her, a third of a metre out it was above her and she under the picture (cf0241).  Near by
       the wall as it would be without its look down: the look down takes it out, and by its own distance it let go of her,
       came down, in again, and down at her again, out and in by 1.5 m every second or two (the Durandal, cf0510) */
    {
        float at[3];
        int hit, gap;
        const int faces = walks && fabsf(turned(F32(player, PL_FACING) - cam.yaw)) < 1.05f &&
                          (cam.far_ < 0.5f * want ||
                           (cam.over > 0 && place(feet, head, cam.yaw, cam.pitch + cam.over, want, at, &hit, &gap) < 0.5f * want));
        cam.toward = fresh ? 0 : clampf(cam.toward + (faces && cam.hangs <= 0 ? 0.1f : -0.04f), 0.0f, 1.0f);
    }
    lift = xsg_look_lift(cam.far_, head / 1.35f) * (1 - 0.7f * cam.toward);
    xsg_look_place(middle, cam.yaw, cam.pitch, cam.far_, 0, world);
    if (cam.far_ < 2.5f * head / 1.35f) {
        static const float above[3] = { 0, 1, 0 };
        const float most = 0.75f * head / 1.35f, limit = xsg_walls_sweep(world[3], above, most, kBall / 3, 0, 0);
        const float step = sqrtf(cam.go[0] * cam.go[0] + cam.go[2] * cam.go[2]);
        float there = xsg_walls_sweep(world[3], above, most, kBall, 0, 0);
        /* and where it will be in 10 frames as she goes on: a beam she walks under brought it down 0.4 m at once (cf0239) */
        if (step > 0.001f) {
            const float way[3] = { cam.go[0] / step, 0, cam.go[2] / step };
            const float go = xsg_walls_sweep(world[3], way, 10 * step, kBall, 0, 0);
            const float on[3] = { world[3][0] + way[0] * go, world[3][1], world[3][2] + way[2] * go };
            const float later = xsg_walls_sweep(on, above, most, kBall, 0, 0);
            if (later < there)
                there = later;
        }
        /* where the ball grazes a wall it comes far at one time and not at the next */
        if (cam.room < 0)
            cam.room = there, cam.low = 0;
        if (there < cam.room)       /* (while she walks it has to follow: up over her head when she backs to a wall) */
            cam.room += (there - cam.room) * 0.12f, cam.low = memcmp(cam.feet, feet, sizeof cam.feet) ? 0 : 45;
        else if (cam.low > 0)
            cam.low--;
        else
            cam.room += (there - cam.room) * 0.06f;
        if (cam.room > limit)
            cam.room = limit;                       /* at once: never through a ceiling */
        room = cam.room;
        if (lift > room)
            lift = room;
        if (cam.toward > 0)
            room = lift;            /* (xsg-gpu's pictures between take the lift up to `room`) */
    } else {
        cam.room = -1;
    }
    memcpy(cam.feet, feet, sizeof cam.feet);
    if (sh)
        publish(sh, feet, middle, head, want, room);
    world[3][1] += lift, middle[1] += lift;
    memcpy(&F32(view, CAM_POSITION), world[3], 12);
    memcpy(cam.at, world[3], sizeof cam.at);
    {
        const float *at_ = &F32(view, CAM_POSITION), size = head / 1.35f;
        const float x = at_[0] - her[0], z = at_[2] - her[2], high = at_[1] - her[1];
        const float y = high - clampf(high, 0.0f, head * 1.08f);    /* (from the line between her feet and her head) */
        const float d = sqrtf(x * x + y * y + z * z);
        cam.shows = clampf((d - kGone * size) / ((kWhole - kGone) * size), 0.0f, 1.0f);
        /* where she faces it, held near, she fades from 1.2 m to less than half: on a narrow walkway it stays half a metre from
           her, and her hair, looked down on, filled the picture (cf0241) */
        cam.shows *= 1 - cam.toward * 0.6f * (1 - clampf((d - 0.5f * size) / (0.7f * size), 0.0f, 1.0f));
    }
    memcpy(view + CAM_LOOK_AT, middle, sizeof middle);
    memcpy(view + CAM_FOCUS, middle, sizeof middle);
    F32(view, CAM_ROTATION + 0) = cam.pitch;
    F32(view, CAM_ROTATION + 4) = cam.yaw;
    F32(view, CAM_ROTATION + 8) = 0;
    if (F32(view, CAM_LENS) != cam.lens)
        cam.was = F32(view, CAM_LENS);
    cam.lens = settings()->lens;
    F32(view, CAM_LENS) = cam.lens;

    xsg_freecam_info[0] = cam.yaw, xsg_freecam_info[1] = cam.pitch, xsg_freecam_info[2] = want, xsg_freecam_info[3] = cam.far_;
    xsg_freecam_info[4] = (float)what, xsg_freecam_info[5] = (float)open_, xsg_freecam_info[6] = (float)xsg_walls_count();
    if (xsg_freecam_probe)
        xsg_freecam_info[7] = nothing(&F32(view, CAM_POSITION), cam.yaw, cam.pitch, 1, 0);
    if (xsg_freecam_probe == 2)
        survey(want), xsg_freecam_probe = 1;
    if (xsg_freecam_probe == 4) {       /* the room's shape, beside [debug] freecam_patch */
        const char *path = xsg_cfg("debug.freecam_patch"), *ground = UnduDataGetHeader(0, 0x8000);
        char name[512];
        FILE *f;
        snprintf(name, sizeof name, "%s.%d", path ? path : "room", *(short *)(GameLoopState + 0x50));
        if ((f = fopen(name, "wb")) != 0) {
            int i, k, n = ground ? U16(ground, GROUND_COUNT) : 0;
            xsg_walls_dump(f);
            fwrite(&n, 4, 1, f);
            for (i = 0; i < n; i++) {
                const char *t = PTR(ground, GROUND_TRIANGLES) + TRI * i;
                for (k = 0; k < 3; k++)
                    fwrite(corner(ground, t, k), 4, 3, f);
                fwrite(t + TRI_NEIGHBOUR, 2, 4, f);
            }
            fclose(f);
        }
        xsg_freecam_probe = 1;
    }
    if (xsg_freecam_probe == 3)
        xsg_walls_again(), cam.on = 0, cam.far_ = 0, xsg_freecam_probe = 1;     /* (placed anew, not going on from where it was) */
    xsg_walls_done();
}
