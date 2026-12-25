/*
 * The directory of names: which upload, or which buffer of ours, lies in each 256-byte block of the GS's memory.  Never what is in it
 * (RENDER2.md A1.2): an upload's bytes are kept beside its name as long as a block still has it.
 */
#ifndef XSG_EG_NAMES_H
#define XSG_EG_NAMES_H

#include "eg_frame.h"

namespace eg::names {

/* Texels, a rectangle [x0, x1) x [y0, y1) */
struct Rect { int32_t x0, y0, x1, y1; };

void Upload(const EgUpload& head, std::vector<uint8_t>&& texels);
/* A model's set lies in the texture area as if it had been uploaded (EG_LAY).  Its bytes stay where they are: `set` has to live until Forget. */
void Laid(uint32_t set_id, const Set& set);
void Forget(uint32_t set_id);
void Buffer(int32_t target, uint32_t bp, uint32_t bw, uint32_t psm, const Rect& r);        /* drawn into or copied to */

struct Found {
    enum Kind { kNothing, kImage, kBuffer, kMixed } kind;
    int32_t target;
    std::shared_ptr<Image> image;
};
/* What a draw that reads these texels sees */
Found Look(Vulkan::Device& dev, const State& s, const Rect& r);
/* Whether the game's own upload, not a model's set, lies in these texels or their colours */
bool Uploaded(const State& s, const Rect& r);
int32_t BufferIn(uint32_t block);        /* -1: none lies there */
void Picture();                         /* one more is done: images nobody has used for long go */
struct Count { size_t uploads, bytes, images; };
Count Kept();

}  // namespace eg::names

#endif
