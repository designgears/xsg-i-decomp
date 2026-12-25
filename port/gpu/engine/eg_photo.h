/*
 * Photo mode in the new renderer (port/docs/ENGINE.md "Photo mode"; its interface is port/gpu/ui/photo.cpp).
 *
 * The game stands still (XSG_GPU_HOLD_PHOTO); its last step that has a scene is drawn again from a camera of the player's, as the
 * third-person camera of [display] frame_rate is (eg_time.h Way::At with an Eye): every camera that stands where the game's stands is
 * moved with it, and what lies in the world goes along.  Only what the game sent is there: what it left out because its own camera did not
 * see it stays out, and the backs of rooms nobody was to see are open.  The picture is made again only when something changes.
 */
#ifndef XSG_EG_PHOTO_H
#define XSG_EG_PHOTO_H

#include <cstdint>
#include <memory>

#include "image.hpp"

namespace Vulkan { class Device; }

namespace eg {
struct Step;
}

namespace eg::photo {

/* The player's grading: exposure in stops, contrast and saturation as factors, a vignette 0..1, a look (eg_photo.comp Look: 0 none,
   1 black and white, 2 sepia, 3 warm, 4 cool, 5 faded, 6 vivid); a depth of field: its focus in metres and how wide the blur is, 0..1 */
struct Grade {
    float exposure = 0, contrast = 1, saturation = 1, vignette = 0;
    int look = 0;
    float focus = 5, aperture = 0;
};
/* One frame's steering, in the camera's own terms: metres to its right, up and forward, up along the world; radians it turns about the
   world's up (yaw, > 0 to the right), its own right (pitch, > 0 down), its own forward (roll, > 0 its right side down); the lens' zoom is
   multiplied by `zoom` */
struct Steer {
    float right = 0, up = 0, forward = 0, rise = 0;
    float yaw = 0, pitch = 0, roll = 0, zoom = 1;
};

/* ---- the interface's (ui/photo.cpp), main thread */
bool Ready(bool before = false);   /* there is a scene to be photographed: the new renderer draws it, and nothing large is missing;
                                     * `before`: there was one, the camp is over it now */
void Open(bool on);
bool Up();
bool Free();                /* the camera can be moved (false: one the scene's camera cannot be taken apart into) */
void Move(const Steer& s);
void Reset();               /* the game's camera again, its lens, no roll */
void Set(const Grade& g);
Grade Graded();             /* as it is now (the focus starts where the party leader stands) */
float Zoom();               /* the lens against the game's: > 1 narrower */
float Roll();               /* radians, against the world's up */
void SetZoom(float z);
void SetRoll(float r);
void Hide(bool party);      /* leave the party out (GpuSettings.photo_party) */
void Enlarge(int k);        /* the pictures are made k times the window's size (1 or 2) */
bool Made(int k);           /* the picture now is k times it, as the last change asked */

/* ---- eg_scene.cpp, under its lock */
void Init(Vulkan::Device& dev, const void* shm);
void Came(const std::shared_ptr<Step>& s);      /* a step is complete */
const Vulkan::ImageHandle& Image();             /* main thread: made again when something changed; null: nothing yet */
Vulkan::ImageHandle Shown();                    /* the same for the frame-rate thread, as it is */

}  // namespace eg::photo

#endif
