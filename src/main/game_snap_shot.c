#include "common.h"

/* Points at the slot digit inside the snapshot file name (snapname + 0x1F). */
static char *snapnameno;

int GameSnapShotNumber(int number) {
    if (number >= 0) {
        *snapnameno = number + '0';
    }
    return *snapnameno - '0';
}

void GameSnapShotCheck(void) {
}

#include "main/xgl_cd.h"
enum {
    SNAPSHOT_OPEN_FLAGS = 0x602,
    SNAPSHOT_CACHE_LINE_SIZE = 64,
    SNAPSHOT_WIDTH = 512,
    SNAPSHOT_HEIGHT = 448,
    SNAPSHOT_METADATA_SIZE = 160,
    SNAPSHOT_CHANNEL_LUMA = 0,
    SNAPSHOT_CHANNEL_CB = 1,
    SNAPSHOT_CHANNEL_CR = 2,
};
typedef struct {
    unsigned char quality;
    unsigned char unmodeled_01[3];
} GameSnapShotQualityChannel;
typedef struct {
    GameSnapShotQualityChannel channel[3];
    unsigned char unmodeled_0c[4];
} GameSnapShotQuality;
typedef struct {
    unsigned char luma_quality;
    unsigned char cb_quality;
    unsigned char cr_quality;
    unsigned char unmodeled_03[5];
} GameSnapShotQualitySettings;
typedef struct {
    unsigned int unmodeled_00;
    unsigned int output_buffer;
    unsigned int output_size;
    short source_x;
    short source_y;
    short destination_x;
    short destination_y;
    short width;
    short height;
    GameSnapShotQualitySettings quality;
} GameSnapShotJpegParams;
typedef struct {
    unsigned char unmodeled_00[0x10];
    unsigned long long display_origin;
} GameSnapShotDrawEnv;
typedef struct {
    XglClock clock_reading;
    XglClock game_time;
    int game_state_value;
    unsigned char unmodeled_14[SNAPSHOT_METADATA_SIZE - 20];
} GameSnapShotMetadata;
typedef struct {
    unsigned char unmodeled_00[0x50];
    short game_state_value;
} GameSnapShotGameState;

static char snapname[40] = "host0:/home/xeno/work/snap/game0000.jpg";
static GameSnapShotQuality quality_table[5] = {
    { { { 100, { 0 } }, { 100, { 0 } }, { 0, { 0 } } }, { 0 } },
    { { { 90, { 0 } }, { 90, { 0 } }, { 0, { 0 } } }, { 0 } },
    { { { 75, { 0 } }, { 75, { 0 } }, { 0, { 0 } } }, { 0 } },
    { { { 50, { 0 } }, { 50, { 0 } }, { 0, { 0 } } }, { 0 } },
    { { { 30, { 0 } }, { 30, { 0 } }, { 0, { 0 } } }, { 0 } }
};
static char *snapnameno = snapname + 31;
static char *snapnamext = snapname + 36;
char GameMovieTransparent = 0;
char GameMovieAlpha = 0;
short GameMovieFrame = 0;
const char D_004C01C8[] = "*** SnapShot:%s,%08x ***\n";
const char D_004C01E8[] = "%d,%d,%d\n";

extern GameSnapShotDrawEnv DrawEnv;
extern GameSnapShotGameState GameLoopState;
extern int sceOpen(const char *path, int flags, ...);
extern int sceClose(int descriptor);
extern int sceWrite(int descriptor, const void *buffer, unsigned int size);
extern void xglClockUInt2DayTime(XglClock *clock, unsigned int seconds);
extern void xglJpegEncode(GameSnapShotJpegParams *params);
extern void *memset(void *destination, int value, unsigned int size);
extern int printf(const char *format, ...);

