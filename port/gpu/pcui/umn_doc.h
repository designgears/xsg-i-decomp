/* The native PC UI: the U.M.N.'s texts set in type, and the pictures in them (page_umn.cpp). */
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "pm_umn.h"
#include "ui.h"

namespace pcui {

/* A text that has been set: pieces at places relative to its top left corner, in units. */
struct Sheet {
    struct Piece {
        float x, top;          // top: of its line
        ImU32 col;
        unsigned sym;          // 0: s is text; PM_UMN_CIPHER: n characters in code; else a bullet or n cells of a frame
        int n;
        std::string s;
    };
    std::vector<Piece> piece;
    std::vector<float> mark;   // PmUmnDoc.mark[] as places down the text
    Type type = kRow;
    float w = 0, h = 0, line = 0;
    float k = 1;               // drawn at k times the size it was set at (SheetScale)
};

/* A mail, line by line as the PS2 broke it, in columns of kUmnCell units per 10 PS2 pixels.  Words are set as type and only
   start in their column: a frame, a table or a centred heading still lines up, and prose reads as prose. */
constexpr float kUmnCell = 13.2f, kUmnLine = 34.5f;
Sheet SetColumns(const PmUmnDoc& d);
/* Prose to fill a width: a keyword, a line of a talk.  rejoin: every line break is only the PS2 window's edge.
   span / spans / base: the colours, by offsets into the pool `s` is `base` bytes into. */
Sheet SetProse(const char* s, const PmUmnSpan* span, int spans, int base, float w, Type t, bool rejoin);
/* The whole of it k times as large, type and all: [display] text_size.  Prose is set for the width divided by k first. */
void SheetScale(Sheet& s, float k);
/* Draws what shows of it in the clip rectangle; dim: 0 as it is .. 1 nothing. */
void SheetDraw(const Sheet& s, float x, float y, const R& clip, float dim = 0);

/* The pictures of the mail being read: 0 the background's tile, 1.. PmUmnDoc.image[]; 0: not there (yet). */
uint64_t UmnPicture(int32_t serial, int i);

}  // namespace pcui
