/* The room's music that a scene goes on with, kept by name for the scene autosave (spec/save.md, Scene autosave). */
#ifndef PM_SCENE_MUSIC_H
#define PM_SCENE_MUSIC_H

#include "pm_save.h"

/* src/main/res_get_path.c, as a room's resources are read */
void xsg_scene_music_bank(const char *name);        /* loadse: the sound bank of its sequences ("": none) */
void xsg_scene_music_seq(int channel, const char *name);    /* loadsmd: the sequence sent to this channel */

void pm_scene_music_keep(PmSaveMusic *m);   /* what plays now, by name (zero: nothing it can name) */
void pm_scene_music_log(unsigned scene);    /* [debug] scene_probe: what plays, a moment into a scene */
void pm_scene_music_later(const PmSaveMusic *m);    /* a load: play it once the scene is jumped to */
int pm_scene_music_again(void);             /* the scene is jumped to (runtime.c jump_sub): 1 if music was put back */

#endif
