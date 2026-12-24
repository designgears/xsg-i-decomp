/* The player's own buttons over a minigame's pictures: hud_marks.c.  Places are in the 4:3 picture, 1440 x 1080. */
#pragma once
#include "hud_shared.h"

/* Buttons in a text: drawn as the key or the gamepad's button bound to them */
#define XSG_K_CIRCLE   "\xee\x80\x81"
#define XSG_K_CROSS    "\xee\x80\x82"
#define XSG_K_SQUARE   "\xee\x80\x83"
#define XSG_K_TRIANGLE "\xee\x80\x84"
#define XSG_K_L1       "\xee\x80\x85"
#define XSG_K_R1       "\xee\x80\x86"
#define XSG_K_L2       "\xee\x80\x87"
#define XSG_K_R2       "\xee\x80\x88"
#define XSG_K_START    "\xee\x80\x89"
#define XSG_K_SELECT   "\xee\x80\x8a"
#define XSG_K_UP       "\xee\x80\x8b"
#define XSG_K_DOWN     "\xee\x80\x8c"
#define XSG_K_LEFT     "\xee\x80\x8d"
#define XSG_K_RIGHT    "\xee\x80\x8e"
#define XSG_K_DPAD     "\xee\x80\x8f"

void xsg_marks_begin(float light);
void xsg_marks_two(void);      /* two play: one gamepad is the second player's */
void xsg_marks_wide(void);     /* the scene fills the window: what the buttons do stands in the middle of its lower edge */
void xsg_mark_key(int x, int y, int w, int h, unsigned button, int grow);
void xsg_marks_ground(int grey);   /* for the keys from here on: the art's own grey (0: the dark green of Xenocard's) */
void xsg_mark_text(int x, int y, int w, int h, int ground, const char *text);
void xsg_mark_panel(int x, int y, int w, int h, const char *title);
void xsg_mark_line(int x, int y, int w, int tab, const char *text);
void xsg_mark_foot(const char *text, unsigned button);
void xsg_marks_end(void);
int xsg_ui_modern(void);
int xsg_pm_title_asked(void);   /* pcmenu/pm_system.c: "Quit to title" waits for the minigame to end */
