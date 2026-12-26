/* Damaged saves through the Saves page's readers (pcmenu/pm_save.c): PS2 saves to import (memory card images, .psu,
   a bare save, .psv/.sps/.xps-like files that hold one) and the port's own .xsgsave files in the save folder, cut
   short or changed, also with the game's checksum made right again as someone editing a save would.  The save is
   made here, so no file of the game's is needed; the game's own functions it calls are stand-ins, except its JPEG
   decoder, which shows the PS2 saves' pictures and runs as it is (jpeg_env.c).  FZ_RAW=1 gives it the damaged pictures
   without pm_thumb.c's check first, to show why that check is there.
   fuzz_save SEED SECONDS FOLDER   (FOLDER: an empty one to write the saves into; it is emptied as it goes) */
#include "../../runtime/pcmenu/pm_save.c"
#include "hurt.h"

/* ---- the game's, as far as the readers need them ---- */
unsigned char SaveData[IMG + 0x1000], GameLoopState[0x30000], orgData[0x180 * 40], MapUnit[0x4000], enepc[0x4000];
long long moneyBox;
GameClock _CountTime;
void *jthreadResetFunc;
static char kName[] = "Name";
char *char_name_6[16] = {kName, kName, kName, kName, kName, kName, kName, kName, kName, kName, kName, kName, kName}, *char_name2_7[2] = {kName};
int xsg_in_game;
volatile unsigned xsg_frame, xsg_cfg_gen = 1;
static char g_dir_cfg[PM_SAVE_DIR];

