#include "common.h"
#include "shared.h"
#include "main/xgl_thread.h"
#include "game_over.h"
#include "main/xgl_packet.h"

extern GameLoopStatePrefix GameLoopState;

/* GameLoopState.scene_id value that routes GameOver to the ending screen. */
#define GAME_END_SCENE_ID 9998

/* EE RAM staging buffer for the compressed image and the decoded image
 * that DrawImage presents. */
#define IMAGE_LOAD_BUFFER 0x010e0000
#define IMAGE_FRAME_BUFFER 0x01000000

/* PadData.half_2a press bits used by the ending prompts: 0x20 accepts
 * both questions, 0x40 declines the save question. */
#define PAD_DECIDE 0x20
#define PAD_CANCEL 0x40

/* GameEnd's prompt outcome. */
#define END_CHOICE_SAVE 1
#define END_CHOICE_QUIT 2

/* GS ALPHA_1 register: blend = ((A - B) * C >> 7) + D with the FIX
 * coefficient in bits 32..39 (SCE_GS_SET_ALPHA layout). */
#define GS_ALPHA(a, b, c, d, fix) \
    ((u64)(a) | ((u64)(b) << 2) | ((u64)(c) << 4) | ((u64)(d) << 6) | \
     ((u64)(fix) << 32))

/* One frame of the fade-out: present the image, program the ALPHA_1
 * register of a TestEnv packet with the new fade level, send the packet
 * and wait for the next frame. The original's schedule keeps this block
 * apart from the per-frame outcome check that follows it (no instruction
 * of the alpha update is hoisted above that check); a do/while(0)
 * statement macro reproduces that barrier. Receipt: attempt-68a6449851d1
 * forms 03 (plain statements, hoists slti/addiu above the outcome bne at
 * 0x00254078) vs 04 (wrapped in do{...}while(0), keeps the original
 * schedule) - the wrapper is what keeps the order, not a coincidence of
 * that one build. */
#define DRAW_FADE_FRAME(env, alpha)                                     \
    do {                                                                \
        DrawImage((void *)IMAGE_FRAME_BUFFER);                          \
        (env)[4] = GS_ALPHA(2, 0, 2, 1, (alpha));                       \
        FlushCache(0);                                                  \
        sceVif1PkRef(xglPacketGetCurrent(), (env), 6, 0, 0, 0);         \
        xglSleep();                                                     \
    } while (0)

/*
 * sRender's destination-buffer selector: folded (with a fixed high bit)
 * into the register DrawImage primes at TestEnv0[4] before the two-part
 * image transfer below. Only this halfword is evidenced here (see
 * src/main/map_1.c's MapRenderState for the same object's callback member
 * and src/main/window_tex_load.c's UmnRenderSize for the screen-size
 * halfwords).
 */
/* DrawBack reads the framebuffer-page halfword at sRender +0x14. */
typedef struct {
    u8 unmodeled_00[0x14];
    u16 framebuffer_page;
    u8 unmodeled_16[0x0a];
    u16 buffer_select;
} DrawImageRenderState;

extern DrawImageRenderState sRender;

extern void sceVif1PkCnt(XglPacket *packet, int count);
extern void sceVif1PkAddDataN(XglPacket *packet, const void *data, int count);
extern u64 TestEnv_0_00369CC0[12];
extern unsigned char TransEnv_1_00369D20[];
extern unsigned char FlushEnv_2_00369D40[];
extern u64 TestEnv_3_00369D70[20];

static void DrawImage(void *framebuffer)
{
    XglPacket *packet;

    packet = xglPacketGetCurrent();
    TestEnv_0_00369CC0[4] = ((u64)sRender.buffer_select << 0x25) | ((u64)0x8000 << 0x24);
    sceVif1PkCnt(packet, 0);
    sceVif1PkAddDataN(packet, TestEnv_0_00369CC0, 0x18);
    sceVif1PkRef(packet, TransEnv_1_00369D20, 2, 0, 0, 0);
    sceVif1PkRef(packet, framebuffer, 0x7000, 0, 0x51007000, 0);
    sceVif1PkRef(packet, TransEnv_1_00369D20, 2, 0, 0, 0);
    sceVif1PkRef(packet, (u8 *)framebuffer + 0x70000, 0x7000, 0, 0x51007000, 0);
    sceVif1PkRef(packet, FlushEnv_2_00369D40, 3, 0, 0, 0);
}

