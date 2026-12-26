/*
 * A value from settings.ini against the `values` of its row in xsg_settings_table.h, for both readers (settings.c, the
 * game; menu/cfg.cpp, xsg-gpu).  A typo, a value an older version wrote or one a newer version knows and this one does
 * not must not stop the game or leave it without a picture (an unknown [renderer] gs ran it with none): such a value
 * counts as the default, a number out of its range as the nearest end.  The file keeps what it says, for the version
 * that wrote it.  port/docs/MENU.md, "When settings.ini is wrong".
 */
#ifndef XSG_SETTINGS_CHECK_H
#define XSG_SETTINGS_CHECK_H

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

/* The value to use for `v`: v itself, the table's spelling or a clamped number written into out (n bytes), or def.
   *why (may be NULL) is set to 1 when v was not taken as it is, for a log line. */
static inline const char *xsg_cfg_check(const char *key, const char *values, const char *def, const char *v, char *out,
                                        size_t n, int *why)
{
    if (why)
        *why = 0;
    if (!v || !*v || !values || !*values || !strncmp(key, "debug.", 6))   /* (the test tools' switches stay as they are) */
        return v;
    const char *dots = strstr(values, "..");
    if (dots && !strchr(values, '|')) {   /* "lo..hi" */
        char *e;
        long x = strtol(v, &e, 10);
        while (*e == ' ')
            e++;
        if (e == v || *e) {
            if (why)
                *why = 1;
            return def;
        }
        const long lo = strtol(values, NULL, 10), hi = strtol(dots + 2, NULL, 10);
        if (x >= lo && x <= hi)
            return v;
        snprintf(out, n, "%ld", x < lo ? lo : hi);
        if (why)
            *why = 1;
        return out;
    }
    /* "a|b|c": one of them, in any case; 0|1 also as on/off, true/false, yes/no; a whole number between the smallest and the
       largest number of the list ("100" for a frame rate of 60|120|144) */
    char *e;
    const long x = strtol(v, &e, 10);
    const int num = e != v && !*e;
    long lo = 0, hi = -1;
    int nums = 0;
    for (const char *t = values; *t;) {
        const char *bar = strchr(t, '|');
        const size_t len = bar ? (size_t)(bar - t) : strlen(t);
        if (strlen(v) == len && !strncasecmp(v, t, len)) {
            if (!strncmp(v, t, len))
                return v;
            snprintf(out, n, "%.*s", (int)len, t);
            return out;
        }
        char *te;
        const long tx = strtol(t, &te, 10);
        if (te == t + len && len) {
            lo = nums++ ? (tx < lo ? tx : lo) : tx;
            hi = nums > 1 ? (tx > hi ? tx : hi) : tx;
        }
        t += len + (bar != NULL);
    }
    if (!strcmp(values, "0|1")) {
        static const char *const yes[] = {"on", "true", "yes"}, *const no[] = {"off", "false", "no"};
        for (int i = 0; i < 3; i++) {
            if (!strcasecmp(v, yes[i]))
                return "1";
            if (!strcasecmp(v, no[i]))
                return "0";
        }
    }
    if (num && nums > 2 && x > lo && x < hi)
        return v;
    if (why)
        *why = 1;
    return def;
}

#endif