/* the game's checksum (file.c) stands in as a sum of the bytes after it */
void FileCheckSumGet(void *source, long long *checksum)
{
    const unsigned char *p = source;
    unsigned long long s = 0;
    for (size_t i = SV_CHECKSUM + 8; i < IMG; i += 4)
        s = s * 31 + p[i];
    *checksum = (long long)s;
}
void GamePushSaveDataUser(void) {}
void GamePopSaveDataUser(void) {}
int MenuScenarioNoGet(void) { return 0; }
int MapGetNo(void) { return 0; }
void MapChange2(int map_id) { (void)map_id; }
void pm_scene_music_keep(PmSaveMusic *m) { memset(m, 0, sizeof *m); }
void pm_scene_music_later(const PmSaveMusic *m) { (void)m; }
void xsg_ach_progress_save(const char *s) { (void)s; }
void xsg_ach_progress_load(const char *s) { (void)s; }
void xsg_ach_progress_keep(void) {}
void xsg_ach_progress_back(void) {}
void xsg_ach_progress_begin(int t) { (void)t; }
char *MapGetName(int m) { static char n[] = "MC_VOK01"; return m >= 0 && m < 0x71E ? n : NULL; }
GameClock *PartyTimeUpDate(void) { return &_CountTime; }
void PartyTimePauseEnd(void) {}
int PartyAllPartyGet(int *out, int mode) { (void)out, (void)mode; return 0; }
/* party.c reads the party's ids from the state it is given: here as many as it holds, at most 6 */
int PartyAllPartyGet2(int *out, void *party_state)
{
    const unsigned char *p = party_state;
    int n = 0;
    for (int i = 0; i < 6; ++i)
        if (p[i])
            out[n++] = p[i];
    return n;
}
void xglClockRead(GameClock *c) { memset(c, 0, sizeof *c); }
unsigned int xglClockDayTime2UInt(GameClock *c) { (void)c; return 0; }
int xglCdSync(void) { return 0; }
int xglCdReadFile(const char *name, void *buffer, int mode, int flags) { (void)name, (void)buffer, (void)mode, (void)flags; return -1; }
void xglMcWriteMapName(char *icon_sys, int slot) { (void)icon_sys, (void)slot; }
void xglSoundEffectNormalID(int id, int v) { (void)id, (void)v; }
int WIN_checkActiveWindow(void) { return 1; }
int SCRIPT_sceneChangeTimeGet(void) { return 0; }
int SCRIPT_talkIgnoreGet(void) { return 0; }
int SCRIPT_getEventActiveFlag(void) { return 0; }
int SCRIPT_getCfTime(void) { return 0; }
int xsg_theater_on(void) { return 0; }
int xsg_pm_ask_title(void) { return 0; }
void tyaElevatorTask(void *peer, int field_offset) { (void)peer, (void)field_offset; }
const char *xsg_cfg(const char *key) { return !strcmp(key, "game.save_dir") || !strcmp(key, "game.memcard_dir") ? g_dir_cfg : NULL; }
long xsg_cfg_int(const char *key, long def) { (void)key; return def; }
int xsg_cfg_on(const char *key) { (void)key; return 0; }
void xsg_logf(const char *fmt, ...) { (void)fmt; }
/* the language reader (lang.c) runs as it is, with no mod and no language file: English */
FILE *xsg_mods_fopen(const char *rel, const char *mode) { (void)rel, (void)mode; return NULL; }
int xsg_mods_find(const char *rel, char *out, size_t size) { (void)rel, (void)out, (void)size; return 0; }
int xsg_mods_find_nth(const char *rel, int n, char *out, size_t size) { (void)rel, (void)n, (void)out, (void)size; return 0; }
void xsg_mods_each(unsigned kind, void (*fn)(void *ctx, const char *rel, const char *path), void *ctx) { (void)kind, (void)fn, (void)ctx; }
unsigned xsg_mods_gen(void) { return 0; }
const char *xsg_mods_cfg(const char *key) { (void)key; return ""; }
void xsg_crash_save(int kind, long long when, const char *name, const char *place) { (void)kind, (void)when, (void)name, (void)place; }
void xsg_mc_legacy(char *dir, size_t n) { (void)dir, (void)n; }
void pm_text(char *dst, int size, const char *game) { snprintf(dst, (size_t)size, "%s", game ? game : ""); }
void pm_place(char *s) { (void)s; }
int pm_deny(PmReply *r, const char *fmt, ...) { r->code = PM_DENIED; (void)fmt; return r->code; }
int pm_bad(PmReply *r, const char *what) { r->code = PM_BAD; (void)what; return r->code; }
int pm_newgame_round(void) { return 0; }
void pm_newgame_round_set(int r) { (void)r; }
void pm_resume_arm(unsigned scene, const float pos[4], int entry_valid, const float entry_pos[4], const float entry_rot[4]) { (void)scene, (void)pos, (void)entry_valid, (void)entry_pos, (void)entry_rot; }
void pm_visit_loaded(unsigned char *flags, unsigned scene, const float pos[4]) { (void)flags, (void)scene, (void)pos; }
void pm_visit_tick(unsigned scene) { (void)scene; }
int pm_visit_unsafe(unsigned scene) { (void)scene; return 0; }
void xsg_areamap_store(unsigned char *t, int n) { (void)t, (void)n; }
void xsg_areamap_restore(const unsigned char *t, int n, int point) { (void)t, (void)n, (void)point; }
void xsg_areamap_store_story(unsigned char *b, int n) { (void)b, (void)n; }
void xsg_areamap_restore_story(const unsigned char *b, int n) { (void)b, (void)n; }
void xsg_book_store(unsigned char *at, int n) { (void)at, (void)n; }
void xsg_book_restore(const unsigned char *at, int n) { (void)at, (void)n; }
void xsg_book_keep(void) {}
void xsg_book_back(void) {}
void xsg_cheats_loaded(int marked) { (void)marked; }
int xsg_cheats_used(void) { return 0; }
int xsg_mix_of(const unsigned char *b, int n, uint32_t *seed) { (void)b, (void)n, (void)seed; return 0; }
void xsg_mix_store(unsigned char *b, int n) { (void)b, (void)n; }
void xsg_mix_restore(const unsigned char *b, int n) { (void)b, (void)n; }

/* ---- the files ---- */
static unsigned char g_img[IMG];

static void sum_again(unsigned char *img)
{
    long long s;
    FileCheckSumGet(img, &s);
    memcpy(img + SV_CHECKSUM, &s, 8);
}

