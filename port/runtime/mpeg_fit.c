/* A film picture of any size fitted into the game's 512x448.  The game's player (src/main/xgl_1.c xglMpeg2Play)
 * builds its GS upload chain from the size the decoder reports, into a buffer and a GS area made for the disc's
 * 512x448 films; a mod's film of another size would run over both.  So mpeg.c hands the game every picture at
 * 512x448, this fitted one when the film is another size. */
#include "mpeg_fit.h"

#include <stddef.h>

void xsg_mpeg_fit(const uint8_t *src, int w, int h, int an, int ad, uint8_t *dst)
{
    /* the frame is 4:3; the picture takes its full width when it is wider than that, its full height otherwise */
    int dw = XSG_MPEG_W, dh = XSG_MPEG_H;
    if (an <= 0 || ad <= 0) { /* a header saying no size: the frame's own shape */
        an = 4;
        ad = 3;
    }
    if ((long long)an * 3 > (long long)ad * 4)
        dh = (int)((long long)XSG_MPEG_H * 4 * ad / (3LL * an)) & ~1;
    else
        dw = (int)((long long)XSG_MPEG_W * 3 * an / (4LL * ad)) & ~1;
    if (dw < 2)
        dw = 2;
    if (dh < 2)
        dh = 2;
    int ox = (XSG_MPEG_W - dw) / 2, oy = (XSG_MPEG_H - dh) / 2;

    for (int i = 0; i < XSG_MPEG_W * XSG_MPEG_H; i++) {
        uint8_t *p = dst + i * 4;
        p[0] = p[1] = p[2] = 0;
        p[3] = 0x80; /* as the decoder's pixels */
    }
    for (int y = 0; y < dh; y++) {
        int y0 = (int)((long long)y * h / dh), y1 = (int)((long long)(y + 1) * h / dh);
        if (y1 <= y0)
            y1 = y0 + 1;
        uint8_t *out = dst + ((size_t)(oy + y) * XSG_MPEG_W + ox) * 4;
        for (int x = 0; x < dw; x++) {
            int x0 = (int)((long long)x * w / dw), x1 = (int)((long long)(x + 1) * w / dw);
            if (x1 <= x0)
                x1 = x0 + 1;
            unsigned r = 0, g = 0, b = 0, n = (unsigned)((x1 - x0) * (y1 - y0));
            for (int sy = y0; sy < y1; sy++) {
                const uint8_t *s = src + ((size_t)sy * w + x0) * 4;
                for (int sx = x0; sx < x1; sx++, s += 4) {
                    r += s[0];
                    g += s[1];
                    b += s[2];
                }
            }
            out[x * 4 + 0] = (uint8_t)((r + n / 2) / n);
            out[x * 4 + 1] = (uint8_t)((g + n / 2) / n);
            out[x * 4 + 2] = (uint8_t)((b + n / 2) / n);
        }
    }
}
