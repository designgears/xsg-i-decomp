/* fuzz_settings.cpp's half in C: the game's reader of settings.ini (runtime/settings.c), every setting asked for. */
#include "../../runtime/settings.c"

void xsg_logf(const char *fmt, ...)
{
    (void)fmt;
}
unsigned xsg_gpu_wide_w(void) { return 0; }
unsigned xsg_scene_shape(void) { return 0; }

/* Reads path as the game does when the menu has saved it; how many settings it took */
int fz_game_settings(const char *path)
{
    (void)xsg_cfg_path();   /* (the first read, at the start, comes from XSG_CONFIG: the same file) */
    snprintf(g_path, sizeof g_path, "%s", path);
    /* The game keeps the old strings for other threads; here nobody holds one */
    for (int i = 0; i < N_ENTRIES; i++) {
        free(g_val[i]);
        g_val[i] = NULL;
    }
    read_file();
    long sum = 0;
    for (int i = 0; i < N_ENTRIES; i++) {
        const char *v = xsg_cfg(kTable[i].key);
        sum += v ? (long)strlen(v) : 0;
        sum += xsg_cfg_int(kTable[i].key, 0) + xsg_cfg_on(kTable[i].key);
    }
    say_odd();
    return g_read + (sum == -1);
}
