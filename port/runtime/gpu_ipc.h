/*
 * Stage 9: shared-memory protocol between the 32-bit game (gs_bridge.cpp) and
 * the 64-bit renderer process xsg-gpu (port/gpu/xsg_gpu.cpp).
 *
 * One memfd, created by the game and inherited by xsg-gpu as fd XSG_GPU_FD
 * (3).  Both sides map it whole.  Only 32-bit fields and 32-bit atomics are
 * shared, so the layout is the same in an i386 and an x86-64 process.
 *
 *   [0, 4096)                 GpuShm header
 *   [4096, 4096+RING)         command ring (single producer = game,
 *                             single consumer = xsg-gpu)
 *   [.., +REPLY)              reply area (VRAM copy / transfer FIFO data)
 *
 * Ring: wpos/rpos are free-running byte counters (mod 2^32); RING is a power
 * of two, every message is a multiple of 16 bytes and starts on a 16-byte
 * boundary, so a 16-byte header always fits before the end.  A message that
 * does not fit before the end is preceded by GPU_MSG_PAD covering the rest.
 * The producer publishes wpos after the payload is written (release); the
 * consumer publishes rpos after it has finished with a message (release).
 * Blocking is by futex on the counters themselves (shared, not PRIVATE),
 * with a waiter flag so the fast path makes no system call.  The producer
 * blocks when the ring is full (back-pressure, never a drop).
 *
 * Synchronous requests (GPU_MSG_READ_VRAM, GPU_MSG_READ_FIFO) carry a
 * sequence number in `a`; the renderer writes the reply area, then stores
 * reply_seq = a and wakes it.
 */
#ifndef XSG_GPU_IPC_H
#define XSG_GPU_IPC_H

#include <stdint.h>

#define XSG_GPU_MAGIC 0x55504758u /* "XGPU" */
#define XSG_GPU_VERSION 13u
#define XSG_GPU_VERSION_NO_ACH 12u /* the same blocks without the ACH one: recordings (tools/agent/gpustream.py) still play */
#define XSG_GPU_FD 3
#define XSG_GPU_LOST 75 /* xsg-gpu's exit status when the graphics card was lost: the game starts another (gpu_client.cpp Relaunch) */
#define XSG_GPU_READY_TELLS 3u /* GpuShm::ready: the player reads a message box of xsg-gpu's, which ends after it */
#define XSG_GPU_RUNNING 76 /* xsg-gpu's exit status when another copy of the game runs with the same settings (once.cpp): the game ends quietly */
#define XSG_GPU_HDR (256u << 10)
#define XSG_GPU_RING (32u << 20)    /* 3 vsyncs of the busiest battle; all of it is in RAM, for both processes */
#define XSG_GPU_REPLY (4u << 20)
#define XSG_GPU_AUDIO (256u << 10)
#define XSG_GPU_AUDIO_OFF (XSG_GPU_HDR + XSG_GPU_RING + XSG_GPU_REPLY)
/* The native PC menu's state and commands (port/runtime/pcmenu/pm_shared.h PmShared) */
#define XSG_GPU_PM (2u << 20)
#define XSG_GPU_PM_OFF (XSG_GPU_AUDIO_OFF + XSG_GPU_AUDIO)
/* RetroAchievements: the client's state, its notices and its HTTP requests (port/runtime/ach_shared.h AchShared) */
#define XSG_GPU_ACH (2u << 20)
#define XSG_GPU_ACH_OFF (XSG_GPU_PM_OFF + XSG_GPU_PM)
/* The inspector's (port/runtime/inspect_shared.h InspectShared), after ACH */
#define XSG_GPU_INSPECT (128u << 10)
#define XSG_GPU_SHM_SIZE (XSG_GPU_HDR + XSG_GPU_RING + XSG_GPU_REPLY + XSG_GPU_AUDIO + XSG_GPU_PM + XSG_GPU_ACH + XSG_GPU_INSPECT)
/* The picture of a save made while the game goes on (GPU_THUMB_LATER), at the end of that block */
#define XSG_GPU_PIC_MAX (480u * 270u * 3u)
typedef struct {
    volatile uint32_t seq;      /* of the message it answers, stored last */
    uint32_t w, h;              /* 0: there was no picture */
    uint32_t pad;
    uint8_t rgb[XSG_GPU_PIC_MAX];
} GpuPic;
#define XSG_GPU_PIC_OFF (XSG_GPU_PM_OFF + XSG_GPU_PM - (uint32_t)sizeof(GpuPic))

