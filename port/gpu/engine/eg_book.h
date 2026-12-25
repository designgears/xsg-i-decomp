/*
 * The enemy book's turning pictures (port/docs/spec/book.md): in a fight, while the party chooses, an enemy the book has no picture of yet is
 * drawn from its own parts once, from kSides sides around it, into a sheet in the cache folder; the Progress page shows it
 * (pcui/page_book.cpp).  Nothing is drawn unless a fight asks.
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

/* The sheet: kSides pictures of kCell x kCell, kRow to a row, the first one from where the fight's camera stood, each next one turned
   360 / kSides degrees on; RGBA, transparent around the enemy */
constexpr int kSides = 36, kRow = 6, kCell = 384;
/* Every frame the battle's state comes (ui/hud.cpp): the living enemies are wanted while the party chooses an attack.  Null: none */
void Want(const HudBattle* b);
/* Where enemy `id`'s sheet is, made or not; "": no cache folder */
std::string Path(uint32_t id);

}  // namespace book
}  // namespace eg

#endif
