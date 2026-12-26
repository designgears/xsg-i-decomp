/* The area map, game side (areamap.c): what the player knows of the rooms, kept in the PC saves (pm_save.c). */
#ifndef XSG_AREAMAP_H
#define XSG_AREAMAP_H

/* every field frame (minimap.c).  active / present: bit t, trigger t of the room's ground is on / is there at all */
void xsg_areamap_frame(unsigned active, unsigned present);
void xsg_areamap_store(unsigned char *trail, int size);
/* point: the loaded game's story counter */
void xsg_areamap_restore(const unsigned char *trail, int size, int point);
/* the doors a script keeps shut for now (AREA_WHY_STORY), in a field of their own (PmSaveFile.trail_story); after restore */
void xsg_areamap_store_story(unsigned char *bits, int size);
void xsg_areamap_restore_story(const unsigned char *bits, int size);
/* minimap.c: talk (Chr.talkto's handler) opens this scene's shop; talk 0: the scene has somebody who does */
int xsg_areamap_keeper(const char *talk);
/* minimap.c: a door that only scripts open stands shut within reach of x, z (the room's own units): its unit's serial, -1 none */
int xsg_minimap_held_door(float x, float z, float reach);

#endif
