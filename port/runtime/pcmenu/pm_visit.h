/*
 * The native PC menu: rooms where a save in the middle of a visit would come back without the people the rest of the visit
 * is about.  Such a room makes some figures in its setup only while a flag is clear, an event of the same visit sets the
 * flag, and a later event before the room can be left still plays with them; loaded there, the room is set up again without
 * them and that event plays to an empty stage (the VM's net, init_vm.c, keeps it from crashing).  The PS2 only saved at save
 * points, so it never came back there.  A quicksave or a save from the menu is refused in such a room from the moment the
 * flag is set until the room is left; the autosave then keeps the one before.  The rooms are found by
 * .work/tools/middle/noactor_scan.py and read by hand (port/docs/spec/save.md).
 * And rooms whose setup reads a flag of the visit as the way she came in: a load there clears it first (pm_visit_loaded).
 */
#ifndef XSG_PM_VISIT_H
#define XSG_PM_VISIT_H

/* Every turn of the field loop, with the scene the game is in: notes which flags were clear on entering a listed room. */
void pm_visit_tick(unsigned scene);

/* 1 if a save in this scene now would come back without the people the visit still needs. */
int pm_visit_unsafe(unsigned scene);

/* A load's flags (the save image's, before the room is set up) put right where a flag of the visit would set the room up
   as if entered another way: pos is where she will stand. */
void pm_visit_loaded(unsigned char *flags, unsigned scene, const float pos[4]);

#endif