static void DrawBack(int alpha)
{
    u64 nonnegative_alpha;
    u64 gs_frame_address_bits;

    nonnegative_alpha = alpha < 0 ? 0 : alpha;
    gs_frame_address_bits = 0xc800;
    TestEnv_3_00369D70[6] =
        (0x24120000 | (sRender.framebuffer_page << 5)) |
        (gs_frame_address_bits << 0x13);
    TestEnv_3_00369D70[8] = (nonnegative_alpha << 32) | 100;
    FlushCache(0);
    sceVif1PkRef(xglPacketGetCurrent(), TestEnv_3_00369D70, 10, 0, 0, 0);
}

extern int sceVif1PkCloseDirectHLCode(XglPacket *packet);
extern void sceVif1PkOpenDirectHLCode(XglPacket *packet, int mode);
extern void sceVif1PkAddDirectDataN(XglPacket *packet, const void *data, int count);
typedef struct {
    u8 unmodeled_00[0x10];
    u16 width;
    u16 page_a;
    u16 page_b;
} CopyFrameRenderView;

static int copyframe(void)
{
    XglPacket *packet;
    u64 *spr;
    u64 base;
    int w, pa, pb;

    packet = xglPacketGetCurrent();
    spr = (u64 *)0x70000000;
    w = ((CopyFrameRenderView *)&sRender)->width;
    pa = ((CopyFrameRenderView *)&sRender)->page_a;
    pb = ((CopyFrameRenderView *)&sRender)->page_b;
    base = 0x80000 | (w << 5);
    spr[0] = 0;
    spr[1] = 0x51000009;
    spr[2] = ((u64)0x10000000 << 32) | 0x8008;
    spr[3] = 0xE;
    spr[4] = base | ((u64)pa << 37) | ((u64)0x8000 << 36);
    spr[5] = 0x50;
    spr[6] = 0;
    spr[7] = 0x51;
    spr[8] = ((u64)0x1C0 << 32) | 0x200;
    spr[9] = 0x52;
    spr[10] = 2;
    spr[11] = 0x53;
    spr[12] = 0;
    spr[13] = 0x3F;
    spr[14] = base | ((u64)pb << 37) | ((u64)0x8000 << 36);
    spr[15] = 0x50;
    spr[16] = 2;
    spr[17] = 0x53;
    spr[18] = 0;
    spr[19] = 0x3F;
    sceVif1PkCnt(packet, 0);
    sceVif1PkOpenDirectHLCode(packet, 0);
    sceVif1PkAddDirectDataN(packet, (void *)0x70000000, 10);
    return sceVif1PkCloseDirectHLCode(packet);
}

static void redraw_frame(void *framebuffer) {
    xglSleep();
    DrawImage(framebuffer);
    xglSleep();
    DrawImage(framebuffer);
    xglSleep();
}

/* The ending screen: fade the ending image in, ask whether to save, and
 * either run the save menu or (after a second confirmation) fade out. */
