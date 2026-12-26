/*
 * The crash report and what the player sees when the game stops (port/docs/X32.md, Crash reports).
 *
 * The fault handlers (host_main.c on_fault, win32/platform_win32.c on_exception) call xsg_crash_begin, write their machine's
 * part (the registers, the stack) to the fds it gives, and xsg_crash_end: the report goes to a file of its own in the data
 * folder (crashes/), the same lines into the log, and xsg-gpu shows the player that the game stopped, the newest save and
 * where the report is, until the player closes it.  The rest is noted beforehand, outside any handler: the rooms and
 * scenes of late, the story's point, the newest save, the log's last lines.
 */
#ifndef XSG_CRASH_H
#define XSG_CRASH_H

#ifdef __cplusplus
extern "C" {
#endif

/* After settings.ini is read: where reports go */
void xsg_crash_init(void);
/* From the handler.  Writes the report's head (what, when, where in the game) to the log and to the report, and gives
   their fds in fds[0..1] (-1 where there is none); returns how many of them there are. */
int xsg_crash_begin(int sig, unsigned long addr, int fds[2]);
/* Writes the log's last lines into the report, closes it, says where it is, and shows the player; returns when xsg-gpu
   has ended (or when there is none to show it). */
void xsg_crash_end(int sig, int fds[2]);
/* write(2) to each fd */
void xsg_crash_put(const int fds[2], const char *s, int n);
/* The game stops without a fault (its renderer cannot start or come back, gpu_client.cpp Stop): the same report, its
   first line WHY.  Its path, or null when none could be written (or a fault's report was already begun). */
const char *xsg_crash_stop(const char *why);
/* The game's own thread hangs (gpu_client.cpp, the watch): the report, its first line WHY, and the crash screen, as for a
   fault; from another thread.  Returns when xsg-gpu has ended. */
void xsg_crash_hang(const char *why);

/* Notes, outside the handler */
void xsg_crash_room(unsigned vblank, const char *scene, const char *map);   /* rooms.c: a new scene or map */
void xsg_crash_save(int kind, long long when, const char *name, const char *place);   /* pm_save.c: the newest save */
void xsg_crash_log(const char *s, int n);   /* host_main.c xsg_logf: what was logged */
/* achievements.c: the RetroAchievements account's name, which reports write as "(account)" (null: none); _shown, after the
   login, the name the site shows, when it is another */
void xsg_crash_account(const char *name);
void xsg_crash_account_shown(const char *name);
/* [debug] game_crash = V: a fault in the game's loop at vblank V, to try all of this */
void xsg_crash_planted(void);

#ifdef __cplusplus
}
#endif

#endif
