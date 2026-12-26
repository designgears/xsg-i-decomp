/* The fight's areas for its units' models and motion packs, larger than the PS2's (battle_room.c). */
#ifndef XSG_BATTLE_ROOM_H
#define XSG_BATTLE_ROOM_H

#define XSG_BATTLE_MDL_AREA 0x280000u   /* a unit's model, its weapons from the top */
#define XSG_BATTLE_MOT_AREA 0x100000u   /* a unit's motion pack, its weapons' motions from the top */
#define XSG_BATTLE_SHARED_AREA 0x40000u /* the party's third weapon; the motion all share (the disc's largest: 0x2c800, 0xc800) */

/* The area's address: 0..5 the units' (the party's, then the enemies'), 6 the party's third weapon (model) or the
 * motion shared by all (motion). */
unsigned xsg_battle_mdl_area(int i);
unsigned xsg_battle_mot_area(int i);

/* A file of `what` at [lo, lo + bytes) that does not fit [area, area + area_bytes) is logged. */
void xsg_battle_room_check(const char *what, const char *name, unsigned lo, unsigned bytes, unsigned area,
                           unsigned area_bytes);

#endif