/* Audio (port/gpu/audio.cpp): the game's sound driver renders the SPU2 mix (48 kHz
   stereo s16) into this single-producer / single-consumer ring; xsg-gpu plays it
   through an SDL3 audio stream (PipeWire / Pulse / ALSA), pulled at the device's own
   pace.  wpos / rpos count frames (wrap at 2^32); the game keeps about `target_ms`
   queued.  When the game stalls and the ring runs dry, xsg-gpu holds the last sample
   decaying to silence and ramps the audio back in (no clicks); `underruns` counts those.
   on = 1 once the game writes (audio enabled); 0: xsg-gpu keeps the device closed. */
#define XSG_GPU_AUDIO_FRAMES 32768u /* power of two: 683 ms */
typedef struct GpuAudio {
    volatile uint32_t on, rate, wpos, rpos;
    volatile uint32_t underruns, played_lo, played_hi, pad[9];
    int16_t pcm[XSG_GPU_AUDIO_FRAMES * 2];
} GpuAudio;

enum {
    GPU_MSG_PAD = 0,       /* skip to the end of the ring */
    GPU_MSG_GIF = 1,       /* a = path (1..3), payload = GIF qwords */
    GPU_MSG_PRIV = 2,      /* a = register offset (0x0000..0x1FFF), payload = u64 */
    GPU_MSG_VSYNC = 3,     /* a = vblank number, b = field (0/1); | GPU_VSYNC_HELD: the game stands still (pm_system.c),
                              the picture is the last one: only the UI and the input go on */
    GPU_MSG_READ_VRAM = 4, /* a = seq: copy all 4 MB of local memory to the reply area */
    GPU_MSG_READ_FIFO = 5, /* a = seq, b = qwords: local->host transfer data (TRXDIR 1) */
    GPU_MSG_QUIT = 6,
    GPU_MSG_KICKS = 7,     /* a = GPU_KICKS_*: whose the PATH1 packets that follow are; no payload */
    GPU_MSG_UI_IMAGE = 9,  /* a = image id (1: the title picture), b = w | h << 16; payload: RGBA32 (PS2 alpha) */
    GPU_MSG_SETUP = 10,    /* a = seq; payload: GpuSetupReq.  xsg-gpu shows the setup screen until the user picks a
                              valid disc image or quits, then writes GpuSetupReply to the reply area (port/docs/SETUP.md) */
    GPU_MSG_UI_FILE = 12,  /* payload: the menu's texture page (endou\\menu01.xtx) as on the disc: the native menu's portraits */
    GPU_MSG_THUMB = 13,    /* a = seq, b = w | h << 16: the picture shown now, without any UI, scaled to w x h RGB in the reply
                              area (a save's picture);
                              b | GPU_THUMB_LATER: into GpuPic, some vsyncs later, and nobody waits. a = b = 0: the menu's backdrop */
    GPU_MSG_EG = 16,       /* the new renderer's (eg_ipc.h): a = EG_*, b = id */
    GPU_MSG_UI_DOC = 15,   /* a = PmUmnDoc.serial, b = files; payload: uint32_t size[b], then the JPEGs, each padded to 4 bytes:
                              the pictures of the U.M.N. text being read (page_umn.cpp).  b = 0: there is none any more */
    GPU_MSG_UI_PRESS = 14, /* payload: a button of the native menu's UI, as text ("ok", "down", "mouse=960/540"): the test controller */
    GPU_MSG_UI_SHOT = 11,  /* payload: a path (NUL-terminated): the next vsync's finished picture, UI included, as a PNG
                              (agent.c `s PATH`); PATH|t: at t between the game's last two steps (xsg_gpu.cpp After) */
};

#define GPU_THUMB_LATER 0x80000000u

/* First-run setup (GPU_MSG_SETUP): sent by the game before anything reads the disc when no usable
   disc image is configured.  reason is an XSG_ISO_* code (xsg_iso_check.h) for `path`, the image the
   game tried ("" when none was found).  The reply's path is validated and already saved as
   [game] iso in settings.ini; ok = 0: the user quit. */
