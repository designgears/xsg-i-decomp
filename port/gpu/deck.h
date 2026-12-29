/* The Steam Deck (port/docs/SETUP.md "On a Steam Deck"): told from the firmware's maker and model, no network.
 * On its first start the game takes the "deck" graphics preset (page_system.cpp kLooks), and Steam's on-screen
 * keyboard is asked for while a text field is open (SDL 3.4.12 on). */
#pragma once

namespace xsgdeck {

/* The machine is a Steam Deck (LCD "Jupiter" or OLED "Galileo"), or Steam says so (SteamDeck=1). */
bool IsDeck();
/* After xsgcfg::Load, before SDL_Init. */
void Start();

}  // namespace xsgdeck

namespace pcui {
/* A graphics preset by its value (page_system.cpp). */
void ApplyLook(const char* value);
/* A file that says Remastered in every key it has, written before the preset had all of today's: it gets the others.  true: it did */
bool FillLook();
/* The Graphics preset row's name of the settings as they are ("Standard"), or nullptr when they are no preset's. */
const char* LookName();
}  // namespace pcui
