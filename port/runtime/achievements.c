/*
 * RetroAchievements in the game process (port/docs/ACHIEVEMENTS.md): rcheevos' rc_client, in casual mode only.
 *
 * The client reads the game's memory where it is (ach_map.c) and runs once a vblank, fast-forward included.  It
 * never touches the network itself: every request goes through the shared block (ach_shared.h) to xsg-gpu, which
 * sends it and puts the answer back.  The set's conditions and the game's number come from the server; none are in
 * the port.  Where no real game runs (the title, the Theater, a test room) the client only idles, or the story
 * flags those set would unlock the story.
 *
 * Login: the password goes into one request and is wiped from the shared block and from here once it is sent; only
 * the name and the token are kept, in achievements.token beside settings.ini (Linux: readable by the user only;
 * Windows: encrypted for the Windows user with DPAPI, one file for both games there: the 64-bit one has xsg-gpu do it,
 * see token_write).
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "ach_progress.h"
#include "ach_shared.h"
#include "ach_proof.h"
#include "ach_unsent.h"
#include "crash.h"
#include "gpu_ipc.h"
#include "md5.h"
#include "rc_api_runtime.h"
#include "rc_client.h"
#include "rc_consoles.h"
#include "xsg_rt.h"
#include "xsg_settings.h"
#include "xsg_lang.h"

/* Windows: also the 64-bit game there, which runs this file built for Linux (X32.md, On Windows); its host sets
   XSG_WIN_DATA, as mods.c finds it.  Its settings path has backslashes, and the server is told Windows. */
static int on_windows(void)
{
#ifdef _WIN32
    return 1;
#else
    return getenv("XSG_WIN_DATA") != NULL;
#endif
}

extern void *xsg_gpu_shm_base(void);                        /* gpu_client.cpp */
extern int xsg_disc_read_file(const char *name, void **buf, uint32_t *size);   /* disc.c */
extern int xsg_in_game;                                     /* pcmenu/pm_system.c */
extern int xsg_theater_on(void);                            /* pcmenu/pm_theater.c */
extern int xsg_cheats_used(void);                           /* cheats.c */
extern int xsg_mix_on(uint32_t *seed);                      /* xsg_mix.c */
extern int pm_newgame_round(void);                          /* pcmenu/pm_newgame.c */
extern uint32_t xsg_ach_read(uint32_t address, uint8_t *buffer, uint32_t n);   /* ach_map.c */
extern void xsg_ach_map_begin(const char *path, const char *game, const char *hash);
extern void xsg_ach_map_end(void);

static rc_client_t *client;
static AchShared *sh;
static int on;                  /* achievements.enabled, as last seen */
static unsigned cfg_seen = ~0u;
static int status, idle = ACH_IDLE_TITLE, was_idle = ACH_IDLE_TITLE;
static char message[256], hash[36];
static unsigned cmd_seen;
static int dirty, rows_dirty;
static unsigned serial;
/* The connection: the last answer was none (the server away, a timeout, a 5xx); the player has been told once, since
 * achievements were switched on; a login or a set that failed for it is asked for again at retry_at (seconds) */
static int net_bad, net_told;
static time_t retry_at, retry_wait;
/* unlocks of an earlier run that are on their way to the server now, before the set is asked for (send_before) */
static int before_left, before_sent, before_tossed;

/* the requests in flight: one per slot, and those waiting for a free one */
struct req {
    char *url, *post, *type;
    rc_client_server_callback_t cb;
    void *data;
    struct req *next;
};
static struct req *inflight[ACH_SLOTS], *waiting;

/* the progress to put back at the next start of play: from a save (or none in it), or from before a fight */
static uint8_t *pending;
static size_t pending_n;
static int pending_set;
static uint8_t *kept;
static size_t kept_n;

/* ---- files ------------------------------------------------------------------------------------------------------ */

static void beside_settings(char *out, size_t n, const char *name)
{
    const char *cfg = xsg_cfg_path();
    const char *slash = cfg ? strrchr(cfg, '/') : NULL;
    const char *bs = cfg && on_windows() ? strrchr(cfg, '\\') : NULL;
    if (bs && (!slash || bs > slash))
        slash = bs;
    if (slash)
        snprintf(out, n, "%.*s/%s", (int)(slash - cfg), cfg, name);
    else
        snprintf(out, n, "%s", name);
}

static void wipe(void *p, size_t n)
{
    volatile unsigned char *b = p;
    while (n--)
        *b++ = 0;
}

/* The token, "name\ntoken\n".  Windows: encrypted for the Windows user with DPAPI, in a raw blob, the same file for
 * both games there.  The 32-bit one calls DPAPI itself; the 64-bit one runs this file built for Linux, without it, and
 * has xsg-gpu (native) encrypt and open it over the slots (local_call; pcui/ach_net.cpp), so it is written there when
 * the answer comes (token_sealed) and the login starts then (token_opened).  A file in plain text, as the 64-bit game
 * kept it before, is taken once and written again encrypted. */
static unsigned token_gen;     /* one more at each logout or password login: an answer for an older one is dropped */

static void send_req(struct req *q);
static char *dup_n(const char *s, size_t n);

/* "name\ntoken\n" out of n bytes (not NUL-ended), as the file or xsg-gpu has it */
static int token_parse(const char *b, size_t n, char *user, size_t un, char *token, size_t tn)
{
    char text[512];
    n = n < sizeof text - 1 ? n : sizeof text - 1;
    memcpy(text, b, n);
    text[n] = 0;
    char *nl = strchr(text, '\n'), *end = nl ? strchr(nl + 1, '\n') : NULL;
    const int ok = nl && end && nl != text && end != nl + 1;
    if (ok) {
        *nl = *end = 0;
        snprintf(user, un, "%s", text);
        snprintf(token, tn, "%s", nl + 1);
    }
    wipe(text, sizeof text);
    return ok;
}

#ifndef _WIN32
static char token_user[128];   /* whose token xsg-gpu is encrypting, for the log line */

