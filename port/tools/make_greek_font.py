#!/usr/bin/env python3
"""The two Greek letters the game's item names use (Neo Armor alpha, beta), which Barlow does not have.

    python3 port/tools/make_greek_font.py FiraSansCondensed-Medium.ttf
writes port/gpu/pcui/fonts/greek.ttf.  Source: https://github.com/google/fonts, ofl/firasanscondensed (SIL OFL 1.1,
fonts/OFL-Fira.txt).  "Fira" is a reserved name, so the subset has another one.  Needs fonttools.
"""
import os
import sys

from fontTools import subset

here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "gpu", "pcui", "fonts")
opt = subset.Options(layout_features=[], name_IDs=[0, 13, 14], notdef_outline=True, hinting=False, glyph_names=False)
font = subset.load_font(sys.argv[1], opt)
s = subset.Subsetter(opt)
s.populate(unicodes=[0x3B1, 0x3B2])
s.subset(font)
for i, name in ((1, "XSG Greek"), (2, "Regular"), (4, "XSG Greek"), (6, "XSGGreek")):
    font["name"].setName(name, i, 3, 1, 0x409)
out = os.path.join(here, "greek.ttf")
subset.save_font(font, out, opt)
print(os.path.getsize(out), "bytes")