static void GameEnd(void)
{
    JpegDecodeRequest jpeg;
    u32 framebuffer = IMAGE_FRAME_BUFFER;
    u32 jpeg_source = IMAGE_LOAD_BUFFER;
    int alpha;
    /* One local serves as the fade-in hold counter and then as the prompt
     * outcome (both live in $16 = s0 in the original; a separate outcome
     * local is allocated after the fade-out invariants instead). Receipt:
     * attempt-68a6449851d1 forms 04 and 05 (the same source: the wrapped
     * DRAW_FADE_FRAME and a separate state/choice local; 05 changed only
     * the header pins) keep the outcome in s4 and first differ
     * at 0x00253fa4 (`addiu s4,zero,2` vs `addiu s0,zero,2`); merging the
     * fade-in counter and the outcome into one local is what puts the
     * outcome back in s0. */
    int count;
    int buttons;

    GameLoopState.frame_status = 10;
    copyframe();
    xglCdReadFile(GameEndImagePath, (void *)jpeg_source, 0, 1);
    memset(&jpeg, 0, sizeof(jpeg));
    jpeg.source = jpeg_source;
    jpeg.destination = framebuffer;
    xglJpegDecode(&jpeg);
    xglRenderDrawFlipPk(xglPacketGetCurrent());
    xglSleep();

    /* Fade the image in, then hold it for 121 more frames. */
    alpha = 128;
    count = 0;
    for (;;) {
        if (alpha > 0) {
            alpha -= 2;
        } else {
            count += 1;
            if (count >= 121) {
                break;
            }
        }
        DrawImage((void *)framebuffer);
        DrawBack(alpha);
        xglSleep();
    }

#ifdef PORT_HOST
    {   /* the native save screen instead of the two questions; the clear data is worth keeping, so it opens by itself */
        extern int xsg_pm_on(void), xsg_pm_file(int mode);
        if (xsg_pm_on()) {
            xsg_pm_file(2);
            copyframe();
            xglSleep();
            return;
        }
    }
#endif
    for (;;) {
        DrawImage((void *)framebuffer);
        xglFontPrint(32, 32, -1, GameEndSaveQuestion);
        buttons = PadData.half_2a;
        if (buttons & PAD_DECIDE) {
            redraw_frame((void *)framebuffer);
            xglStudioMainCameraInit();
            MenuFileMain(0);
            count = END_CHOICE_SAVE;
            break;
        }
        if (buttons & PAD_CANCEL) {
            xglSoundEffectNormalDirect(5);
            do {
                xglSleep();
                DrawImage((void *)framebuffer);
                xglFontPrint(32, 32, -1, GameEndQuestion);
            } while (!(PadData.half_2a & (PAD_DECIDE | PAD_CANCEL)));
            if (PadData.half_2a & PAD_DECIDE) {
                xglSoundEffectNormalDirect(1);
                redraw_frame((void *)framebuffer);
                count = END_CHOICE_QUIT;
                break;
            }
            xglSoundEffectNormalDirect(5);
        }
        xglSleep();
    }

    if (count == END_CHOICE_QUIT) {
        /* Fade to black through the TestEnv.4 ALPHA_1 packet.  The original
         * re-checks the outcome every frame (bne s0,s3 after xglSleep). */
        alpha = 4;
        for (;;) {
            DRAW_FADE_FRAME(TestEnv4, alpha);
            if (count != END_CHOICE_QUIT) {
                break;
            }
            if (alpha < 255) {
                alpha += 4;
                if (alpha > 255) {
                    alpha = 255;
                }
            } else {
                break;
            }
        }
    }
    copyframe();
    xglSleep();
}

#ifdef PORT_HOST
#include "port/runtime/hud_shared.h"
#include "port/runtime/xsg_mouse.h"
#define PAD_REPEAT (*(u16 *)((u8 *)&PadData + 0x34))

static int sFightLost;          /* the screen stands in the field loop: the fight can be had again (pm_fight.c) */
static int sChosen;             /* what was chosen there, HUD_OVER_* */

/* The modern UI, over the picture: the fight again, load a save, or the title.  *sel: HUD_OVER_*.  Once per frame; 1:
 * chosen. */
