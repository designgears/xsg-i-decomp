/*
 * Settings of the PC port (port/docs/MENU.md): one table of {key, legacy env,
 * default, values, live, description} -- port/runtime/xsg_settings_table.h,
 * shared with the game process (port/runtime/settings.c) -- read from
 * ~/.config/xsg/settings.ini, or the file named by XSG_CONFIG, with the
 * precedence settings.ini > (legacy input.ini) > default.  No other
 * environment variable sets anything.
 *
 * Modelled on TotK Recomp's runtime/cfg.h (MIT, see THIRD_PARTY.md): the same
 * meta table and debounced save, rewritten for an ini with sections and for
 * xsg-gpu (C++; [display] frame_rate's thread reads settings too, under a lock).
 *
 * Keys are "section.name" (display.aspect).  The [keyboard] and [gamepad]
 * sections also hold free-form remapping entries (STAGE10_INPUT.md §3),
 * reached through Raw().
 */
#ifndef XSG_MENU_CFG_H
#define XSG_MENU_CFG_H

#include <map>
#include <vector>
#include <string>

namespace xsgcfg {

struct Meta {
    const char* key;      // "display.aspect"
    const char* env;      // the legacy XSG_* variable it replaced (ignored now), or nullptr
    const char* def;      // default value
    const char* values;   // "a|b|c", a range "lo..hi", or nullptr (free text)
    bool live;            // applies at once; else after a restart
    const char* desc;     // one line (docs, the Debug tab)
};

/* Loads input.ini (legacy, STAGE10_INPUT.md) and then settings.ini over it. */
void Load();
/* There was no settings.ini (nor an input.ini) to load: the game's first start here. */
bool FirstStart();
const Meta* Find(const char* key);
const Meta* At(int i);   // table order; nullptr past the end

/* The value in effect: ini > default. */
std::string Get(const char* key);
/* The ini says something for it (else it has the default). */
bool Has(const char* key);
int GetInt(const char* key);
bool GetBool(const char* key);
/* [display] ui: anything but "original" ("rebuilt" is what older settings.ini files say). */
bool ModernUi();
/* Get() as a C string, nullptr when empty (getenv() semantics for the
   start-up switches); the pointer stays valid until the value changes. */
const char* CStr(const char* key);
/* Sets the ini value; marks it for saving. */
void Set(const char* key, const std::string& value);
/* A value for this run alone, over the ini's, never saved; Set() does not undo it (the PS2 graphics chip after the new engine
   crashed xsg-gpu three times at its start: gpu_client.cpp, GpuShm::engine_off). */
void Hold(const char* key, const std::string& value);
/* A value for this run alone that the player's own choice lifts (Set() on the key): what the new engine turned down on a card whose
   memory is full (eg_room.h). */
void Lower(const char* key, const std::string& value);
/* Bumped by every change. */
unsigned Version();

/* Raw entries of a section ([keyboard], [gamepad]), keys as written. */
std::map<std::string, std::string>& Raw(const char* section);
void RawChanged();   // a Raw section was edited: save it

/* Debounced save: call every frame; writes ~0.6 s after the last change, or
   now with force.  Returns true while a write is pending. */
bool SaveTick(bool force);
bool SaveNow();
std::string Path();
bool WriteFailed();   // once after a write failed, until one works again: the settings screen tells the player

}  // namespace xsgcfg

#endif
