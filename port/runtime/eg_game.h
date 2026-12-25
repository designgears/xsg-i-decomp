/* gs_bridge.cpp -> eg_game.cpp */
#ifndef XSG_EG_GAME_H
#define XSG_EG_GAME_H
#include <cstdint>
/* The MARK of a part.  False: the renderer has no program for it and draws it from what VU1 makes of it.  Else *geometry, *qwords: the
   block's VIF codes, which come next and need not be run through when the renderer is alone. */
bool EgMark(std::uint32_t k, const std::uint8_t* data, std::uint32_t entry, const std::uint8_t** geometry, std::uint32_t* qwords);
/* The MARK of a texture set that goes into the texture area (xsg_eg_lay) */
void EgLay(std::uint32_t k, void (*gif)(const void* qwords, std::uint32_t n));
/* The new engine draws alone: the PS2 chip (paraLLEl-GS) is not fed, only parts and packets are sent (EG_ALONE). */
bool EgAlone();
/* After each vsync message; can: the settings allow it */
void EgVsync(bool can);
/* A model's program that was not run while the renderer is alone, and no part came for it: what it would draw is lost ([debug] engine_drops) */
void EgUnrun(std::uint32_t entry);
#endif