#define XSG_GPU_SETUP_PATH 4096
typedef struct {
    uint32_t reason;
    uint32_t pad[3];
    char path[XSG_GPU_SETUP_PATH];
    char search_dir[XSG_GPU_SETUP_PATH];   /* where the game looked (<game_dir>/iso), for the message */
} GpuSetupReq;
typedef struct {
    volatile uint32_t ok;
    uint32_t pad[3];
    char path[XSG_GPU_SETUP_PATH];
} GpuSetupReply;

/* GPU_MSG_KICKS: whose the PATH1 packets after it are, for the new engine (engine/eg.h Kicks), which takes each kind of packet its
 * own way.  The values are fixed: recordings (*.gpu) made with them must still play. */
enum {
    GPU_KICKS_BATCH = 1,      /* a model's batch: set 0's strip and lit loops, set 2's characters (VU1_PROGRAMS.md) */
    GPU_KICKS_PROGRAM = 8,    /* any other VU1 program (a screen effect, 2D): its own GS vertices */
    GPU_KICKS_OTHERS = 9,     /* the program is done: what follows is no VU1 program's */
};

typedef struct {
    uint32_t type, len; /* len = payload bytes (multiple of 16) */
    uint32_t a, b;
} GpuMsg;

typedef struct {
    uint32_t magic, version, ring_size, reply_size;
    uint32_t life;                  /* xsg-gpus the game started again after a lost card (gpu_client.cpp Relaunch); 0: the first */
    uint32_t engine_off;            /* 1: the new engine crashed xsg-gpu three times at its start; the PS2 graphics chip draws for this run */
    uint32_t pad0[10];
    /* producer-owned */
    volatile uint32_t wpos;
    volatile uint32_t wpos_waiting; /* consumer sleeps on wpos */
    volatile uint32_t game_vblank; /* the game's latest vblank (xsg-gpu skips presents when behind it) */
    /* The game's clock (kernel.c): vblank n is over at vblank0 + n * period, ns of CLOCK_MONOTONIC, which is the same in both
       processes.  period 0: it keeps no time (uncapped).  Seqlock as GpuPad. */
    volatile uint32_t clock_seq, period_ns, vblank0_lo, vblank0_hi;
    uint32_t pad1[9];
    /* consumer-owned */
    volatile uint32_t rpos;
    volatile uint32_t rpos_waiting; /* producer sleeps on rpos */
    uint32_t pad2[14];
    /* replies (consumer-owned) */
    volatile uint32_t reply_seq;
    uint32_t pad3;
    volatile uint32_t ready;        /* 1 once xsg-gpu has its device up, 2 = failed, XSG_GPU_READY_TELLS */
    volatile uint32_t vsyncs_done;
    volatile uint32_t alive;        /* counted on while the window holds the reading thread (port/gpu/alive.h) */
    volatile uint32_t bye;          /* 1: xsg-gpu ends of its own (port/gpu/bye.h); an end without it is a kill from outside */
    uint32_t pad4[10];
} GpuShm;

/* Stage 10: live controller state, written by xsg-gpu (SDL3 keyboard and
 * gamepad, port/docs/STAGE10_INPUT.md) and read by the game's scePadRead
 * once per call.  At XSG_GPU_PAD_OFF inside the 4096-byte header page.
 * Seqlock: the writer makes `seq` odd, writes, then makes it even again;
 * the reader retries while seq is odd or changed under it.  All zero (the
 * memfd's initial state, and what a headless xsg-gpu leaves it at) means
 * no live input: the game uses a neutral pad. */
#define XSG_GPU_PAD_OFF 1024u
typedef struct {
    volatile uint32_t seq;
    volatile uint32_t active;      /* 1 once xsg-gpu publishes input */
    volatile uint32_t buttons;     /* SCE_PAD mask, active high (0x0040 CROSS...) */
    volatile uint32_t stick[4];    /* rx, ry, lx, ly as the DS2 sends them, 0x80 = centre */
    volatile uint32_t press[12];   /* DS2 pressure order: R L U D tri O X sq L1 R1 L2 R2 */
    volatile uint32_t gamepads;    /* number of open SDL gamepads */
    volatile uint32_t updates;     /* bumped on every publish (diagnostics) */
    volatile uint32_t rumble;      /* written by the game (scePadSetActDirect), outside seq: bits 0-7 the large motor's
                                      speed, bit 8 the small one on */
    volatile uint8_t downs[16];    /* presses per SCE_PAD bit (counters): a press and its release between two reads still
                                      count (xsg_taps.h) */
    volatile uint32_t rumble_beat; /* bumped by the game with each rumble write: xsg-gpu stops the motors when it stands still */
    uint32_t reserved[5];
} GpuPad;

