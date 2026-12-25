/*
 * The programs s_aUcodeTbl can start (nml_packet_add.c add_exec_prog), by microcode set.
 */
#include "eg_program.h"

namespace eg {
namespace {

/* Set 2's twelve, each followed by its two stubs for the front and the back; the last entry only ends the table */
struct Skin { uint32_t at; int group, variant; };
constexpr Skin kSkins[] = {
    {0x05b0, 0, 0}, {0x08e0, 0, 1}, {0x0d60, 0, 2}, {0x1228, 0, 3}, {0x1790, 1, 0}, {0x1a88, 1, 1}, {0x1ec0, 1, 2}, {0x2338, 1, 3},
    {0x2850, 2, 0}, {0x2be8, 3, 1}, {0x3058, 3, 2}, {0x3510, 3, 3}, {0x3a68, 0, 0},
};

struct Entry { uint32_t family, at; Program p; };
constexpr Entry kEntries[] = {
    /* 0: rooms */
    {0, 0x0bd8, {kStrip, 5, 0, 0, 0}}, {0, 0x0f90, {kStrip, 5, 0, 1, 0}}, {0, 0x12d8, {kStrip, 5, 0, 2, 0}},
    {0, 0x1418, {kLit, 4, 0, 0, 0}}, {0, 0x1648, {kLit, 4, 0, 1, 0}}, {0, 0x16a0, {kLit, 4, 0, 2, 0}},
    {0, 0x16f8, {kLit, 4, 1, 0, 0}}, {0, 0x1a58, {kLit, 4, 1, 1, 0}}, {0, 0x1ab0, {kLit, 4, 1, 2, 0}},
    {0, 0x1b08, {kLit, 4, 2, 0, 0}}, {0, 0x1eb0, {kLit, 4, 2, 1, 0}}, {0, 0x1f08, {kLit, 4, 2, 2, 0}},
    {0, 0x1f60, {kLit, 4, 3, 0, 0}}, {0, 0x23a8, {kLit, 4, 3, 1, 0}}, {0, 0x2400, {kLit, 4, 3, 2, 0}},
    /* 1: figures as seen from a light, into the picture of their shadow */
    {1, 0x06f0, {kSkin, 0, 0, 0, kScreen | kFlat}}, {1, 0x08b0, {kSkin, 1, 0, 0, kScreen}}, {1, 0x0ab8, {kSkin, 2, 0, 0, kScreen}},
    {1, 0x0d68, {kLit, 4, 0, 0, kScreen}},
    /* 3: that picture, or another, thrown onto the room */
    {3, 0x08a8, {kSkin, 0, 0, 0, kProjected}}, {3, 0x0bb8, {kSkin, 1, 0, 0, kProjected}}, {3, 0x0e78, {kSkin, 2, 0, 0, kProjected}},
    {3, 0x11e8, {kStrip, 5, 0, 0, kProjected | kPalette}}, {3, 0x1498, {kStrip, 5, 0, 0, kProjected | kPalette | kShadow}},
    {3, 0x1838, {kLit, 4, 0, 0, kProjected}},
    /* 4: rooms with point lights.  The fronts and backs of the shining ones (0x2070 and on) as those of set 0: no scene has shown them */
    {4, 0x0ca0, {kStrip, 5, 0, 0, kPoints | kPalette}}, {4, 0x0ee0, {kStrip, 5, 0, 1, kPoints | kPalette}}, {4, 0x1128, {kStrip, 5, 0, 2, kPoints | kPalette}},
    {4, 0x1170, {kLit, 4, 0, 0, kPoints | kSet4}}, {4, 0x13b8, {kLit, 4, 1, 0, kPoints | kSet4}}, {4, 0x1718, {kLit, 4, 2, 0, kPoints | kSet4}},
    {4, 0x1ae0, {kLit, 4, 3, 0, kPoints | kSet4}}, {4, 0x1f48, {kLit, 4, 0, 1, kPoints | kSet4}}, {4, 0x2070, {kLit, 4, 1, 1, kPoints | kSet4}},
    {4, 0x2198, {kLit, 4, 2, 1, kPoints | kSet4}}, {4, 0x2438, {kLit, 4, 3, 1, kPoints | kSet4}}, {4, 0x2620, {kLit, 4, 0, 2, kPoints | kSet4}},
    /* 6: a figure pressed onto the floor */
    {6, 0x06f0, {kSkin, 0, 0, 0, kFlat}}, {6, 0x08f8, {kSkin, 1, 0, 0, kFlat}}, {6, 0x0a98, {kSkin, 2, 0, 0, kFlat}}, {6, 0x0c80, {kLit, 4, 0, 0, kFlat}},
};

}  // namespace

bool Find(uint32_t family, uint32_t entry, Program* o) {
    if (family == 2 || family == 5) {
        /* Set 5 is set 2 with a subroutine of 0x148 bytes before the programs and 0x20 more in each */
        const uint32_t before = family == 5 ? 0x148 : 0, more = family == 5 ? 0x20 : 0;
        for (uint32_t i = 0; i + 1 < sizeof kSkins / sizeof *kSkins; ++i) {
            const uint32_t at = kSkins[i].at + before + more * i, next = kSkins[i + 1].at + before + more * (i + 1);
            const int face = entry == next - 0x70 ? 1 : entry == next - 0x38 ? 2 : 0;
            if (entry != at && !face) continue;
            *o = {kSkin, kSkins[i].group, kSkins[i].variant, face, family == 5 ? int(kPoints) : 0};
            return true;
        }
        return false;
    }
    for (const Entry& e : kEntries)
        if (e.family == family && e.at == entry) {
            *o = e.p;
            return true;
        }
    return false;
}

}  // namespace eg
