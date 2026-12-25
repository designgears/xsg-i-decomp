/* The mouse's way over the field's floor (field_path.c, port/docs/MOUSE.md): planned once per click. */
#ifndef XSG_FIELD_PATH_H
#define XSG_FIELD_PATH_H

#ifdef __cplusplus
extern "C" {
#endif

enum { XSG_PATH_MAX = 32 };

/* From the leader to (x, z), y the height of what was clicked (her own for a spot): the points to walk through (x, z, and how
   near she turns to the next one: as far as the floor lets her cut the corner short), the last one where she stops, nearest
   to (x, z) she can come; of a longer way its first XSG_PATH_MAX (plan again from there).  0: she is there already, or nothing
   nearer is reachable.
   skip_actor / skip_unit: what was clicked (-1 none), not in her way.  blocked: something not known to the game's data
   stopped her ahead (the plan again after she got stuck), kept clear of. */
int xsg_path_plan(const void *player, float x, float y, float z, int skip_actor, int skip_unit, int blocked,
                  float (*pts)[3], int *straight);

/* Where the segment a -> b (from the camera's side) first meets the floor she walks on: 1 and *out, else 0 */
int xsg_path_hit(const void *player, const float *a, const float *b, float *out);

/* the last plan, for the tests .work/tools/path: count, then x, z */
extern float xsg_path_last[1 + 2 * XSG_PATH_MAX];

#ifdef __cplusplus
}
#endif

#endif
