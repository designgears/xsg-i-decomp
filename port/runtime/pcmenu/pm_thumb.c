/* Whether the game's JPEG decoder (src/main/xgl_jpeg.c) can show a PS2 save's picture without going
 * outside it.  That decoder trusts its input entirely: it takes table lengths, Huffman codes, runs of zeros
 * in a block and the end of the data as given, so a damaged or hostile imported save would make it read
 * and write past its work area and past the picture.  The decoder stays as the game has it; instead only a
 * picture the game itself could have written is given to it: the game's own header (headerALL) with only
 * the density, the two quality tables and the frame size changed, a frame of 128 x 112 in 4:4:4, and coded
 * data that decodes, with that header's own Huffman tables, to exactly the frame's blocks before the end
 * marker.  This walks the data the way the decoder does (GetBit, decode_sub, HuffmanDecode) and stops at
 * the first thing the decoder would get wrong. */

#include <stddef.h>

extern unsigned char headerALL[0x26F];

#define HEAD 0x26F              /* the header's length; the coded data follows it */
#define W 128                   /* the PS2's save picture */
#define H 112

typedef struct {
    const unsigned char *p, *end;
    int n;
    unsigned char byte;
} Bits;

/* One bit, or -1 past the end.  Like GetBit, a 0xFF byte takes the one after it (a stuffed 0) along. */
static int bit(Bits *b)
{
    if (!b->n) {
        if (b->p >= b->end)
            return -1;
        b->byte = *b->p;
        b->p += 1 + (b->byte == 0xFF);
        b->n = 8;
    }
    return b->byte >> --b->n & 1;
}

/* A symbol of the table t (16 counts, then the values, as in a DHT segment), or -1 when the bits are no
 * code of 16 bits or less: decode_sub would then walk on past its table. */
static int symbol(Bits *b, const unsigned char *t)
{
    int code = 0, first = 0, at = 16;
    for (int len = 0; len < 16; ++len) {
        const int v = bit(b);
        if (v < 0)
            return -1;
        code = code * 2 + v;
        if (code >= first && code - first < t[len])
            return t[at + code - first];
        at += t[len];
        first = (first + t[len]) * 2;
    }
    return -1;
}

static int bits(Bits *b, int n)
{
    while (n-- > 0)
        if (bit(b) < 0)
            return 0;
    return 1;
}

/* One 8x8 block as HuffmanDecode reads it: a run of zeros may not take it past its 64th value. */
static int block(Bits *b, const unsigned char *dc, const unsigned char *ac)
{
    int s = symbol(b, dc), k = 1;
    if (s < 0 || s > 15 || !bits(b, s))
        return 0;
    do {
        s = symbol(b, ac);
        if (s < 0)
            return 0;
        if (!s)
            return 1;
        k += s >> 4;
        if (k > 63 || !bits(b, s & 15))
            return 0;
    } while (++k < 64);
    return 1;
}

int pm_save_thumb_ok(const unsigned char *jpeg, int size)
{
    static const unsigned char frame[] = {0, H, 0, W};  /* bytes 163 to 166 */
    Bits b = {jpeg + HEAD, NULL, 0, 0};
    int end = HEAD;

    if (size < HEAD + 2)
        return 0;
    for (int i = 0; i < HEAD; ++i) {
        int want = headerALL[i];
        if ((i >= 14 && i < 18) || (i >= 25 && i < 89) || (i >= 94 && i < 158))
            continue;           /* the density and the quality tables are the save's own */
        if (i >= 163 && i < 167)
            want = frame[i - 163];
        else if (i == 169)
            want = 0x11;        /* 4:4:4 */
        if (jpeg[i] != want)
            return 0;
    }
    /* Until the end marker every 0xFF is a stuffed one: another marker would send the decoder into a
     * segment of the save's making. */
    for (; end + 1 < size && !(jpeg[end] == 0xFF && jpeg[end + 1] == 0xD9); ++end)
        if (jpeg[end] == 0xFF && jpeg[end + 1])
            return 0;
    if (end + 1 >= size)
        return 0;
    b.end = jpeg + end;
    for (int n = 0; n < W / 8 * (H / 8); ++n)
        for (int c = 0; c < 3; ++c)
            if (!block(&b, headerALL + (c ? 0x18E : 0xB6), headerALL + (c ? 0x1AF : 0xD7)))
                return 0;
    return 1;
}
