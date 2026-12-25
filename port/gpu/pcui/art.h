/* The native PC UI's pictures: the party's and the A.G.W.S.' portraits off the player's disc, redrawn at four
 * times the size (sr.h) by a worker thread the first time and read from the cache folder afterwards. */
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace pcui {

/* The menu's texture page (endou\menu01.xtx), sent by the game once per run (GPU_MSG_UI_FILE). */
void ArtPage(const void* xtx, size_t size);
/* Once per frame: pictures the worker has finished become textures. */
void ArtPump();

struct Picture {
    uint64_t tex = 0;          // an ImGui texture; 0: not there yet, draw a placeholder
    float w = 0, h = 0;        // its proportions
};
/* A portrait (64 : 93), cut out on a transparent ground.  member: the game's party id (1..7, guests 10..12). */
Picture Portrait(int member);
/* An A.G.W.S. (63 : 48, opaque).  id: 17..32. */
Picture AgwsPicture(int id);

/* The picture in a save's file: w x h RGB bytes at `offset` of `path` (UTF-8), read by a worker; tex 0: not there
   yet.  key: another one for another picture.  small: at half the size, for a list.  Pictures nobody has asked for
   in the last seconds are let go. */
Picture SavePicture(uint64_t key, const std::string& path, int offset, int w, int h, bool small);
/* The scene behind the menu, as a save made now will show it; tex 0: none. */
Picture Scene();
/* Enemy `id` of the enemy book from every side (eg_book.cpp took it in a fight, into the cache folder), read by a worker;
   tex 0: not there yet, or none (missing: there is none).  Only the one asked for last is kept. */
Picture BookModel(int id, bool* missing);
void BookPump();                // (ArtPump's and ArtClosed's, art_book.cpp)
void BookClosed();
/* The menu has closed: these are let go. */
void ArtClosed();
/* The folder for what the UI keeps between runs (redrawn portraits, achievement badges); empty: none. */
std::string CacheDir();
/* A file shipped with the game (port/assets), by its path there: "sr/animevideov3-x4.f16". */
std::string AssetPath(const char* rel);

}  // namespace pcui