static void make_image(void)
{
    for (size_t i = 0; i < IMG; ++i)
        g_img[i] = (unsigned char)(i * 13 + i / 977);
    const long long version = 3;
    memcpy(g_img + SV_VERSION, &version, 8);
    const GameClock k = {0, 30, 20, 10, 24, 12, 2026};
    memcpy(g_img + SV_CLOCK, &k, sizeof k);
    memset(g_img + SV_PARTY, 0, 16);
    g_img[SV_PARTY] = 1, g_img[SV_PARTY + 1] = 5, g_img[SV_PARTY + 2] = 9;
    const short map = 40;
    memcpy(g_img + SV_MAP, &map, 2);
    static unsigned char rgb[40 * 30 * 3];
    for (size_t i = 0; i < sizeof rgb; ++i)
        rgb[i] = (unsigned char)(i % 3 ? i / 7 : rand());
    image_thumb_set(g_img + SV_THUMB, rgb, 40, 30);
    sum_again(g_img);
}

/* an image, sometimes damaged (and its checksum sometimes made right again) */
static void image_of(unsigned char *img)
{
    memcpy(img, g_img, IMG);
    if (rand() % 2) {
        static const size_t hot[] = {SV_VERSION, SV_CLOCK, SV_PLAY, SV_PARTY, SV_MAP, SV_SCENE, SV_MONEY, SV_THUMB + 150, SV_ORG, SV_THUMB + 0x270};
        for (int k = 1 + rand() % 6; k--;) {
            const size_t at = rand() % 3 ? hot[rand() % 10] + rand() % 16 : fz_r32() % IMG;
            img[at] = (unsigned char)fz_r32();
        }
        if (rand() % 3)
            sum_again(img);
    }
}

static size_t psu_of(unsigned char *out, const unsigned char *img, int number)
{
    char name[32];
    snprintf(name, sizeof name, PS2_NAME "%02d", number);
    const unsigned char *clock = img + SV_CLOCK;
    size_t n = 0;
    n += psu_entry(out + n, 0x8427, 4, clock, name);
    n += psu_entry(out + n, 0x8427, 0, clock, ".");
    n += psu_entry(out + n, 0x8427, 0, clock, "..");
    n += psu_file(out + n, clock, name, img, IMG);
    n += psu_file(out + n, clock, "icon.sys", img, PSU_SYS);
    return n;
}

static size_t card_of(unsigned char *out, const unsigned char *img, int number)
{
    Ps2CardDir dir;
    Ps2CardFile f[2];
    memset(&dir, 0, sizeof dir);
    snprintf(dir.name, sizeof dir.name, PS2_NAME "%02d", number);
    f[0].name = dir.name, f[0].data = img, f[0].size = IMG;
    f[1].name = "icon.sys", f[1].data = img, f[1].size = PSU_SYS;
    dir.files = f, dir.nfiles = 2;
    memcpy(dir.clock, img + SV_CLOCK, 8);
    ps2_card_build(out, &dir, 1, dir.clock);
    return PS2_CARD_BYTES;
}

static void put(const char *path, const unsigned char *d, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f || fwrite(d, 1, n, f) != n)
        exit(2);
    fclose(f);
}

static void empty_dir(const char *dir)
{
    FsEntry *v;
    char p[PATH_MAX_];
    const int n = fs_list(dir, &v);
    for (int i = 0; i < n; ++i) {
        path_join(p, dir, v[i].name);
        if (!v[i].is_dir)
            remove(p);
    }
    free(v);
}

