/* The button icon catalogue ([debug] glyph_log, port/docs/MENU.md).
 *
 * The game draws PlayStation button icons (dialog text, battle HUD, menus) as small
 * textured sprites.  With debug.glyph_log = 1 this watches the GIF stream and writes
 * each new one to debug.glyph_dir: the icon's rectangle and its whole texture sheet,
 * decoded from the GS's memory (so only while the GS is fed: renderer.engine = ps2). */
#pragma once
#include <cstdint>

namespace ParallelGS { class GSInterface; }
namespace xsgglyph {

void Init();
void Feed(uint32_t path, const uint8_t* data, uint32_t len);   // one GIF message, as sent to the GS
void SetGs(ParallelGS::GSInterface* gs);

}  // namespace xsgglyph