void GameSnapShotExecute(int quality, int flags) {
    GameSnapShotJpegParams params;
    unsigned int buffer_address;
    unsigned long long display_origin;
    unsigned int source_x;

    memset(&params, 0, sizeof(params));
    buffer_address = ((unsigned int) WorkEnd + SNAPSHOT_CACHE_LINE_SIZE - 1) &
                     ~(SNAPSHOT_CACHE_LINE_SIZE - 1);
    params.output_buffer = buffer_address;
    printf(D_004C01C8, snapname, buffer_address);

    display_origin = DrawEnv.display_origin;
    source_x = display_origin & 0x1ff;
    params.source_x = source_x << 5;
    params.source_y = (short) ((display_origin >> 16) & 0x3f);
    params.width = SNAPSHOT_WIDTH;
    params.height = SNAPSHOT_HEIGHT;
    params.destination_x = 0;
    params.destination_y = 0;

    if (quality < 0) {
        params.quality.luma_quality = quality_table[~quality].channel[SNAPSHOT_CHANNEL_LUMA].quality;
        params.quality.cb_quality = quality_table[~quality].channel[SNAPSHOT_CHANNEL_CB].quality;
        params.quality.cr_quality = quality_table[~quality].channel[SNAPSHOT_CHANNEL_CR].quality;
    } else {
        params.quality.luma_quality = quality;
        params.quality.cb_quality = quality;
        params.quality.cr_quality = 0;
    }

    printf(D_004C01E8, params.quality.luma_quality,
           params.quality.cb_quality, params.quality.cr_quality);
    xglJpegEncode(&params);

    {
        int image_descriptor = sceOpen(snapname, SNAPSHOT_OPEN_FLAGS);
        sceWrite(image_descriptor, (const void *) params.output_buffer, params.output_size);
        sceClose(image_descriptor);
    }

    if (flags & 1) {
        GameSnapShotMetadata metadata;
        int metadata_descriptor;

        snapnamext[0] = 'b';
        snapnamext[1] = 'i';
        snapnamext[2] = 'n';
        memset(&metadata, 0, SNAPSHOT_METADATA_SIZE);
        xglClockRead(&metadata.clock_reading);
        xglClockUInt2DayTime(&metadata.game_time, 0);
        metadata.game_state_value = GameLoopState.game_state_value;

        metadata_descriptor = sceOpen(snapname, SNAPSHOT_OPEN_FLAGS);
        sceWrite(metadata_descriptor, &metadata, SNAPSHOT_METADATA_SIZE);
        sceClose(metadata_descriptor);

        snapnamext[0] = 'j';
        snapnamext[1] = 'p';
        snapnamext[2] = 'g';
    }

    if (snapnameno[3] == '9') {
        if (snapnameno[2] == snapnameno[3]) {
            snapnameno[1]++;
            snapnameno[2] = '0';
        } else {
            snapnameno[2]++;
        }
        snapnameno[3] = '0';
    } else {
        snapnameno[3]++;
    }
}

typedef struct {
    unsigned char unmodeled_00[0x22];
    unsigned short framebuffer_page;
} GameSnapShotRenderState;
extern GameSnapShotRenderState sRender;
extern unsigned long long TestPrim_0_00366EA0[];
extern void SyncDCache(void *start, void *end);
extern int sceGsSyncPath(int mode, int timeout);
extern void xglDmaDirectNormal(unsigned int channel, unsigned int address, unsigned int count);

extern int xsg_gpu_thumb(void *rgb, int w, int h);
extern const unsigned char *xglJpegPixels;

/* The scene on screen, as the PS2's blit gives it: the whole 4:3 picture squeezed into 128 x 112 (its frame of
   512 x 448, a quarter each way).  0: no picture from the PC's renderer. */
static int GameSnapShotScene(unsigned char *out) {
    enum { SW = 256, SH = 192, DW = 128, DH = 112 };
    static unsigned char scene[SW * SH * 3];
    int x, y, sx, sy, c;

    if (!xsg_gpu_thumb(scene, SW, SH)) {
        return 0;
    }
    for (y = 0; y < DH; y++) {
        const int y0 = y * SH / DH, y1 = (y + 1) * SH / DH;
        for (x = 0; x < DW; x++) {
            const int x0 = x * SW / DW, x1 = (x + 1) * SW / DW;
            for (c = 0; c < 3; c++) {
                int sum = 0;
                for (sy = y0; sy < y1; sy++)
                    for (sx = x0; sx < x1; sx++)
                        sum += scene[(sy * SW + sx) * 3 + c];
                out[(y * DW + x) * 3 + c] = sum / ((y1 - y0) * (x1 - x0));
            }
        }
    }
    return 1;
}