static int GameOverAsk(int *sel, int have_save)
{
    extern void xsg_hud_over(int sel, int have_save, int again);
    extern int xsg_pm_file(int mode), xsg_pm_title_asked(void);
    extern void xsg_fight_change(void);
    extern void xglSoundEffectNormalID(int, int);
    const int first = sFightLost ? HUD_OVER_RETRY : HUD_OVER_LOAD;
    int step = PAD_REPEAT & 0x1000 ? -1 : PAD_REPEAT & 0x4000 ? 1 : 0;
    int ok = (PadData.half_2a & (PAD_DECIDE | 0x800)) != 0;
    int click, row;

    if (sFightLost && xsg_pm_title_asked()) {   /* F9, or "Quit to title" on the system screen */
        *sel = HUD_OVER_TITLE;
        return 1;
    }
    row = first + xsg_mouse_ui_pick(XSG_UI_TITLE, HUD_OVER_ROWS - first, *sel - first, &click);
    xsg_mouse_capture();
    if (click) {                /* a row does its work at the first click, as in the title menu (the rows show nothing before) */
        ok = 1;
        step = row - *sel;
    }
    if (step && *sel + step >= first && *sel + step < HUD_OVER_ROWS) {
        *sel += step;
        xglSoundEffectNormalID(3, 0);
    }
    xsg_hud_over(*sel, have_save, sFightLost);
    if (!ok) {
        return 0;
    }
    xglSoundEffectNormalID(*sel == HUD_OVER_LOAD && !have_save ? 5 : 1, 0);
    if (*sel == HUD_OVER_RETRY || *sel == HUD_OVER_TITLE) {
        return 1;
    }
    if (*sel == HUD_OVER_LOAD && !have_save) {
        return 0;
    }
    xglSoundStreamStop(0);      /* the save screen waits for the disc, which the music would keep busy */
    if (*sel == HUD_OVER_LOAD) {
        return xsg_pm_file(3);
    }
    xsg_fight_change();
    return 1;
}
#endif

/* The game-over screen: show the game-over image with its stream, then
 * fade picture and stream volume out together. */
void GameOver(void)
{
    JpegDecodeRequest jpeg;
    u32 framebuffer;
    int alpha;
    int frame_count;
#ifdef PORT_HOST
    extern int xsg_pm_on(void), xsg_pm_have_save(void);
    extern void xsg_hud_logo(int which);
    int have_save = 0, sel = HUD_OVER_TITLE;
#endif

    if (GameLoopState.scene_id == GAME_END_SCENE_ID) {
        GameEnd();
        return;
    }
#ifdef PORT_HOST
    if (xsg_pm_on()) {
        have_save = xsg_pm_have_save();
        sel = sFightLost ? HUD_OVER_RETRY : have_save ? HUD_OVER_LOAD : HUD_OVER_TITLE;
    }
#endif

    copyframe();
    framebuffer = IMAGE_FRAME_BUFFER;
    xglCdReadFile(GameOverImagePath, (void *)IMAGE_LOAD_BUFFER, 0, 1);
    memset(&jpeg, 0, sizeof(jpeg));
    jpeg.source = IMAGE_LOAD_BUFFER;
    jpeg.destination = framebuffer;
    xglJpegDecode(&jpeg);

    if (GameLoopState.scene_id != GAME_END_SCENE_ID) {
        xglSoundStreamOpenVagStereoParam(0, GameOverStreamPath, 3763, 127);
    }

    alpha = 128;
    xglRenderDrawFlipPk(xglPacketGetCurrent());
    frame_count = 0;
    xglSleep();

    /* Fade in, then hold the picture: a non-negative xglSoundStreamMain()
     * status restarts the 121-frame hold, and a decide/0x800 press ends it. */
    for (;;) {
        if (alpha > 0) {
            alpha -= 2;
        } else {
#ifdef PORT_HOST
            if (xsg_pm_on()) {
                if (GameOverAsk(&sel, have_save)) {
                    break;
                }
            } else {
#endif
            frame_count += 1;
            if (frame_count >= 121 || (PadData.half_2a & (PAD_DECIDE | 0x800))) {
                break;
            }
#ifdef PORT_HOST
            }
#endif
        }
#ifdef PORT_HOST
        if (alpha > 0 && xsg_pm_on())
            xsg_hud_logo(3);    /* the modern UI runs its ground on to a wide screen's sides; while the menu is up, that says so */
#endif
        DrawImage((void *)framebuffer);
        DrawBack(alpha);
        if (xglSoundStreamMain() >= 0) {
            frame_count = 0;
        }
        xglSleep();
    }
    xglSleep();

    /* Fade the picture to black through the TestEnv.5 ALPHA_1 packet while
     * the stream volume falls with it. */
    alpha = 4;
#ifdef PORT_HOST
    sChosen = sel;
    if (sFightLost && sel == HUD_OVER_EQUIP) {
        alpha = 255;            /* from the menu straight into the fight */
    }
#endif
    for (;;) {
#ifdef PORT_HOST
        if (xsg_pm_on())
            xsg_hud_logo(3);
#endif
        DrawImage((void *)framebuffer);
        TestEnv5[4] = GS_ALPHA(2, 0, 2, 1, alpha);
        FlushCache(0);
        sceVif1PkRef(xglPacketGetCurrent(), TestEnv5, 6, 0, 0, 0);
        SsdSetVagStreamVolume(-1, (255 - alpha) >> 1, 0);
        xglSoundStreamMain();
        xglSleep();
        if (alpha < 255) {
            alpha += 4;
#ifdef PORT_HOST
            if (sFightLost && sChosen == HUD_OVER_RETRY) {
                alpha += 12;    /* who wants it again does not wait two seconds for it */
            }
#endif
            if (alpha > 255) {
                alpha = 255;
            }
        } else {
            break;
        }
    }
    xglSoundStreamStop(0);
    copyframe();
    xglSleep();
    xglSleep();
}

