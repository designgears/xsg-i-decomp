/* The native PC UI's side of the contract with the game (port/runtime/pcmenu/pm_shared.h). */
#pragma once
#include <cstdint>
#include <functional>
#include <string>

#include "pm_shared.h"

namespace pcui {

void LinkInit(void* shm_base);
/* Once per frame: copies the pages the game has changed.  False while no native menu is open. */
bool LinkFrame();
const PmShared& S();                    // the copy
/* A message the game posted since the last call, whatever is open; false: none. */
bool LinkNotice(std::string* text, bool* bad);
/* What the Log puts over the field (pm_log.h), whatever is open; false: no game. */
bool LinkGoal(PmLogHud* out);

/* A command.  `done` is called on the first frame whose snapshot shows the result, with the reply; a denial
   shows as a toast by itself unless `quiet`. */
using Done = std::function<void(const PmReply&)>;
struct Cmd {
    int op;
    int arg[PM_ARGS] = {};
    const char* text = "";
    bool quiet = false;
};
void Send(const Cmd& cmd, Done done = nullptr);
inline void Send(int op, int a0) { Cmd k{op}; k.arg[0] = a0; k.quiet = true; Send(k); }
bool Waiting();                         // a command (not a sound) is not answered yet

/* Previews: the reply to a command that changes nothing, asked again when its arguments or the snapshot
   change.  Null until the first answer; then the last answer for these arguments. */
const PmReply* Ask(const Cmd& cmd);

/* A stat word the port adds to the disc's own (Agility beside Strength, Vitality ...): English while the disc's
   stat names are, translated once a mod has translated those (one page, one language; TRANSLATING.md). */
const char* StatWord(const char* english, const char* ctx = nullptr);   // ctx: as C_ has it

}  // namespace pcui
