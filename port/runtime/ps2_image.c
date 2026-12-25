/* The original program's PS2 addresses in the port (port/docs/DATA.md, "PS2 addresses kept as numbers").
 *
 * xsg_ps2addr_fix: words of main's data that hold a pointer as a plain number.  splat names one label per
 * object, so a pointer to a string in the middle of a carved block of strings stayed a number, and
 * gen_host_data.py could not relocate it.  On the host such a word pointed at the copy of the program that
 * xsg_load_main_image leaves at the PS2 addresses: the right bytes as long as nobody writes there, but not the
 * port's own data.  port/tools/ps2addr_scan.py lists every such word; these are the ones the code reads as
 * pointers.  Each is checked against the disc's value before it is set, so a moved label shows in the log
 * instead of a wrong pointer.
 *
 * xsg_ps2_guard_init: [debug] ps2_guard = 1 protects that copy (main's text and data read-only, its bss and the
 * overlays' place not at all), so a stray PS2 address the game still uses writes a "[ps2 guard]" line with the
 * function (port/x32/host/host_guard.c).  The 64-bit game on Linux only. */
#include <stdint.h>
#include <string.h>

#include "xsg_rt.h"
#include "xsg_settings.h"
#if defined(X32_WORLD)
#include "../x32/host/x32abi.h"
#endif

extern char debugBasePath[], D_004C1C60[];   /* script.c SCRIPT_load_DBG: the debug script folder */
extern char D_004DAA28[], D_004C3EA0[];      /* file.c MenuFileInfo: the save list's texts */
extern char D_004DAA38[], D_004C4418[];      /* file.c MenuFileInfo: the "finished" texts */
extern char D_004DB138[], D_004C7650[];      /* menu_shop.c, pcmenu/pm_shop.c: the makers of the AG and VX series */
extern char data_15[], D_004C2A60[], D_004C2A50[];   /* endou_test.c: a test screen's two texts */
extern char D_004C4ED0[], D_004C4E70[];      /* menu_item.c: the item page's labels */
extern char D_004DAAC8[];                    /* menu_item.c: the item page's help lines */
extern char D_004DB278[], D_004C7CD0[];      /* menu_ether.c: the Ether page's character help */

static const struct {
    char *word;
    uint32_t ps2;   /* the value on the disc */
    char *to;
} fixes[] = {
    {debugBasePath, 0x004C1D30, D_004C1C60 + 0xd0},
    {D_004DAA28, 0x004C3EB0, D_004C3EA0 + 0x10},
    {D_004DAA28 + 4, 0x004C3ED0, D_004C3EA0 + 0x30},
    {D_004DAA38, 0x004C4428, D_004C4418 + 0x10},
    {D_004DAA38 + 4, 0x004C4450, D_004C4418 + 0x38},
    {D_004DB138, 0x004C7670, D_004C7650 + 0x20},
    {D_004DB138 + 4, 0x004C7698, D_004C7650 + 0x48},
    {data_15, 0x004C2A60, D_004C2A60},
    {data_15 + 4, 0x004C2A50, D_004C2A50},
    {D_004C4ED0, 0x004C4E80, D_004C4E70 + 0x10},
    {D_004C4ED0 + 4, 0x004C4E98, D_004C4E70 + 0x28},
    {D_004C4ED0 + 8, 0x004C4EA8, D_004C4E70 + 0x38},
    {D_004C4ED0 + 12, 0x004C4EC0, D_004C4E70 + 0x50},
    {D_004DAAC8, 0x004C4EE8, D_004C4ED0 + 0x18},
    {D_004DAAC8 + 4, 0x004C4F08, D_004C4ED0 + 0x38},
    {D_004DB278 + 4, 0x004C7CE8, D_004C7CD0 + 0x18},
};

void xsg_ps2addr_fix(void)
{
    for (unsigned i = 0; i < sizeof fixes / sizeof fixes[0]; i++) {
        uint32_t v;
        memcpy(&v, fixes[i].word, 4);
        if (v != fixes[i].ps2) {
            xsg_logf("[data] PS2 address word %u holds 0x%08x, not 0x%08x: left as it is\n", i, v, fixes[i].ps2);
            continue;
        }
        v = (uint32_t)(uintptr_t)fixes[i].to;
        memcpy(fixes[i].word, &v, 4);
    }
}

void xsg_ps2_guard_init(void)
{
    const char *on = xsg_cfg("debug.ps2_guard");
    if (!on || *on != '1')
        return;
#if defined(X32_WORLD)
    if (!x32h_ps2_guard(0x00200000, 0x004DD000, 1) && !x32h_ps2_guard(0x004DD000, 0x0099E000, 0) &&
        !x32h_ps2_guard(0x009FF000, 0x00A5C000, 0)) {
        xsg_logf("[ps2 guard] main's PS2 image read-only, its bss and the overlays' place closed\n");
        return;
    }
#endif
    xsg_logf("[ps2 guard] not available in this build (the 64-bit game on Linux only)\n");
}