/* Native mouse (port/docs/MOUSE.md): the pointer, written by xsg-gpu every frame and read
 * by the game once per vblank (mouse.cpp Update).  Same seqlock as GpuPad.
 * Positions are in the game's 512 x 448 space, x16 (fixed point).
 * Counters only grow: the game diffs them against the last vblank's. */
#define XSG_GPU_MOUSE_OFF 1536u
enum { GPU_MOUSE_UI_TITLE = 1, GPU_MOUSE_UI_BATTLE_CMD = 2, GPU_MOUSE_UI_PROMPT = 3, GPU_MOUSE_UI_SETTINGS = 4 /* xsg-gpu only */, GPU_MOUSE_UI_SKIP = 5,
       GPU_MOUSE_UI_CHOICE = 6, GPU_MOUSE_UI_BATTLE_LIST = 7, GPU_MOUSE_UI_RG = 8, GPU_MOUSE_UI_CASINO = 9,
       GPU_MOUSE_UI_XENOCARD = 10, GPU_MOUSE_UI_TURBO = 11 /* xsg-gpu only */ };
typedef struct {
    volatile uint32_t seq;
    volatile uint32_t active;      /* 1: mouse play on ([mouse] enabled) and the pointer in the window */
    volatile int32_t x, y;         /* the pointer in the game's space (x16); outside 0..511 beside the picture's 4:3 part */
    volatile uint32_t held;        /* bit 0 left, 1 right, 2 middle, 3 back, 4 forward */
    volatile uint32_t down[5];     /* presses per button (counters) */
    volatile uint32_t up[5];       /* releases per button (counters) */
    volatile int32_t wheel;        /* notches, up positive (sum) */
    volatile uint32_t moves;       /* motion events (counter) */
    volatile uint32_t field;       /* [mouse] field: 0 off, 1 hold to walk, 2 click to walk */
    volatile uint32_t ui_over;     /* the pointer is over a UI panel (the scene under it is not pickable) */
    volatile uint32_t flags;       /* bit 0 hover selects, 1 a left click on nothing is CIRCLE */
    volatile int32_t pick;         /* the engine: the object id under the pointer (actor + 1, or a hook's object 65..255), 0 none, -1 unknown */
    volatile uint32_t walk_radius; /* [mouse] run_radius: game px from the player at which walking becomes a run */
    volatile int32_t ui_kind;      /* what the pointer is over in the modern UI's own layout (GPU_MOUSE_UI_*), 0 none */
    volatile int32_t ui_index;     /* its index (row, or the DS2 mask of a prompt) */
    /* written by the game (mouse.cpp), its own seqlock: what the pointer is over */
    volatile uint32_t g_seq;
    volatile uint32_t g_hot;       /* 1: over something clickable (the hand cursor) */
    volatile int32_t g_outline[2]; /* object ids the engine outlines: [0] selected, [1] hovered */
    volatile uint32_t g_hoverable[8];   /* object ids (bit = id - 1, 1..256) the renderer outlines under the pointer, at once */
    volatile uint32_t g_skip;      /* a skippable cutscene this frame (mouse.cpp xsg_skip_hold): bits 0-7 hold progress
                                      (255 = done), bit 8 skippable, bit 9 recent input (show the prompt) */
    volatile uint32_t g_caption_len; /* the movie caption to show now (disc.c xsg_movie_caption_frame -> mouse.cpp
                                        xsg_caption_set): g_caption's UTF-8 bytes ('\n' between lines), 0 none */
    char g_caption[256];
    volatile uint32_t marks[8];    /* the engine, outside the seqlocks: object ids (bit = id) it saw in its last picture and cast no shadow
                                      for (eg_light.cpp): their game marks stay (eg_marks.cpp) */
    volatile uint32_t g_use;       /* under the hand, a thing with no outline (g_seq): 1 a door ("Open"), 2 a terminal, desk or switch ("Use") */
    uint32_t reserved[17];
} GpuMouse;

