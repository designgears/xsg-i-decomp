/* The area map, game side (areamap.c): what the player knows of the rooms, kept in the PC saves (pm_save.c). */
#ifndef XSG_AREAMAP_H
#define XSG_AREAMAP_H

/* every field frame (minimap.c).  active / present: bit t, trigger t of the room's ground is on / is there at all */
void xsg_areamap_frame(unsigned active, unsigned present);
void xsg_areamap_store(unsigned char *trail, int size);
/* point: the loaded game's story counter */
void xsg_areamap_restore(const unsigned char *trail, int size, int point);

#endif
