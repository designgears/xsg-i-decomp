/*
 * The unlocks the server has not had yet, in achievements.unsent beside settings.ini: written at the unlock, taken out
 * when the server has answered, so that quitting (or a crash) while the connection is away loses none.
 *
 *   xsg-unsent 1
 *   HOST
 *   USER
 *   ID WHEN HASH STATE      one line each; STATE: ach_proof.c
 *   SIGNATURE               HMAC-MD5 of all the lines above
 *
 * The key is the player's login token, which is not in this file: a line written in or changed by hand fails the
 * signature, and then the whole file is thrown away.  Who has the token and makes a signature with it could as well
 * send the server an unlock directly, so the file gives nobody anything new; and the state has to earn the achievement
 * besides (achievements.c: sets_answered).
 */
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ach_unsent.h"
#include "md5.h"
#include "xsg_rt.h"

#define MOST 256
#define MOST_FILE (16 << 20)
#define LINE 80                 /* a line without its state */

static AchUnsent list[MOST];
static int count;
static char file[1024], head[512];      /* "" : closed */
static unsigned char key[16];           /* the token's MD5: the token itself is not kept here */

static void digest(const void *a, size_t an, const void *b, size_t bn, unsigned char out[16])
{
    md5_state_t m;
    md5_init(&m);
    md5_append(&m, a, (int)an);
    md5_append(&m, b, (int)bn);
    md5_finish(&m, out);
}

static void sign(const char *text, size_t n, char out[33])
{
    unsigned char in[64], outer[64], d[16];
    memset(in, 0x36, sizeof in);
    memset(outer, 0x5c, sizeof outer);
    for (int i = 0; i < 16; i++)
        in[i] ^= key[i], outer[i] ^= key[i];
    digest(in, sizeof in, text, n, d);
    digest(outer, sizeof outer, d, sizeof d, d);
    for (int i = 0; i < 16; i++)
        snprintf(out + 2 * i, 3, "%02x", d[i]);
}

/* Beside the old one first, so that a crash in between leaves one of them whole */
static void write_file(void)
{
    char part[1040], sig[33];
    size_t n, most = sizeof head + 40;
    char *text;

    for (int i = 0; i < count; i++)
        most += LINE + strlen(list[i].proof);
    text = file[0] ? malloc(most) : NULL;
    if (!text)
        return;
    if (!count) {
        remove(file);
        free(text);
        return;
    }
    n = (size_t)snprintf(text, most, "%s", head);
    for (int i = 0; i < count; i++)
        n += (size_t)snprintf(text + n, most - n, "%u %" PRId64 " %s %s\n", list[i].id, list[i].when, list[i].hash, list[i].proof);
    sign(text, n, sig);
    n += (size_t)snprintf(text + n, most - n, "%s\n", sig);
    snprintf(part, sizeof part, "%s.part", file);
    FILE *f = fopen(part, "wb");
    int ok = f && fwrite(text, 1, n, f) == n;
    if (f && fclose(f))
        ok = 0;
#ifdef _WIN32
    if (ok)
        remove(file);           /* its rename does not replace */
#endif
    if (!ok || rename(part, file))
        xsg_logf("[ach] could not write %s: an unlock not sent before the game is closed would be lost\n", file);
    free(text);
}

/* Takes `proof` */
static void put(uint32_t id, int64_t when, const char *hash, char *proof)
{
    int known = !id || !proof || count == MOST;
    for (int i = 0; i < count; i++)
        known |= list[i].id == id;
    if (known) {
        free(proof);
        return;
    }
    list[count].id = id;
    list[count].when = when;
    list[count].proof = proof;
    snprintf(list[count++].hash, sizeof list[0].hash, "%s", hash);
}

static void forget(void)
{
    while (count)
        free(list[--count].proof);
}

static char *whole_file(size_t *n)
{
    FILE *f = fopen(file, "rb");
    char *text = NULL;
    long size;

    if (!f)
        return NULL;
    if (!fseek(f, 0, SEEK_END) && (size = ftell(f)) >= 0 && size < MOST_FILE && !fseek(f, 0, SEEK_SET)
        && (text = malloc((size_t)size + 1)) != NULL)
        text[*n = fread(text, 1, (size_t)size, f)] = 0;
    fclose(f);
    return text;
}

/* 0: not as the game wrote it */
static int read_file(void)
{
    char sig[33];
    size_t n = 0;
    char *text = whole_file(&n);
    const size_t top = strlen(head), end = n > 33 ? n - 33 : 0;

    if (!text)
        return 1;
    if (!strncmp(text, "xsg-unsent ", 11) && strncmp(text, head, top)) {
        free(text);
        return 1;               /* another player's, or another server's: left alone until the next unlock */
    }
    sign(text, end, sig);
    if (end < top || memcmp(text + end, sig, 32) || text[n - 1] != '\n') {
        xsg_logf("[ach] %s is not as the game wrote it: thrown away\n", file);
        remove(file);
        free(text);
        return 0;
    }
    text[end] = 0;
    for (char *p = text + top, *e; (e = strchr(p, '\n')) != NULL; p = e + 1) {
        unsigned id;
        int64_t when;
        char hash[33];
        int at = 0;
        *e = 0;
        if (sscanf(p, "%u %" SCNd64 " %32s %n", &id, &when, hash, &at) == 3 && at)
            put(id, when, hash, strdup(p + at));
    }
    free(text);
    if (count)
        xsg_logf("[ach] %d unlock%s from before still to be sent\n", count, count == 1 ? "" : "s");
    return 1;
}

int xsg_ach_unsent_open(const char *path, const char *host, const char *user, const char *token)
{
    char h[sizeof head];
    unsigned char k[16];

    snprintf(h, sizeof h, "xsg-unsent 1\n%s\n%s\n", host && host[0] ? host : "retroachievements.org", user);
    digest("", 0, token, strlen(token), k);
    if (strcmp(h, head) || strcmp(path, file))
        forget();
    else if (count && !memcmp(k, key, sizeof k))
        return 1;
    snprintf(head, sizeof head, "%s", h);
    snprintf(file, sizeof file, "%s", path);
    memcpy(key, k, sizeof key);
    if (!count)
        return read_file();
    write_file();
    return 1;
}

void xsg_ach_unsent_close(void)
{
    forget();
    file[0] = head[0] = 0;
    memset(key, 0, sizeof key);
}

int xsg_ach_unsent_n(void) { return count; }
const AchUnsent *xsg_ach_unsent(int i) { return i >= 0 && i < count ? &list[i] : NULL; }

void xsg_ach_unsent_add(uint32_t id, const char *hash, char *proof)
{
    const int was = count;
    put(id, (int64_t)time(NULL), hash, proof);
    if (count != was)
        write_file();
}

int xsg_ach_unsent_drop(uint32_t id)
{
    for (int i = 0; i < count; i++)
        if (list[i].id == id) {
            free(list[i].proof);
            memmove(&list[i], &list[i + 1], (size_t)(--count - i) * sizeof list[0]);
            write_file();
            return 1;
        }
    return 0;
}
