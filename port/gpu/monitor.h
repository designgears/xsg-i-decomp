/*
 * [display] monitor: the display the game opens on, by its name, and goes to when the setting changes; "last" (the default) the one it
 * was on (display.monitor_last, kept by the game).  A display that is gone: the one it was on, else where the system puts the window.
 * Windows, the Mac and X11 place the window; Wayland lets no program place a window, only ask for full screen on a display, so there the
 * window's display is followed in full screen alone, and a window goes where the compositor puts it.  (port/docs/MENU.md)
 */
#ifndef XSG_GPU_MONITOR_H
#define XSG_GPU_MONITOR_H

#include <string>
#include <vector>

struct SDL_Window;

namespace xsgmonitor {

/* The displays now, as the setting names them: the system's names, a second display of the same name with " 2" after it.  Any thread */
std::vector<std::string> Names();
/* Wayland: a window cannot be placed (the help of the setting says so) */
bool Wayland();

/* The SDL thread.  The displays came or went: Names() anew */
void Refresh();
/* The window onto the display wanted (at the start, before it goes full screen; when display.monitor changes; when a display comes
   or goes).  false: none is wanted, it may go where the system puts it */
bool Place(SDL_Window* win);
/* display.monitor is no longer what Place went by */
bool Changed();
/* The window is on another display now: remembered as the one it was on */
void Moved(SDL_Window* win);

}  // namespace xsgmonitor

#endif
