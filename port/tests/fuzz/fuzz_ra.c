/* Damaged RetroAchievements answers through the rcheevos client, as the game drives it (achievements.c): a login, the
   set for the disc's hash with achievements, leaderboards and rich presence, the session's unlocks, unlocks awarded,
   and frames over memory that changes at random.  The set's MemAddr scripts are run, so a broken trigger from the
   server is run too.  Then the progress kept in a save (SAVE.rach), damaged, is put back as the game does it
   (ach_progress.c); half of the damaged ones get their DONE chunk and MD5 made right again, as a file written by
   hand would have, so that rcheevos's readers see them.  Usage: fuzz_ra SEED SECONDS. */
#include "hurt.h"
#include "ach_progress.h"
#include "md5.h"
#include "rc_client.h"
#include <stdint.h>
#include <time.h>

static const char *const LOGIN =
    "{\"Success\":true,\"User\":\"Player\",\"DisplayName\":\"Shown Name\",\"Token\":\"abcdefghij0123456789\","
    "\"Score\":1234,\"SoftcoreScore\":567,\"Messages\":2,\"AvatarUrl\":\"https://example.invalid/UserPic/Player.png\"}";

static const char *const SETS =
    "{\"Success\":true,\"GameId\":4242,\"Title\":\"A Game\",\"ConsoleId\":21,"
    "\"ImageIconUrl\":\"https://example.invalid/Images/000001.png\",\"RichPresenceGameId\":4242,"
    "\"RichPresencePatch\":\"Lookup:Place\\n0x0=Home\\n1=Ship\\n2-9=Away\\n\\nFormat:Num\\nFormatType=VALUE\\n\\n"
    "Display:\\n?0xH0010=1?In @Place(0xH0011) with @Num(0xX0020) gold\\nPlaying\\n\","
    "\"Sets\":[{\"AchievementSetId\":1,\"GameId\":4242,\"Title\":\"A Game\",\"Type\":\"core\","
    "\"ImageIconUrl\":\"https://example.invalid/Images/000001.png\",\"Achievements\":["
    "{\"ID\":101,\"Title\":\"First\",\"Description\":\"A byte is one\",\"Flags\":3,\"Points\":5,"
    "\"MemAddr\":\"0xH0001=1_0xX0004>d0xX0004\",\"Author\":\"a\",\"BadgeName\":\"00001\",\"Created\":1,\"Modified\":2,"
    "\"Type\":\"progression\",\"Rarity\":50.0,\"RarityHardcore\":10.0,"
    "\"BadgeURL\":\"https://example.invalid/Badge/00001.png\",\"BadgeLockedURL\":\"https://example.invalid/Badge/00001_lock.png\"},"
    "{\"ID\":102,\"Title\":\"Counted\",\"Description\":\"Measured\",\"Flags\":3,\"Points\":10,"
    "\"MemAddr\":\"M:0xH0008>=d0xH0008.10._R:0xH0009=255_P:0xH000a=7\",\"Author\":\"a\",\"BadgeName\":\"00002\","
    "\"Created\":1,\"Modified\":2,\"Type\":\"\"},"
    "{\"ID\":103,\"Title\":\"Pointers\",\"Description\":\"Chained\",\"Flags\":3,\"Points\":25,"
    "\"MemAddr\":\"I:0xX0010_I:0xH0002_0xH0003=4S0xL0005=1S0xU0005=2_A:0xK0006_0xH0007=8\",\"Author\":\"a\","
    "\"BadgeName\":\"00003\",\"Created\":1,\"Modified\":2,\"Type\":\"win_condition\"},"
    "{\"ID\":104,\"Title\":\"Floats\",\"Description\":\"fF and BCD\",\"Flags\":5,\"Points\":1,"
    "\"MemAddr\":\"fF0040>f1.5_b0x0044=0x12_0xM0045=1_0xO0045=0_T:0xH0046=1.3.\",\"Author\":\"a\","
    "\"BadgeName\":\"00004\",\"Created\":1,\"Modified\":2,\"Type\":\"missable\"}],"
    "\"Leaderboards\":[{\"ID\":201,\"Title\":\"Fast\",\"Description\":\"Time\",\"Format\":\"FRAMES\","
    "\"Mem\":\"STA:0xH0030=1::CAN:0xH0031=1::SUB:0xH0032=1::VAL:0xX0034*2\",\"LowerIsBetter\":true,\"Hidden\":false},"
    "{\"ID\":202,\"Title\":\"Gold\",\"Description\":\"Most\",\"Format\":\"SCORE\","
    "\"Mem\":\"STA:0xH0038=1::CAN:0=1::SUB:0xH0039=1::VAL:M:0xX003c\",\"LowerIsBetter\":false,\"Hidden\":true}]}]}";

static const char *const SESSION =
    "{\"Success\":true,\"Unlocks\":[{\"ID\":101,\"When\":1700000000}],\"HardcoreUnlocks\":[],\"ServerNow\":1700000100}";

static const char *const AWARD =
    "{\"Success\":true,\"Score\":1239,\"SoftcoreScore\":572,\"AchievementID\":102,\"AchievementsRemaining\":2}";

static const char *const PLAIN = "{\"Success\":true}";

static unsigned char mem[0x100];      /* the console's memory as the scripts see it: a few bytes, changed each frame */
static unsigned char body[1 << 14];
static long answers, frames, loaded, restored;

