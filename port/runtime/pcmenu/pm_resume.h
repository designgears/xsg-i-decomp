/*
 * The native PC menu: after loading a save made away from a save point at the exact place, a look at that place once the
 * room is set up.  A save keeps no boxes the Vaporizer broke, no lift where it was, no plank that moved: the room comes back
 * as its flags make it, and the place can now be inside a box (every step is taken back: stuck for good), in the air above
 * a lift that is down, or on the floor of another storey.  Then she is put on the nearest free floor of her storey she can
 * walk away from, else where she came into the room, with one line on the screen.  A place that is fine is never touched;
 * saves made at save points (the PS2's) are not looked at.  See port/docs/spec/save.md.
 */
#ifndef XSG_PM_RESUME_H
#define XSG_PM_RESUME_H

/* From the load (pm_save.c apply): the scene and place of an exact load of a field save, and where she came into the room
   (entry_valid 0: not known). */
void pm_resume_arm(unsigned scene, const float pos[4], int entry_valid, const float entry_pos[4], const float entry_rot[4]);

/* Every turn of the field loop: 1 when she was moved, with the line to show in msg. */
int pm_resume_tick(char *msg, int size);

#endif