/* A request that xsg-gpu answers itself, never sent on (its address is not one of the server's) */
static void local_call(const char *url, char *post, rc_client_server_callback_t cb)
{
    struct req *q = calloc(1, sizeof *q);
    if (!q || !post) {
        if (post)
            wipe(post, strlen(post));
        free(post);
        free(q);
        rc_api_server_response_t r = {0};
        r.http_status_code = RC_API_SERVER_RESPONSE_CLIENT_ERROR;
        cb(&r, (void *)(uintptr_t)token_gen);
        return;
    }
    q->url = dup_n(url, strlen(url));
    q->post = post;
    q->cb = cb;
    q->data = (void *)(uintptr_t)token_gen;
    send_req(q);
}

static void RC_CCONV token_sealed(const rc_api_server_response_t *r, void *gen)
{
    char path[1024];
    int ok = 0;
    if ((uintptr_t)gen != token_gen)
        return;   /* logged out meanwhile: the file is gone and stays so */
    beside_settings(path, sizeof path, "achievements.token");
    if (r->http_status_code == 200 && r->body_length) {
        FILE *f = fopen(path, "wb");
        ok = f && fwrite(r->body, 1, r->body_length, f) == r->body_length;
        if (f && fclose(f))
            ok = 0;
    }
    xsg_logf("[ach] %s the token for %s in %s (encrypted by xsg-gpu)\n", ok ? "kept" : "could not keep", token_user, path);
}

static void RC_CCONV logged_in(int result, const char *error, rc_client_t *c, void *ud);
static void unsent_open(const char *user, const char *token);

static void RC_CCONV token_opened(const rc_api_server_response_t *r, void *gen)
{
    char user[128], token[256];
    if ((uintptr_t)gen != token_gen || status != ACH_ST_LOGGING_IN)
        return;   /* a password login or a logout came first */
    if (r->http_status_code == 200 && token_parse(r->body, r->body_length, user, sizeof user, token, sizeof token)) {
        unsent_open(user, token);
        xsg_crash_account(user);
        rc_client_begin_login_with_token(client, user, token, logged_in, NULL);
        wipe(token, sizeof token);
    } else {
        status = ACH_ST_LOGIN;
        xsg_logf("[ach] the token kept on this PC could not be opened (another Windows user's?): logging in is asked for\n");
    }
    rows_dirty = dirty = 1;
}
#endif

static int token_write(const char *user, const char *token)
{
    char path[1024], text[512];
    const int n = snprintf(text, sizeof text, "%s\n%s\n", user, token);
    int ok = 0;

    beside_settings(path, sizeof path, "achievements.token");
#ifdef _WIN32
    DATA_BLOB in = {(DWORD)n, (BYTE *)text}, out = {0, NULL};
    if (CryptProtectData(&in, L"Xenosaga PC RetroAchievements", NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        FILE *f = fopen(path, "wb");
        ok = f && fwrite(out.pbData, 1, out.cbData, f) == out.cbData;
        if (f)
            fclose(f);
        LocalFree(out.pbData);
    }
#else
    if (on_windows()) {
        snprintf(token_user, sizeof token_user, "%s", user);
        local_call("xsg:protect", dup_n(text, (size_t)n), token_sealed);
        wipe(text, sizeof text);
        return 1;
    }
    const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) {
        ok = fchmod(fd, 0600) == 0 && write(fd, text, (size_t)n) == n;
        close(fd);
    }
#endif
    wipe(text, sizeof text);
    xsg_logf("[ach] %s the token for %s in %s\n", ok ? "kept" : "could not keep", user, path);
    return ok;
}

