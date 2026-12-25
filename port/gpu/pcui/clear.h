/* The native PC UI: nothing covers what is said.
 *
 * Subtitles and boxes of talk say where they are as they are drawn (Said).  Every overlay over the play (the goal card,
 * toasts such as "Autosaved.", achievement notices, the minimap, the radar, hold to skip, the fast-forward chip) asks
 * before it shows (Clear).  Coming up, it takes the first of its places that meets no text; with none free it waits,
 * its own clock held, and shows once the text is gone.  It never moves while it is up: text that comes over it sends
 * it away where it is, and it comes back when the text has been gone a moment (the pauses between subtitles are no
 * place to flicker in). */
#pragma once
#include "ui.h"

namespace pcui {

/* A subtitle or a box of talk drawn now, in units, with what belongs to it (a name tag, its prompts) */
void Said(const R& r);

struct Place {
    int at = 0;         // which of the spots
    float show = 1;     // how far it shows, 0..1: the overlay multiplies its opacity by this
    bool held = false;  // waiting for the text, going or coming back: the overlay's own clock does not run
};
/* The overlay `key` would stand at one of `spots` (n of them, the one it likes best first) */
Place Clear(uint64_t key, const R* spots, int n = 1);

}  // namespace pcui
