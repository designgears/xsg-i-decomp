/*
 * The enemy book's turning pictures (port/docs/spec/book.md): in a fight, while the party chooses, an enemy the book has no picture of yet is
 * drawn from its own parts once, from kSides sides around it, into a sheet in the cache folder; the Progress page shows it
 * (pcui/page_book.cpp).  Nothing is drawn unless a fight asks; a capture takes a few frames: all sides small in one (they find its size), all
 * large in another, the writing on a thread of its own.
 */
#ifndef XSG_EG_BOOK_H
#define XSG_EG_BOOK_H

#include <cstdint>
#include <string>

#include "../../runtime/hud_shared.h"

namespace Vulkan { class Device; }

namespace eg {

void InitBook(Vulkan::Device& dev);

namespace book {

/* The sheet: kSides pictures, kRow to a row, the first one from where the fight's camera stood, each next one turned 360 / kSides degrees
   on; RGBA, transparent around the enemy.  A picture is as wide and high as the enemy needs, about kArea pixels: the sheet's size gives it
   (its width / kRow, its height / kRows).  (Sheets of earlier builds have cells of 384 x 384.) */
constexpr int kSides = 36, kRow = 6, kRows = kSides / kRow, kArea = 320 * 320;
/* Every frame the battle's state comes (ui/hud.cpp): the living enemies are wanted while the party chooses an attack, once they have stood
   still a moment (HudUnit::stand).  Null: none */
void Want(const HudBattle* b);
/* Where enemy `id`'s sheet is, made or not; "": no cache folder */
std::string Path(uint32_t id);

}  // namespace book
}  // namespace eg

#endif
