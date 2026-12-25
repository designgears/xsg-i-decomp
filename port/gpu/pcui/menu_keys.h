/* The native menus' keys and buttons, as the game's bindings make them (menu_keys.cpp, port/docs/MENU.md). */
#ifndef PCUI_MENU_KEYS_H
#define PCUI_MENU_KEYS_H

#include <cstdint>

namespace pcui {

int MenuKey(int scancode);        // the Btn (ui.h) a key gives in the menus, -1 none
uint32_t MenuPadBits(int btn);    // the gamepad buttons that give a Btn, as xsginput::MenuPad's bits
int MenuKeyShown(int btn);        // the key a prompt shows for it (SDL_Scancode), -1 none
int MenuPadShown(int btn);        // the button a prompt shows (xsginput's ids: SDL_GamepadButton, the triggers after them), -1 none

}  // namespace pcui

#endif