int main(int c, char **v)
{
    if (c < 4)
        return 2;
    srand((unsigned)atoi(v[1]));
    const time_t end = time(NULL) + atoi(v[2]);
    char in[PATH_MAX_];
    snprintf(g_dir_cfg, sizeof g_dir_cfg, "%s/saves", v[3]);
    snprintf(in, sizeof in, "%s/in", v[3]);
    fs_mkdirs(g_dir_cfg);
    make_image();
    if (!pm_save_thumb_ok(g_img + SV_THUMB, SV_THUMB_SIZE)) {
        fprintf(stderr, "a picture the game would write is refused\n");
        return 1;
    }
    const int raw = getenv("FZ_RAW") && *getenv("FZ_RAW") == '1';
    unsigned long shown = 0, pictures = 0;
    unsigned char *buf = malloc(PS2_CARD_BYTES + 4096), *img = malloc(IMG);
    unsigned long runs[5] = {0}, took = 0;
    static const char *const kinds[5] = {"bare", "psu", "card", "found", "xsgsave"};
    for (unsigned long round = 0; time(NULL) < end; ++round) {
        const int kind = rand() % 5, number = rand() % 4 ? 3 : (int)(fz_r32() % 120);
        size_t n = 0, hot = 512;
        image_of(img);
        ++runs[kind];
        switch (kind) {
        case 0: memcpy(buf, img, IMG), n = IMG; break;
        case 1: n = psu_of(buf, img, number), hot = 4 * MC_ENTRY; break;
        case 2: n = card_of(buf, img, number), hot = 64 * 1056; break;
        case 3: {   /* another tool's header with the folder's name, then the save */
            memset(buf, 0x5A, 0x80);
            snprintf((char *)buf + 0x40, 40, PS2_NAME "%02d", number);
            memcpy(buf + 0x80, img, IMG);
            n = 0x80 + IMG + rand() % 64, hot = 0x100;
            break;
        }
        default: {  /* the port's own, written as the game writes it, into the save folder */
            PmSaveFile h;
            memset(&h, 0, sizeof h);
            h.kind = PM_SAVE_MANUAL;
            header_of(&h, img);
            unsigned char thumb[8 * 6 * 3];
            memset(thumb, 7, sizeof thumb);
            h.thumb_w = 8, h.thumb_h = 6;
            char file[PM_SAVE_FILE];
            snprintf(file, sizeof file, "fz%lu" PM_SAVE_EXT, round % 7);
            if (put_file(file, &h, img, thumb, rand() % 2 ? KEEP_BAK : KEEP_NONE) != 0)
                break;
            char p[PATH_MAX_];
            path_join(p, g_save_dir, file);
            size_t got;
            unsigned char *b = fs_read(p, &got, FILE_LIMIT);
            if (b) {
                memcpy(buf, b, got);
                free(b);
                n = fz_hurt(buf, got, got, sizeof(PmSaveFile) + 64);
                put(p, buf, n);
            }
            n = 0;
            break;
        }
        }
        if (n) {
            if (kind != 0 || rand() % 2)
                n = fz_hurt(buf, n, n, hot);
            put(in, buf, n);
            Import im = {0, 0, 0, 0, rand() % 2, 0};
            if (import_file(&im, in, kinds[kind], 1) == 0)
                took += im.imported;
        }
        for (int k = 0; k < 16; ++k) {   /* the picture alone, damaged, as an import would show it */
            unsigned char *jpeg = img + SV_THUMB;
            memcpy(jpeg, g_img + SV_THUMB, SV_THUMB_SIZE);
            fz_hurt(jpeg, SV_THUMB_SIZE, SV_THUMB_SIZE, 0x400);
            ++pictures;
            if (raw) {
                static unsigned char rgba[PS2_THUMB_W * PS2_THUMB_H * 4];
                struct { uint32_t source, destination; unsigned char zero[24]; } req = {(uint32_t)(uintptr_t)jpeg, (uint32_t)(uintptr_t)rgba, {0}};
                xglJpegDecode(&req);
                ++shown;
            } else {
                unsigned char *rgb = image_thumb_get(jpeg);
                shown += rgb != NULL;
                free(rgb);
            }
        }
        scan();
        for (int i = 0; i < g_n; ++i) {   /* what the page asks of each */
            PmSaveFile h;
            free(pm_save_image(g_slots[i].e.id, &h));
        }
        if (round % 64 == 63) {
            empty_dir(g_dir_cfg);
            scan();
        }
    }
    empty_dir(g_dir_cfg);
    remove(in);
    printf("saves: seed %s, %lu bare, %lu .psu, %lu cards, %lu found, %lu .xsgsave damaged; %lu imported; %lu of %lu damaged "
           "pictures shown: no fault\n", v[1], runs[0], runs[1], runs[2], runs[3], runs[4], took, shown, pictures);
    free(buf);
    free(img);
    return 0;
}
