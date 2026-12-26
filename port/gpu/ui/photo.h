/* Photo mode's interface (port/docs/MENU.md "Photo mode"): the panel, the free camera's controls, taking the picture.  The scene is
 * the new renderer's (engine/eg_photo.h); the game stands still while it is open (XSG_GPU_HOLD_PHOTO), and the panel's
 * "Step one frame" lets it go on by one step, unless its Game row lets it go on, at its speed or at a third of it. */
#pragma once
#include <cstdint>

#include "hud.h"

union SDL_Event;

namespace xsgui {

void PhotoInit(void* settings);         // the GpuSettings (gpu_ipc.h): the step, the party
bool PhotoReady(bool before = false);   // it can open: the new renderer has a scene (`before`: had one, the camp is over it)
bool PhotoUp();
void PhotoOpen(bool open);
void PhotoLater();                      // the camp's System page: close the camp, open when the game has closed it
void PhotoTick(double now);             // menu.cpp's, every frame: ... then
void PhotoDraw(const HudFrame& f);      // while PhotoUp and no menu is open: over everything
bool PhotoEvent(const SDL_Event& e);    // ... with the window's input
void PhotoPad(uint32_t buttons);        // ... and the gamepad's (pcui::PadInput's bits)
bool PhotoTurning();                    // the mouse turns the camera: it is held by the window
int PhotoPace();                        // the game while it is open: 0 stands still, 1 goes on, 2 at a third of its speed
void PhotoPreview(const char* s);       // the test controller's (pcui::PreviewPress): "photo", "photo take", "photo steer=...", "photo game=N"

}  // namespace xsgui