/* In-game menu (port/docs/MENU.md): the settings the game process applies
 * live, written by xsg-gpu's menu (port/gpu/menu/) and polled by the game
 * once per vblank (kernel.c -> gpu_client.cpp xsg_gpu_settings_poll).  Same
 * seqlock as GpuPad.  All zero (valid = 0) = no menu: the game keeps its
 * environment / built-in defaults. */
/* What the player sees outside the menus: hud_shared.h HudShared (hud.c, port/gpu/ui/) */
#define XSG_GPU_HUD_OFF 4096u

#define XSG_GPU_SETTINGS_OFF 2048u
#define XSG_GPU_FRAME_US_KEEP 0xffffffffu /* frame_us: leave the game's pacing alone */
typedef struct {
    volatile uint32_t seq;
    volatile uint32_t valid;       /* 1 once xsg-gpu publishes settings */
    volatile uint32_t frame_us;    /* vblank period in us; 0 = uncapped; FRAME_US_KEEP = no change */
    volatile uint32_t audio_on;    /* 0 = muted */
    volatile uint32_t vol[5];      /* master, music, effects, voice, movie: 0..100 (percent) */
    volatile uint32_t restart;     /* nonzero: the game restarts itself (re-exec) */
    volatile uint32_t open_req;    /* the game asks for the system screen: bumped per request (title Settings) */
    volatile uint32_t quit_req;    /* ... or to quit (title Quit) */
    volatile uint32_t hold;        /* XSG_GPU_HOLD_*: the game stands still while any is set (pcmenu/pm_system.c); outside seq */
    volatile uint32_t wide_w;      /* the picture's width in PS2 pixels (512: 4:3, 684: 16:9, 918: 21:9): the game culls for
                                      it; 0: not known; outside seq */
    volatile uint32_t photo_step;  /* photo mode (HOLD_PHOTO): bumped, the game goes on by one step and stands still again; outside seq */
    volatile uint32_t photo_party[2];  /* ... and the game's answer while it stands: the actors of the party and what they hold, bit slot - 1 */
    volatile uint32_t photo_leader;    /* ... the slot of the party's leader (actor + 1), 0 none */
    uint32_t reserved[14];
} GpuSettings;
#define XSG_GPU_HOLD_SCREEN 1u     /* the system screen is up, or wanted */
#define XSG_GPU_HOLD_AWAY 2u       /* the window is in the background: silence too */
#define XSG_GPU_HOLD_LOG 4u        /* what was said is being read (port/gpu/ui/log.cpp) */
#define XSG_GPU_HOLD_MAP 8u        /* the large map is open (port/gpu/ui/minimap.cpp) */
#define XSG_GPU_HOLD_PHOTO 16u     /* photo mode is open (port/gpu/ui/photo.cpp) */
#define GPU_VSYNC_HELD 0x100u

#ifdef __cplusplus
static_assert(sizeof(GpuMouse) % 4 == 0 && sizeof(((GpuMouse*)0)->reserved) == 68, "GpuMouse: the caption came out of reserved (89 words before), the engine's marks (8), g_use (1)");
static_assert(sizeof(GpuAudio) == 64 + XSG_GPU_AUDIO_FRAMES * 4 && sizeof(GpuAudio) <= XSG_GPU_AUDIO, "audio ring layout");
static_assert(sizeof(GpuSetupReq) == 16 + 2 * XSG_GPU_SETUP_PATH && sizeof(GpuSetupReply) == 16 + XSG_GPU_SETUP_PATH &&
              sizeof(GpuSetupReply) <= XSG_GPU_REPLY, "setup layout (32 / 64-bit)");
static_assert(sizeof(GpuMouse) == 512 && XSG_GPU_MOUSE_OFF + sizeof(GpuMouse) <= XSG_GPU_SETTINGS_OFF &&
              XSG_GPU_PAD_OFF + sizeof(GpuPad) <= XSG_GPU_MOUSE_OFF, "mouse block layout");
#endif

#endif
