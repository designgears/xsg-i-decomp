// x32: the game as a 64-bit program (port/docs/X32.md).
//
// The game and the runtime are compiled for i386 to LLVM IR, as if for the
// 32-bit build.  x32 turns that IR into 64-bit native code in which every C
// pointer is still a 32-bit value: an offset into one 4 GB block of memory
// (the "window"), which the native code adds to a base at every access.
// Data layout, pointer sizes and the PS2 addresses therefore stay exactly as
// in the 32-bit build, from unchanged sources.
#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "llvm/IR/Module.h"

namespace x32 {

// The window: what lies where (offsets from the base).  The PS2's own
// ranges are the 32-bit build's; the rest is ours.
constexpr uint32_t kTokenBase = 0x04000000;  // function tokens: kTokenBase + 16 * index, never mapped
constexpr uint32_t kTokenEnd = 0x08000000;
constexpr uint32_t kImageBase = 0x08000000;  // the translated program's data (x32 link)
constexpr uint32_t kImageEnd = 0x10000000;

// One input file of the program, as the build lists it (x32 link, x32 lower).
struct Input {
  std::string kind;    // "bc" (LLVM IR) or "obj" (i386 ELF data, assembled)
  std::string unit;    // main, ov01, ...: the namespace it links in
  std::string group;   // game, rt, iop, libc, gen: what it is (link_xsg.py's rules differ)
  std::string tuid;    // unique per file: names of its file-local symbols
  std::string prefix;  // prefixed to every global name (the IOP driver: ssdiop_)
  std::string path;
  std::map<std::string, std::string> rename;  // name -> name (PS2 main -> xsg_game_main)
};
std::vector<Input> readInputs(const std::string &listFile);

// Keys: the native names of a symbol's address (A.), token (T.) and code (F.).
std::string symName(const llvm::GlobalValue *g, const Input &in);  // C name after prefix and rename
std::string keyOf(const llvm::GlobalValue *g, const Input &in);    // <unit>.<name> or <tuid>.<name>

int lowerMain(int argc, char **argv);
int optMain(int argc, char **argv);
int linkMain(int argc, char **argv);

}  // namespace x32