unsigned int GameSnapShotSaveThumbnail(int quality, unsigned int buffer) {
    static unsigned char scene[128 * 112 * 3], jpeg[0x8000];
    GameSnapShotJpegParams params;

    /* the PC engine draws the scene outside the GS's memory, where the blit below finds only black */
    if (GameSnapShotScene(scene)) {
        xglJpegPixels = scene;
    } else {
        TestPrim_0_00366EA0[8] = 0x801C0;
        TestPrim_0_00366EA0[10] = 0x24020000 | (sRender.framebuffer_page << 5) |
                                  ((unsigned long long)0xc800 << 0x13);
        SyncDCache(TestPrim_0_00366EA0, TestPrim_0_00366EA0 + 24);
        sceGsSyncPath(0, 0);
        xglDmaDirectNormal(2, (unsigned int) TestPrim_0_00366EA0, 12);
        sceGsSyncPath(0, 0);
    }
    memset(&params, 0, 0x20);
    params.output_buffer = (unsigned int) jpeg;
    params.source_x = 0x3800;
    params.source_y = 8;
    params.width = 0x80;
    params.height = 0x70;
    params.destination_x = 0;
    params.destination_y = 0;
    for (;;) {
        if (quality < 0) {
            params.quality.luma_quality = quality_table[~quality].channel[SNAPSHOT_CHANNEL_LUMA].quality;
            params.quality.cb_quality = quality_table[~quality].channel[SNAPSHOT_CHANNEL_CB].quality;
            params.quality.cr_quality = quality_table[~quality].channel[SNAPSHOT_CHANNEL_CR].quality;
        } else {
            params.quality.luma_quality = quality;
            params.quality.cb_quality = quality;
            params.quality.cr_quality = 0;
        }
        xglJpegEncode(&params);
        /* a save keeps 4 KB for it (file.c quits beyond): a picture sharper than the PS2's blit is made coarser until it fits */
        if (params.output_size <= 0x1000 || quality <= 5) {
            break;
        }
        quality -= 5;
    }
    xglJpegPixels = 0;
    memcpy((void *) buffer, jpeg, params.output_size);
    return params.output_size;
}

int GameSnapShotSave(int quality, unsigned char *buffer) {
    GameSnapShotJpegParams params;
    GameSnapShotMetadata metadata;
    unsigned char *header;
    unsigned int size;
    unsigned long long display_origin;
    unsigned int source_x;

    header = buffer;
    buffer[0] = 0xFF;
    buffer[1] = 0xD8;
    buffer[2] = 0xFF;
    buffer[3] = 0xEE;
    buffer += 6;
    memset(&metadata, 0, SNAPSHOT_METADATA_SIZE);
    xglClockRead(&metadata.clock_reading);
    xglClockUInt2DayTime(&metadata.game_time, 0);
    metadata.game_state_value = GameLoopState.game_state_value;
    *(GameSnapShotMetadata *)buffer = metadata;
    buffer += SNAPSHOT_METADATA_SIZE;
    size = GameSnapShotSaveThumbnail(50, (unsigned int)buffer);
    header[5] = size + 0xA4;
    header[4] = (int)(size + 0xA4) >> 8;
    buffer += size;
    size += 0xA6;
    memset(&params, 0, 0x20);
    params.output_buffer = (unsigned int)buffer;
    display_origin = DrawEnv.display_origin;
    source_x = display_origin & 0x1ff;
    params.source_x = source_x << 5;
    params.source_y = (short) ((display_origin >> 16) & 0x3f);
    params.width = SNAPSHOT_WIDTH;
    params.height = SNAPSHOT_HEIGHT;
    params.destination_x = 0;
    params.destination_y = 0;
    if (quality < 0) {
        params.quality.luma_quality = quality_table[~quality].channel[SNAPSHOT_CHANNEL_LUMA].quality;
        params.quality.cb_quality = quality_table[~quality].channel[SNAPSHOT_CHANNEL_CB].quality;
        params.quality.cr_quality = quality_table[~quality].channel[SNAPSHOT_CHANNEL_CR].quality;
    } else {
        params.quality.luma_quality = quality;
        params.quality.cb_quality = quality;
        params.quality.cr_quality = 0;
    }
    printf(D_004C01C8, snapname, params.output_buffer);
    printf(D_004C01E8, params.quality.luma_quality,
           params.quality.cb_quality, params.quality.cr_quality);
    xglJpegEncode(&params);
    return size + params.output_size;
}

int GameSnapShotSaveFile(int number, void *buffer, unsigned int size) {
    int descriptor;

    if (number >= 0) {
        snapnameno[3] = number % 10 + '0';
        number /= 10;
        snapnameno[2] = number % 10 + '0';
        number /= 10;
        snapnameno[1] = number % 10 + '0';
        number /= 10;
        snapnameno[0] = number % 10 + '0';
    }
    descriptor = sceOpen(snapname, SNAPSHOT_OPEN_FLAGS);
    sceWrite(descriptor, buffer, size);
    sceClose(descriptor);
    number = (snapnameno[3] - '0') * 1000 + (snapnameno[2] - '0') * 100 +
             (snapnameno[1] - '0') * 10 + (snapnameno[0] - '0');
    if (snapnameno[3] == '9') {
        if (snapnameno[2] == snapnameno[3]) {
            snapnameno[1]++;
            snapnameno[2] = '0';
        } else {
            snapnameno[2]++;
        }
        snapnameno[3] = '0';
        return number;
    }
    snapnameno[3]++;
    return number;
}