/* 1: the name and token are here; 2 (the 64-bit game on Windows): xsg-gpu opens them, token_opened logs in */
static int token_read(char *user, size_t un, char *token, size_t tn)
{
    char path[1024];
    unsigned char blob[2048];
    int ok = 0;

    beside_settings(path, sizeof path, "achievements.token");
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    const size_t got = fread(blob, 1, sizeof blob, f);
    fclose(f);
    if (!got)
        return 0;
    /* a DPAPI blob starts with its version, 1 as four bytes: text has no NUL */
    const int plain = !memchr(blob, 0, got);
#ifdef _WIN32
    DATA_BLOB in = {(DWORD)got, blob}, out = {0, NULL};
    if (plain) {
        ok = token_parse((const char *)blob, got, user, un, token, tn);
    } else if (CryptUnprotectData(&in, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        ok = token_parse((const char *)out.pbData, out.cbData, user, un, token, tn);
        wipe(out.pbData, out.cbData);
        LocalFree(out.pbData);
    }
#else
    if (plain) {
        ok = token_parse((const char *)blob, got, user, un, token, tn);
    } else if (on_windows()) {
        static const char digit[] = "0123456789abcdef";
        char *hex = malloc(got * 2 + 1);
        for (size_t i = 0; hex && i < got; i++) {
            hex[2 * i] = digit[blob[i] >> 4];
            hex[2 * i + 1] = digit[blob[i] & 15];
        }
        if (hex)
            hex[got * 2] = 0;
        local_call("xsg:unprotect", hex, token_opened);
        ok = 2;
    }
#endif
    wipe(blob, sizeof blob);
    if (ok == 1 && plain && on_windows()) {
        xsg_logf("[ach] the token in %s was in plain text: written again encrypted\n", path);
        token_write(user, token);
    }
    return ok;
}

static void token_forget(void)
{
    char path[1024];
    token_gen++;
    beside_settings(path, sizeof path, "achievements.token");
    remove(path);
}

/* ---- the disc's hash, as rcheevos' rc_hash_ps2 makes it: the boot program's name, then its contents ------------- */

static int disc_hash(char out[33])
{
    void *cnf = NULL, *exe = NULL;
    uint32_t cn = 0, en = 0;
    char name[64] = "", path[80];

    if (xsg_disc_read_file("\\SYSTEM.CNF;1", &cnf, &cn) != 0)
        return 0;
    const char *p = cnf, *e = p + (cn < 2047 ? cn : 2047);
    for (; p < e; p++) {
        if ((p == cnf || p[-1] == '\n') && !strncmp(p, "BOOT2", 5)) {
            p += 5;
            while (p < e && (*p == ' ' || *p == '\t'))
                p++;
            if (p >= e || *p != '=')
                continue;
            p++;
            while (p < e && (*p == ' ' || *p == '\t'))
                p++;
            if (e - p >= 7 && !strncmp(p, "cdrom0:", 7))
                p += 7;
            while (p < e && *p == '\\')
                p++;
            size_t k = 0;
            while (p + k < e && p[k] != ';' && p[k] != ' ' && p[k] != '\r' && p[k] != '\n' && p[k] != '\t' && k < sizeof name - 1)
                k++;
            memcpy(name, p, k);
            name[k] = 0;
            break;
        }
    }
    free(cnf);
    snprintf(path, sizeof path, "\\%s;1", name);
    if (!name[0] || xsg_disc_read_file(path, &exe, &en) != 0)
        return 0;
    md5_state_t md5;
    md5_byte_t d[16];
    md5_init(&md5);
    md5_append(&md5, (const md5_byte_t *)name, (int)strlen(name));
    md5_append(&md5, exe, (int)en);
    md5_finish(&md5, d);
    free(exe);
    for (int i = 0; i < 16; i++)
        snprintf(out + 2 * i, 3, "%02x", d[i]);
    xsg_logf("[ach] the disc: %s, %u bytes, hash %s\n", name, en, out);
    return 1;
}

/* ---- the network, through xsg-gpu ---------------------------------------------------------------------------------- */

static char *dup_n(const char *s, size_t n)
{
    char *d = malloc(n + 1);
    if (d) {
        memcpy(d, s, n);
        d[n] = 0;
    }
    return d;
}

static void req_free(struct req *q)
{
    if (q->post)
        wipe(q->post, strlen(q->post));
    free(q->url);
    free(q->post);
    free(q->type);
    free(q);
}

/* "&m=..." of a ping is the line about what the player does: left out when achievements.presence is off */
static void strip_presence(char *post)
{
    if (strncmp(post, "r=ping&", 7) && !strstr(post, "&r=ping"))
        return;
    char *m = strstr(post, "&m=");
    if (!m)
        return;
    char *end = strchr(m + 1, '&');
    memmove(m, end ? end : m + strlen(m), strlen(end ? end : m + strlen(m)) + 1);
}

static int slot_give(struct req *q)
{
    for (int i = 0; i < ACH_SLOTS; i++) {
        AchSlot *s = &sh->slot[i];
        if (inflight[i] || __atomic_load_n(&s->state, __ATOMIC_ACQUIRE) != ACH_SLOT_FREE)
            continue;
        const size_t pn = q->post ? strlen(q->post) : 0;
        if (strlen(q->url) >= ACH_URL || pn >= ACH_POST)
            return -1;
        snprintf(s->url, ACH_URL, "%s", q->url);
        snprintf(s->type, sizeof s->type, "%s", q->type ? q->type : "");
        memcpy(s->post, q->post ? q->post : "", pn + 1);
        s->post_len = (uint32_t)pn;
        s->serial = ++serial;
        s->status = 0;
        s->len = 0;
        inflight[i] = q;
        __atomic_store_n(&s->state, ACH_SLOT_ASKED, __ATOMIC_RELEASE);
        return 1;
    }
    return 0;
}

static void answer(struct req *q, int status_code, const char *body, size_t n)
{
    rc_api_server_response_t r;
    memset(&r, 0, sizeof r);
    r.body = body;
    r.body_length = n;
    r.http_status_code = status_code ? status_code : RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
    q->cb(&r, q->data);
}

static void RC_CCONV server_call(const rc_api_request_t *request, rc_client_server_callback_t cb, void *data, rc_client_t *c)
{
    (void)c;
    struct req *q = calloc(1, sizeof *q);
    if (!q) {
        rc_api_server_response_t r = {0};
        r.http_status_code = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
        cb(&r, data);
        return;
    }
    q->url = dup_n(request->url, strlen(request->url));
    q->post = request->post_data ? dup_n(request->post_data, strlen(request->post_data)) : NULL;
    q->type = request->content_type ? dup_n(request->content_type, strlen(request->content_type)) : NULL;
    q->cb = cb;
    q->data = data;
    if (q->post && !xsg_cfg_on("achievements.presence"))
        strip_presence(q->post);
    send_req(q);
}

/* Into a free slot, or in line for one */
static void send_req(struct req *q)
{
    const int k = sh ? slot_give(q) : -1;
    if (k < 0) {
        answer(q, RC_API_SERVER_RESPONSE_CLIENT_ERROR, "", 0);
        req_free(q);
    } else if (k == 0) {
        struct req **t = &waiting;
        while (*t)
            t = &(*t)->next;
        *t = q;
    }
}

/* The answers xsg-gpu has put back, and the requests that wait for a slot */
static void pump_net(void)
{
    for (int i = 0; i < ACH_SLOTS; i++) {
        AchSlot *s = &sh->slot[i];
        struct req *q = inflight[i];
        if (__atomic_load_n(&s->state, __ATOMIC_ACQUIRE) != ACH_SLOT_DONE)
            continue;
        /* xsg-gpu's own answer (local_call): the token, opened or encrypted, wiped once read; says nothing of the server */
        const int local = !strncmp(s->url, "xsg:", 4);
        const size_t n = s->len <= ACH_BODY ? s->len : 0;
        if (!q) {   /* asked for before achievements were switched off and on again: nobody waits for it */
            if (local)
                wipe(s->body, n);
            wipe(s->post, ACH_POST);
            __atomic_store_n(&s->state, ACH_SLOT_FREE, __ATOMIC_RELEASE);
            continue;
        }
        inflight[i] = NULL;
        wipe(s->post, ACH_POST);
        char *body = dup_n(s->body, n);
        if (local)
            wipe(s->body, n);
        const int code = s->len <= ACH_BODY ? s->status : 0;
        if (!local)
            net_bad = code <= 0 || code == 429 || code >= 500;
        const char *a = !net_bad && q->post && !strncmp(q->post, "r=awardachievement&", 19) ? strstr(q->post, "&a=") : NULL;
        /* answered: it has arrived, refused or not; only a login refused says nothing about the unlock */
        if (a && code != 401 && code != 403 && xsg_ach_unsent_drop((uint32_t)strtoul(a + 3, NULL, 10)))
            rows_dirty = 1;
        __atomic_store_n(&s->state, ACH_SLOT_FREE, __ATOMIC_RELEASE);
        answer(q, code, body ? body : "", body ? n : 0);
        if (local && body)
            wipe(body, n);
        free(body);
        req_free(q);
        dirty = 1;
    }
    while (waiting) {
        struct req *q = waiting;
        const int k = slot_give(q);
        if (k == 0)
            break;
        waiting = q->next;
        if (k < 0) {
            answer(q, RC_API_SERVER_RESPONSE_CLIENT_ERROR, "", 0);
            req_free(q);
        }
    }
}

/* ---- what the pages and notices show ------------------------------------------------------------------------------ */

static void say(const char *fmt, const char *what)
{
    char english[sizeof message];   /* the log keeps English */
    snprintf(english, sizeof english, fmt, what ? what : "");
    TF(message, sizeof message, fmt, what ? what : "");
    xsg_logf("[ach] %s\n", english);
    dirty = 1;
}

/* The same, made already: in English for the log, in the language for the pages */
static void said(const char *english, const char *shown)
{
    snprintf(message, sizeof message, "%s", shown);
    xsg_logf("[ach] %s\n", english);
    dirty = 1;
}

static void notice(int kind, const char *title, const char *text, const char *badge, unsigned points)
{
    if (!sh || (kind != ACH_NOTE_ERROR && !xsg_cfg_on("achievements.notices")))
        return;
    const unsigned w = sh->notice_w;
    AchNotice *n = &sh->notice[w % ACH_NOTICES];
    n->kind = (uint32_t)kind;
    n->points = points;
    snprintf(n->title, sizeof n->title, "%s", title ? title : "");
    snprintf(n->text, sizeof n->text, "%s", text ? text : "");
    snprintf(n->badge, sizeof n->badge, "%s", badge ? badge : "");
    __atomic_store_n(&sh->notice_w, w + 1, __ATOMIC_RELEASE);
}

/* What the notice says when play turns into a game that counts nothing (ach_ui.cpp says it shorter beside the count) */
static const char *idle_text(int why)
{
    switch (why) {
    case ACH_IDLE_CHEATS: return _("This game has used cheats (Settings, Cheats): nothing unlocks in it.");
    case ACH_IDLE_RANDOM: return _("A randomized game: nothing unlocks in it.");
    case ACH_IDLE_NGPLUS: return _("A New Game+: nothing unlocks in it. Start a new game without it to unlock again.");
    case ACH_IDLE_EASY: return _("The difficulty is easier than the original's (Settings, Gameplay): nothing unlocks until it is Original or harder.");
    default: return "";
    }
}

/* One quiet notice while the connection is away, however often rc_client finds it away: the rest is in "Last message" */
static void net_lost(const char *what)   /* what: English, marked */
{
    said(what, _(what));
    if (!net_told)
        notice(ACH_NOTE_ERROR, _("No connection to RetroAchievements"), _("Unlocks are kept on this PC and sent once it is back."), NULL, 0);
    net_told = 1;
}

/* What failed for the connection is asked for again after 30 s, then less often, up to every 5 minutes */
static void retry_later(void)
{
    retry_wait = retry_wait ? (retry_wait * 2 < 300 ? retry_wait * 2 : 300) : 30;
    retry_at = time(NULL) + retry_wait;
}

static void badge_of(const rc_client_achievement_t *a, int locked, char *out, size_t n)
{
    const char *u = locked ? a->badge_locked_url : a->badge_url;
    if (u && u[0])
        snprintf(out, n, "%s", u);
    else if (rc_client_achievement_get_image_url(a, locked ? RC_CLIENT_ACHIEVEMENT_STATE_ACTIVE : RC_CLIENT_ACHIEVEMENT_STATE_UNLOCKED,
                                                 out, n) != RC_OK)
        out[0] = 0;
}

static void fill_rows(AchState *st)
{
    st->rows = 0;
    st->pending = (uint32_t)xsg_ach_unsent_n();
    if (!client || !rc_client_is_game_loaded(client))
        return;
    rc_client_achievement_list_t *l = rc_client_create_achievement_list(client, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE,
                                                                       RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
    for (uint32_t b = 0; l && b < l->num_buckets; b++)
        for (uint32_t i = 0; i < l->buckets[b].num_achievements && st->rows < ACH_ROWS; i++) {
            const rc_client_achievement_t *a = l->buckets[b].achievements[i];
            AchRow *r = &st->row[st->rows++];
            const int got = (a->unlocked & RC_CLIENT_ACHIEVEMENT_UNLOCKED_SOFTCORE) != 0;
            r->id = a->id;
            r->points = a->points;
            r->state = got ? ACH_ROW_UNLOCKED : l->buckets[b].bucket_type == RC_CLIENT_ACHIEVEMENT_BUCKET_UNSUPPORTED ||
                                                        a->state == RC_CLIENT_ACHIEVEMENT_STATE_DISABLED
                                                    ? ACH_ROW_UNSUPPORTED
                                                    : ACH_ROW_LOCKED;
            r->type = a->type;
            r->unlocked_at = got ? (uint32_t)a->unlock_time : 0;
            r->permille = a->measured_progress[0] ? (int32_t)(a->measured_percent * 10.0f) : -1;
            snprintf(r->title, sizeof r->title, "%s", a->title ? a->title : "");
            snprintf(r->text, sizeof r->text, "%s", a->description ? a->description : "");
            snprintf(r->progress, sizeof r->progress, "%s", a->measured_progress);
            badge_of(a, 0, r->badge, sizeof r->badge);
            badge_of(a, 1, r->badge_locked, sizeof r->badge_locked);
        }
    if (l)
        rc_client_destroy_achievement_list(l);
}

static void publish(void)
{
    if (!sh || (!dirty && !rows_dirty))
        return;
    AchState *st = &sh->state;
    __atomic_store_n(&st->seq, st->seq + 1, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    st->status = (uint32_t)status;
    st->idle = (uint32_t)idle;
    st->cmd_done = cmd_seen;
    const rc_client_user_t *u = client ? rc_client_get_user_info(client) : NULL;
    snprintf(st->user, sizeof st->user, "%s", u ? u->display_name : "");
    st->score = u ? u->score_softcore : 0;
    const rc_client_game_t *g = client && rc_client_is_game_loaded(client) ? rc_client_get_game_info(client) : NULL;
    snprintf(st->game, sizeof st->game, "%s", g && g->title ? g->title : "");
    snprintf(st->hash, sizeof st->hash, "%s", hash);
    snprintf(st->message, sizeof st->message, "%s", message);
    rc_client_user_game_summary_t sum;
    memset(&sum, 0, sizeof sum);
    if (g)
        rc_client_get_user_game_summary(client, &sum);
    st->total = sum.num_core_achievements;
    st->unlocked = sum.num_unlocked_achievements;
    st->unsupported = sum.num_unsupported_achievements;
    st->points = sum.points_core;
    st->points_unlocked = sum.points_unlocked;
    st->presence[0] = 0;
    if (g && client && rc_client_has_rich_presence(client))
        rc_client_get_rich_presence_message(client, st->presence, sizeof st->presence);
    if (rows_dirty)
        fill_rows(st);
    __atomic_thread_fence(__ATOMIC_RELEASE);
    __atomic_store_n(&st->seq, st->seq + 1, __ATOMIC_RELEASE);
    dirty = rows_dirty = 0;
}

/* ---- the client ---------------------------------------------------------------------------------------------------- */

static uint32_t RC_CCONV read_memory(uint32_t address, uint8_t *buffer, uint32_t n, rc_client_t *c)
{
    (void)c;
    return xsg_ach_read(address, buffer, n);
}

static void RC_CCONV log_line(const char *m, const rc_client_t *c)
{
    (void)c;
    xsg_logf("[ach] rc_client: %s\n", m);
}

static void RC_CCONV logged_in(int result, const char *error, rc_client_t *c, void *ud);
static int idle_reason(void);
static void resume(void);

static void RC_CCONV game_loaded(int result, const char *error, rc_client_t *c, void *ud)
{
    (void)c;
    (void)ud;
    xsg_ach_map_end();
    rows_dirty = dirty = 1;
    if (result == RC_OK) {
        rc_client_user_game_summary_t sum;
        const rc_client_game_t *g = rc_client_get_game_info(client);
        char line[160], english[160];
        rc_client_get_user_game_summary(client, &sum);
        status = ACH_ST_ACTIVE;
        const char *f = sum.num_unsupported_achievements ? N_("%u of %u unlocked, some cannot be unlocked in this version")
                                                        : N_("%u of %u unlocked");
        snprintf(english, sizeof english, f, sum.num_unlocked_achievements, sum.num_core_achievements);
        TF(line, sizeof line, f, sum.num_unlocked_achievements, sum.num_core_achievements);
        said(english, line);
        notice(ACH_NOTE_INFO, g && g->title ? g->title : _("Achievements"), line, NULL, 0);
        if (sum.num_unsupported_achievements)
            xsg_logf("[ach] %u achievements read memory the port cannot map: achievements_addresses.txt has the list\n",
                     sum.num_unsupported_achievements);
        retry_wait = 0;
        if (pending_set && !idle_reason())
            resume();   /* the set came after play began (a retry): the loaded save's progress is still to go in */
    } else if (result == RC_NO_GAME_LOADED) {
        status = ACH_ST_NO_SET;
        say(N_("This disc has no achievements on the server. A changed or patched program has another hash."), NULL);
    } else if (net_bad) {
        status = ACH_ST_OFFLINE;
        net_lost(N_("No connection to the server: the set is asked for again in a while."));
        retry_later();
    } else {
        status = ACH_ST_OFFLINE;
        say(N_("The set could not be loaded: %s"), error);
    }
}

/* A sentence about the unlocks from before, in the settings and as a notice */
static void before_said(const char *format, ...)
{
    char line[160], english[160];
    va_list a;
    va_start(a, format);
    vsnprintf(english, sizeof english, format, a);
    va_end(a);
    va_start(a, format);
    xsg_vtrf(line, sizeof line, NULL, format, NULL, 0, a);
    va_end(a);
    said(english, line);
    notice(ACH_NOTE_INFO, _("Unlocks from last time"), line, NULL, 0);
}

/* The unlocks not sent yet, signed with this token */
static void unsent_open(const char *user, const char *token)
{
    char path[1024];
    beside_settings(path, sizeof path, "achievements.unsent");
    if (!xsg_ach_unsent_open(path, sh->host, user, token))
        before_said("%s", _("The file with the unlocks still to be sent was changed outside the game, so it was thrown away."));
    rows_dirty = 1;
}

static int login_token(void)
{
    char user[128], token[256];
    status = ACH_ST_LOGGING_IN;   /* first: token_opened checks it, and an answer that fails may come at once */
    const int got = token_read(user, sizeof user, token, sizeof token);
    if (got != 1)
        return got;
    unsent_open(user, token);   /* now: if this token is refused, the next one signs them anew */
    xsg_crash_account(user);
    rc_client_begin_login_with_token(client, user, token, logged_in, NULL);
    wipe(token, sizeof token);
    return 1;
}

static int have_hash(void)
{
    if (hash[0] || disc_hash(hash))
        return 1;
    status = ACH_ST_NO_SET;
    say(N_("The disc's program could not be read for its hash."), NULL);
    return 0;
}

static void load_game(void)
{
    char path[1024];
    if (!have_hash())
        return;
    status = ACH_ST_LOADING;
    dirty = 1;
    beside_settings(path, sizeof path, "achievements_addresses.txt");
    xsg_ach_map_begin(path, "Xenosaga Episode I", hash);
    rc_client_begin_load_game(client, hash, game_loaded, NULL);
}

/* One of them is dealt with; after the last one, the set for playing */
static void before_done(void)
{
    if (--before_left)
        return;
    if (before_tossed) {
        char text[160];
        TFN(text, sizeof text, before_tossed, "%d unlock kept on this PC did not match the game and was thrown away.",
            "%d unlocks kept on this PC did not match the game and were thrown away.", before_tossed);
        before_said("%s", text);
    }
    if (before_sent) {
        char text[160];
        TFN(text, sizeof text, before_sent, "%d unlock earned without a connection is now sent.",
            "%d unlocks earned without a connection are now sent.", before_sent);
        before_said("%s", text);
    }
    load_game();
}

static void RC_CCONV before_answered(const rc_api_server_response_t *r, void *gen)
{
    if ((uintptr_t)gen != token_gen)
        return;                 /* logged out or switched off meanwhile */
    before_sent += r->http_status_code == 200;
    before_done();
}

static void before_send(const rc_client_user_t *u, const AchUnsent *a)
{
    const rc_api_host_t at = {sh->host[0] ? sh->host : NULL, NULL};
    const int64_t ago = (int64_t)time(NULL) - a->when;
    rc_api_award_achievement_request_t want = {0};
    rc_api_request_t q;
    want.username = u->username;
    want.api_token = u->token;
    want.achievement_id = a->id;
    want.game_hash = a->hash;
    want.seconds_since_unlock = ago > 0 ? (uint32_t)(ago < 0x7fffffff ? ago : 0x7fffffff) : 0;
    if (rc_api_init_award_achievement_request_hosted(&q, &want, &at) == RC_OK)
        server_call(&q, before_answered, (void *)(uintptr_t)token_gen, client);
    else
        before_done();
    rc_api_destroy_request(&q);
}

/* From here up the server's own notes, put into the set as achievements of 0 points ("Unknown Emulator", while the client is
   not registered).  rc_client shows them and sends nothing, so they are not kept as unsent (rc_client.c, WARNING_ID). */
#define WARNING_ID 101000001u

static const char *definition(const rc_api_fetch_game_sets_response_t *g, uint32_t id)
{
    for (uint32_t i = 0; i < g->num_sets; i++)
        for (uint32_t k = 0; k < g->sets[i].num_achievements; k++)
            if (g->sets[i].achievements[k].id == id)
                return g->sets[i].achievements[k].definition;
    return NULL;
}

/* The set as the server has it: each unlock's kept state has to earn its achievement by the set's own conditions */
static void RC_CCONV sets_answered(const rc_api_server_response_t *r, void *gen)
{
    const rc_client_user_t *u = rc_client_get_user_info(client);
    rc_api_fetch_game_sets_response_t g;

    if ((uintptr_t)gen != token_gen)
        return;
    const int got = rc_api_process_fetch_game_sets_server_response(&g, r);
    if (u && got == RC_OK && g.response.succeeded && g.num_sets) {
        before_sent = before_tossed = 0;
        before_left = 1;        /* this loop's own */
        for (int i = 0; i < xsg_ach_unsent_n();) {
            const AchUnsent *a = xsg_ach_unsent(i);
            const char *d = definition(&g, a->id);
            if (strcmp(a->hash, hash)) {        /* another disc's: when that one is played */
                i++;
            } else if (a->id >= WARNING_ID) {   /* kept by 0.1.53 and before */
                xsg_ach_unsent_drop(a->id);
                rows_dirty = 1;
            } else if (!d || !xsg_ach_proof_check(a->proof, d)) {
                xsg_logf("[ach] unlock %u kept on this PC %s: thrown away\n", a->id,
                         d ? "does not match the game's state" : "is not in the set");
                xsg_ach_unsent_drop(a->id);
                before_tossed++;
                rows_dirty = 1;
            } else {
                before_left++;
                before_send(u, a);
                i++;
            }
        }
        before_done();
    } else {
        load_game();            /* says what is wrong and asks again later; the unlocks wait on */
    }
    rc_api_destroy_fetch_game_sets_response(&g);
}

/* First what an earlier run could not send, then the set: its list then has them unlocked already */
static void begin_set(void)
{
    const rc_client_user_t *u = rc_client_get_user_info(client);
    const rc_api_host_t at = {sh->host[0] ? sh->host : NULL, NULL};
    rc_api_fetch_game_sets_request_t want = {0};
    rc_api_request_t q;

    if (!u || !xsg_ach_unsent_n()) {
        load_game();
        return;
    }
    if (!have_hash())
        return;
    want.username = u->username;
    want.api_token = u->token;
    want.game_hash = hash;
    if (rc_api_init_fetch_game_sets_request_hosted(&q, &want, &at) == RC_OK) {
        status = ACH_ST_LOADING;
        dirty = 1;
        server_call(&q, sets_answered, (void *)(uintptr_t)token_gen, client);
    } else {
        load_game();
    }
    rc_api_destroy_request(&q);
}

static void RC_CCONV logged_in(int result, const char *error, rc_client_t *c, void *ud)
{
    (void)ud;
    const rc_client_user_t *u = rc_client_get_user_info(c);
    dirty = 1;
    if (result != RC_OK || !u) {
        if (result == RC_INVALID_CREDENTIALS || result == RC_EXPIRED_TOKEN || result == RC_ACCESS_DENIED) {
            token_forget();
            status = ACH_ST_LOGIN;
        } else if (net_bad) {
            status = ACH_ST_OFFLINE;
            net_lost(N_("No connection to the server: logging in again in a while."));
            retry_later();   /* with the token kept; a password typed in is gone, so that one is typed again */
            return;
        } else {
            status = ACH_ST_OFFLINE;
        }
        say(N_("Login failed: %s"), error);
        notice(ACH_NOTE_ERROR, _("Login failed"), error, NULL, 0);
        return;
    }
    token_write(u->username, u->token);
    retry_wait = 0;
    status = ACH_ST_READY;
    xsg_crash_account_shown(u->display_name);   /* (said next: the site may show another name than the one logged in with) */
    say(N_("Logged in as %s."), u->display_name);
    unsent_open(u->username, u->token);
    begin_set();
}

static void RC_CCONV event(const rc_client_event_t *e, rc_client_t *c)
{
    (void)c;
    char badge[ACH_PIC];
    rows_dirty = dirty = 1;
    switch (e->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
        badge_of(e->achievement, 0, badge, sizeof badge);
        xsg_logf("[ach] unlocked %u \"%s\" (%u points)\n", e->achievement->id, e->achievement->title, e->achievement->points);
        if (e->achievement->id < WARNING_ID)
            xsg_ach_unsent_add(e->achievement->id, hash, xsg_ach_proof_make(e->achievement));
        notice(ACH_NOTE_UNLOCK, e->achievement->title, e->achievement->description, badge, e->achievement->points);
        break;
    case RC_CLIENT_EVENT_GAME_COMPLETED: {
        const rc_client_game_t *g = rc_client_get_game_info(client);
        notice(ACH_NOTE_MASTERY, g && g->title ? g->title : "", _("Every achievement of the set is unlocked."), NULL, 0);
        break;
    }
    case RC_CLIENT_EVENT_SERVER_ERROR:
        say(N_("The server refused: %s"), e->server_error && e->server_error->error_message ? e->server_error->error_message : "");
        break;
    case RC_CLIENT_EVENT_DISCONNECTED:
        net_lost(N_("No connection to the server. Unlocks are kept on this PC and sent when it is back."));
        break;
    case RC_CLIENT_EVENT_RECONNECTED:
        say(N_("Connected again; the waiting unlocks were sent."), NULL);
        break;
    }
}

static void stop(void)
{
    if (!client)
        return;
    rc_client_destroy(client);   /* answers what is in flight with aborts: their callbacks see the client gone */
    client = NULL;
    for (int i = 0; i < ACH_SLOTS; i++) {
        if (inflight[i]) {
            req_free(inflight[i]);
            inflight[i] = NULL;
        }
        uint32_t asked = ACH_SLOT_ASKED;   /* not taken by xsg-gpu yet, and its thread stops now: given back */
        if (sh && __atomic_compare_exchange_n(&sh->slot[i].state, &asked, ACH_SLOT_FREE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            wipe(sh->slot[i].post, ACH_POST);
    }
    while (waiting) {
        struct req *q = waiting;
        waiting = q->next;
        req_free(q);
    }
    xsg_ach_map_end();
    status = ACH_ST_OFF;
    retry_at = 0;
    token_gen++;                 /* an answer to send_before that still comes is nobody's */
    xsg_ach_unsent_close();
    message[0] = 0;
    rows_dirty = dirty = 1;
    xsg_logf("[ach] off\n");
}

static void start(void)
{
    const char *host = xsg_cfg("achievements.host");

    if (!sh) {
        status = ACH_ST_OFFLINE;
        say(N_("Achievements need the renderer process (renderer.gs = gpu)."), NULL);
        return;
    }
    client = rc_client_create(read_memory, server_call);
    if (!client)
        return;
    rc_client_set_hardcore_enabled(client, 0);   /* casual only: hardcore and leaderboards are not for ports */
    rc_client_set_unofficial_enabled(client, 0);
    rc_client_set_encore_mode_enabled(client, 0);
    rc_client_enable_logging(client, RC_CLIENT_LOG_LEVEL_INFO, log_line);
    rc_client_set_event_handler(client, event);
    if (host && host[0])
        rc_client_set_host(client, host);
    snprintf(sh->host, sizeof sh->host, "%s", host ? host : "");
    rc_client_get_user_agent_clause(client, sh->clause, sizeof sh->clause);
    xsg_logf("[ach] on: casual mode, server %s, %s\n", host && host[0] ? host : "retroachievements.org", sh->clause);
    message[0] = 0;
    net_bad = net_told = 0;
    retry_at = retry_wait = 0;
    if (!login_token())
        status = ACH_ST_LOGIN;
    rows_dirty = dirty = 1;
}

static void commands(void)
{
    AchCmd *k = &sh->cmd;
    const unsigned seq = __atomic_load_n(&k->seq, __ATOMIC_ACQUIRE);
    if (seq == cmd_seen)
        return;
    char user[64], pass[256];
    memcpy(user, k->user, sizeof user);
    memcpy(pass, k->pass, sizeof pass);
    wipe(k->pass, sizeof k->pass);
    user[sizeof user - 1] = pass[sizeof pass - 1] = 0;
    cmd_seen = seq;
    dirty = 1;
    if (!client) {
        wipe(pass, sizeof pass);
        return;
    }
    if (k->op == ACH_CMD_LOGIN && user[0] && pass[0]) {
        rc_client_logout(client);   /* also unloads the game */
        token_gen++;
        retry_at = 0;
        status = ACH_ST_LOGGING_IN;
        message[0] = 0;
        xsg_crash_account(user);
        rc_client_begin_login_with_password(client, user, pass, logged_in, NULL);
    } else if (k->op == ACH_CMD_LOGOUT) {
        rc_client_logout(client);
        token_forget();
        xsg_ach_unsent_close();
        retry_at = 0;
        status = ACH_ST_LOGIN;
        say(N_("Logged out. The token on this PC is deleted."), NULL);
        rows_dirty = 1;
    }
    wipe(pass, sizeof pass);
}

/* The login or the set that failed for the connection, once its time has come */
static void retry(void)
{
    if (!retry_at || time(NULL) < retry_at || status != ACH_ST_OFFLINE)
        return;
    retry_at = 0;
    if (rc_client_get_user_info(client))
        begin_set();
    else if (!login_token())
        status = ACH_ST_LOGIN;
    dirty = 1;
}

/* An easier fight than the original's: more damage dealt, less taken, more experience (difficulty.c) */
static int easier(void)
{
    const char *d = xsg_cfg("game.difficulty");
    return d && (!strcmp(d, "story") || !strcmp(d, "easy"));
}

/* Why the client only idles now, 0: the game runs.  The set is the original game's: a game the port changes in what it
   gives or how hard it is would unlock what was not earned in it (a cheat's items, a randomized drop, a New Game+'s
   levels, an easier fight), so such a game counts nothing.  Cheats, the randomizer and the round are the save's, and a
   game loaded from it has them again; the difficulty is a setting, and counting goes on once it is the original's or harder. */
static int idle_reason(void)
{
    if (!xsg_in_game)
        return ACH_IDLE_TITLE;
    if (xsg_theater_on())
        return ACH_IDLE_THEATER;
    if (xsg_cheats_used())
        return ACH_IDLE_CHEATS;
    if (xsg_mix_on(NULL))
        return ACH_IDLE_RANDOM;
    if (pm_newgame_round() >= 2)
        return ACH_IDLE_NGPLUS;
    if (easier())
        return ACH_IDLE_EASY;
    /* a test room or a test's shortcut: only against a stand-in for the server, never on an account */
    if (xsg_cfg("debug.room") || xsg_cfg("debug.jump") || xsg_cfg("debug.scene_list") || xsg_cfg("debug.jump2") || xsg_cfg("debug.pos") ||
        xsg_cfg_on("debug.give_all") || xsg_cfg("debug.mix") || xsg_cfg_on("debug.skip_events")) {
        const char *h = xsg_cfg("achievements.host");
        if (!h || (strncmp(h, "http://127.0.0.1", 16) && strncmp(h, "http://localhost", 16)))
            return ACH_IDLE_TEST;
    }
    return ACH_IDLE_RUNS;
}

static void settings(void)
{
    if (cfg_seen == xsg_cfg_gen)
        return;
    cfg_seen = xsg_cfg_gen;
    const int want = xsg_cfg_on("achievements.enabled");
    if (want == on)
        return;
    on = want;
    sh = xsg_gpu_shm_base() ? (AchShared *)((char *)xsg_gpu_shm_base() + XSG_GPU_ACH_OFF) : NULL;
    if (on)
        start();
    else
        stop();
    publish();
}

/* Play starts again after the title or the Theater: what the client counted belongs to another game */
static void resume(void)
{
    if (pending_set) {
        if (xsg_ach_progress_put(client, pending, pending_n) == RC_OK)
            xsg_logf("[ach] the save's progress put back (%zu bytes)\n", pending_n);
        else
            xsg_logf("[ach] the save's progress (%zu bytes) is not as rcheevos writes it: started over\n", pending_n);
        rows_dirty = dirty = 1;
        free(pending);
        pending = NULL;
        pending_n = 0;
        pending_set = 0;
    } else {
        rc_client_reset(client);
    }
}

void xsg_ach_vblank(void)
{
    settings();
    if (!client)
        return;
    commands();
    pump_net();
    retry();
    idle = idle_reason();
    if (idle != was_idle) {
        const int out = was_idle == ACH_IDLE_TITLE || was_idle == ACH_IDLE_THEATER;
        if (out && idle != ACH_IDLE_TITLE && idle != ACH_IDLE_THEATER && rc_client_is_game_loaded(client))
            resume();       /* (also into a game that counts nothing: once it counts again, it starts from its save's) */
        if (idle >= ACH_IDLE_CHEATS && status == ACH_ST_ACTIVE)
            notice(ACH_NOTE_ERROR, _("Achievements paused"), idle_text(idle), NULL, 0);
        was_idle = idle;
        dirty = 1;
    }
    if (idle)
        rc_client_idle(client);
    else
        rc_client_do_frame(client);
    if (xsg_frame % 60 == 0)
        dirty = rows_dirty = 1;   /* the presence line, measured progress */
    publish();
}

/* The game has just written a new scene's number and reads its files next (GameResourceLoad, res_get_path.c).  On a PS2
   the disc took many frames for that, with the new scene over the old map: what the set's story achievements look for.
   Here the files are there at once and the next vblank may find the new map, so the client looks at this moment too. */
void xsg_ach_scene(void)
{
    if (client && !was_idle && !pending_set && !idle_reason())
        rc_client_do_frame(client);
}

/* The game stands still (the system screen, the window away; pcmenu/pm_system.c): the login goes on */
void xsg_ach_held(void)
{
    settings();
    if (!client)
        return;
    commands();
    pump_net();
    retry();
    rc_client_idle(client);
    publish();
}

/* ---- the port's saves and retries (pcmenu/pm_save.c) ------------------------------------------------------------- */

void xsg_ach_progress_save(const char *save_path)
{
    char path[1100];
    snprintf(path, sizeof path, "%s.rach", save_path);
    if (!client || !rc_client_is_game_loaded(client)) {
        remove(path);
        return;
    }
    const size_t n = rc_client_progress_size(client);
    uint8_t *b = n ? malloc(n) : NULL;
    if (b && rc_client_serialize_progress_sized(client, b, n) == RC_OK) {
        FILE *f = fopen(path, "wb");
        if (f) {
            fwrite(b, 1, n, f);
            fclose(f);
        }
    }
    free(b);
}

/* A save is loaded: its progress (or none, for a save without it) is put back when play starts */
void xsg_ach_progress_load(const char *save_path)
{
    char path[1100];
    free(pending);
    pending = NULL;
    pending_n = 0;
    pending_set = client != NULL;
    snprintf(path, sizeof path, "%s.rach", save_path);
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > 0 && n < (16 << 20) && (pending = malloc((size_t)n)) && fread(pending, 1, (size_t)n, f) == (size_t)n)
        pending_n = (size_t)n;
    else {
        free(pending);
        pending = NULL;
    }
    fclose(f);
}

/* A load asked for during play has started (taken), past the title without stopping there; or it was dropped */
void xsg_ach_progress_begin(int taken)
{
    if (taken && pending_set && client && rc_client_is_game_loaded(client))
        resume();
    else if (!taken) {
        free(pending);
        pending = NULL;
        pending_n = 0;
        pending_set = 0;
    }
}

/* A fight is about to begin that can be retried; and it is retried */
void xsg_ach_progress_keep(void)
{
    free(kept);
    kept = NULL;
    kept_n = 0;
    if (!client || !rc_client_is_game_loaded(client))
        return;
    kept_n = rc_client_progress_size(client);
    if (kept_n && (kept = malloc(kept_n)) && rc_client_serialize_progress_sized(client, kept, kept_n) != RC_OK) {
        free(kept);
        kept = NULL;
    }
    if (kept)
        xsg_logf("[ach] the progress before the fight kept (%zu bytes)\n", kept_n);
}

void xsg_ach_progress_back(void)
{
    if (client && kept && rc_client_is_game_loaded(client)) {
        xsg_ach_progress_put(client, kept, kept_n);
        rows_dirty = dirty = 1;
        xsg_logf("[ach] the progress before the fight put back\n");
    }
}