/* The answer for a request, damaged half of the time; sometimes none at all, or an error status */
static void RC_CCONV server(const rc_api_request_t *q, rc_client_server_callback_t cb, void *data, rc_client_t *c)
{
    (void)c;
    const char *p = q->post_data ? q->post_data : "";
    const char *good = !strncmp(p, "r=login2", 8)             ? LOGIN
                       : !strncmp(p, "r=achievementsets", 17) ? SETS
                       : !strncmp(p, "r=startsession", 14)    ? SESSION
                       : !strncmp(p, "r=awardachievement", 18) ? AWARD
                                                                : PLAIN;
    size_t n = strlen(good);
    memcpy(body, good, n);
    if (rand() % 2)   /* (a set loads only after three answers came through: not all are damaged) */
        n = fz_hurt(body, n, sizeof body, n);
    rc_api_server_response_t r;
    memset(&r, 0, sizeof r);
    r.body = (const char *)body;
    r.body_length = n;
    static const int codes[] = {200, 200, 200, 200, 200, 200, 200, 401, 404, 429, 500, 0, RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR};
    r.http_status_code = codes[rand() % 13];
    answers++;
    cb(&r, data);
}

static uint32_t RC_CCONV peek(uint32_t a, uint8_t *b, uint32_t n, rc_client_t *c)
{
    (void)c;
    if (a >= sizeof mem || n > sizeof mem - a)
        return 0;
    memcpy(b, mem + a, n);
    return n;
}

static void RC_CCONV done(int result, const char *error, rc_client_t *c, void *ud)
{
    (void)error, (void)c, (void)ud;
    if (result == RC_OK && ud)
        loaded++;
}

static void RC_CCONV event(const rc_client_event_t *e, rc_client_t *c)
{
    (void)c;
    /* the game copies these strings for its notices (achievements.c, event) */
    if (e->achievement && (!e->achievement->title || !e->achievement->description))
        abort();
}

static void look(rc_client_t *c)
{
    char text[256];
    rc_client_user_game_summary_t sum;
    rc_client_get_user_game_summary(c, &sum);
    if (rc_client_has_rich_presence(c))
        rc_client_get_rich_presence_message(c, text, sizeof text);
    rc_client_achievement_list_t *l =
        rc_client_create_achievement_list(c, RC_CLIENT_ACHIEVEMENT_CATEGORY_CORE, RC_CLIENT_ACHIEVEMENT_LIST_GROUPING_LOCK_STATE);
    for (uint32_t b = 0; l && b < l->num_buckets; b++)
        for (uint32_t i = 0; i < l->buckets[b].num_achievements; i++) {
            const rc_client_achievement_t *a = l->buckets[b].achievements[i];
            snprintf(text, sizeof text, "%s %s %s", a->title ? a->title : "", a->description ? a->description : "",
                     a->measured_progress);
            rc_client_achievement_get_image_url(a, RC_CLIENT_ACHIEVEMENT_STATE_ACTIVE, text, sizeof text);
        }
    if (l)
        rc_client_destroy_achievement_list(l);
    rc_client_leaderboard_list_t *lb = rc_client_create_leaderboard_list(c, RC_CLIENT_LEADERBOARD_LIST_GROUPING_NONE);
    if (lb)
        rc_client_destroy_leaderboard_list(lb);
}

static void play(rc_client_t *c, int n)
{
    while (n--) {
        for (int k = 1 + rand() % 8; k--;)
            mem[rand() % sizeof mem] = (unsigned char)(rand() % 3 ? rand() % 4 : rand());
        rc_client_do_frame(c);
        frames++;
        if (rand() % 16 == 0)
            rc_client_idle(c);
    }
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: fuzz_ra SEED SECONDS\n");
        return 2;
    }
    const unsigned seed = (unsigned)strtoul(argv[1], NULL, 10);
    const time_t end = time(NULL) + atol(argv[2]);
    srand(seed);
    long runs = 0;
    while (time(NULL) < end) {
        rc_client_t *c = rc_client_create(peek, server);
        if (!c)
            return 1;
        rc_client_set_hardcore_enabled(c, 0);   /* as the game: casual only */
        rc_client_set_unofficial_enabled(c, 0);
        rc_client_set_encore_mode_enabled(c, 0);
        rc_client_set_event_handler(c, event);
        memset(mem, 0, sizeof mem);
        rc_client_begin_login_with_token(c, "Player", "abcdefghij0123456789", done, NULL);
        rc_client_begin_load_game(c, "0123456789abcdef0123456789abcdef", done, c);
        play(c, 20 + rand() % 200);
        look(c);
        /* the progress a save keeps, damaged, put back as at a load */
        const size_t n = rc_client_progress_size(c);
        unsigned char *b = n ? (unsigned char *)malloc(n + 64) : NULL;
        if (b && rc_client_serialize_progress_sized(c, b, n) == RC_OK) {
            const size_t m = rand() % 4 ? fz_hurt(b, n, n + 64, n) : n;
            if (m >= 28 && rand() % 2) {
                static const unsigned char done[8] = {'D', 'O', 'N', 'E', 16, 0, 0, 0};
                md5_state_t st;
                memcpy(b + m - 24, done, 8);
                md5_init(&st);
                md5_append(&st, b, (int)(m - 16));
                md5_finish(&st, b + m - 16);
            }
            if (xsg_ach_progress_put(c, b, m) == RC_OK)
                restored++;
            play(c, 30);
            look(c);
        }
        free(b);
        if (rand() % 4 == 0) {
            rc_client_reset(c);
            play(c, 10);
        }
        rc_client_destroy(c);
        runs++;
    }
    printf("achievements: seed %u, %ld clients, %ld answers (%ld sets loaded), %ld frames, %ld progress put back: no fault\n",
           seed, runs, answers, loaded, frames, restored);
    return 0;
}