#ifdef PORT_HOST
/* The same screen where the fight was lost (pm_fight.c); returns HUD_OVER_*. */
int GameOverFight(void)
{
    sFightLost = 1;
    GameOver();
    sFightLost = 0;
    return sChosen;
}
#endif

extern char name_6[];
extern const char D_004C0738[];
extern u32 GameResourceGetFreeAddr(void);
extern void GameResourceReset(int mode);

#ifdef PORT_HOST
extern unsigned short xsg_ach_chapter;   /* port/runtime/ach_map.c: a chapter's save screen is up */
#endif

void Intermission(int number)
{
    JpegDecodeRequest jpeg;
    u32 framebuffer;
    int alpha;
    int count;
    int buttons;

    if (GameLoopState.intermission_skip == 1) {
        return;
    }
#ifdef PORT_HOST
    {   /* nothing is saved in the Theater */
        extern int xsg_theater_on(void);
        if (xsg_theater_on()) {
            return;
        }
    }
#endif
    GameLoopState.frame_status = number + 1;
#ifdef PORT_HOST
    xsg_ach_chapter = 1;
#endif
    alpha = 128;
    copyframe();
    count = 0;
    framebuffer = GameResourceGetFreeAddr();
    name_6[15] = number % 10 + '0';
    name_6[14] = number / 10 % 10 + '0';
    xglCdReadFile(name_6, (void *)(framebuffer + 0x100000), 0, 1);
    memset(&jpeg, 0, sizeof(jpeg));
    jpeg.source = framebuffer + 0x100000;
    jpeg.destination = framebuffer;
    xglJpegDecode(&jpeg);
    xglRenderDrawFlipPk(xglPacketGetCurrent());
    xglSleep();

    for (;;) {
        if (alpha > 0) {
            alpha -= 2;
        } else {
            count += 1;
            if (count >= 6) {
                break;
            }
        }
        DrawImage((void *)framebuffer);
        DrawBack(alpha);
        xglSleep();
    }

#ifdef PORT_HOST
    {   /* the native save screen: closing it goes on with the story */
        extern int xsg_pm_on(void), xsg_pm_file(int mode);
        if (xsg_pm_on()) {
            xsg_pm_file(2);
            xsg_ach_chapter = 0;
            GameResourceReset(0);
            copyframe();
            xglSleep();
            return;
        }
    }
#endif
    for (;;) {
        DrawImage((void *)framebuffer);
        xglFontPrint(32, 32, -1, D_004C0738);
        buttons = PadData.half_2a;
        if (buttons & PAD_DECIDE) {
            redraw_frame((void *)framebuffer);
            xglStudioMainCameraInit();
            MenuFileMain(0);
            break;
        }
        if (buttons & PAD_CANCEL) {
            xglSoundEffectNormalDirect(5);
            redraw_frame((void *)framebuffer);
            break;
        }
        xglSleep();
    }
#ifdef PORT_HOST
    xsg_ach_chapter = 0;
#endif
    GameResourceReset(0);
    copyframe();
    xglSleep();
}
