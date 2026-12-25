// x32: the game as a 64-bit program; see x32.h and port/docs/X32.md.
//
//   x32 scan  --list <inputs.txt> -o <sigs.txt>     every defined function's shape
//   x32 opt <in.bc> -o <out.bc> [--keep]            clang IR -> optimized i386 IR (lower.cpp)
//   x32 lower ...                                   one IR file -> native object (lower.cpp)
//   x32 link  ...                                   layout, data image, tables (link.cpp)
#include "x32.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#include "llvm/IR/LLVMContext.h"
#include "llvm/IRReader/IRReader.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/raw_ostream.h"

using namespace llvm;

namespace x32 {

// inputs.txt: one file per line, tab-separated:
//   kind unit group tuid prefix path [old=new ...]      (prefix "-" for none)
std::vector<Input> readInputs(const std::string &listFile) {
  std::vector<Input> out;
  std::ifstream f(listFile);
  if (!f) {
    errs() << "x32: cannot read " << listFile << "\n";
    exit(1);
  }
  std::string line;
  while (std::getline(f, line)) {
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string> p;
    std::stringstream ss(line);
    std::string t;
    while (std::getline(ss, t, '\t')) p.push_back(t);
    if (p.size() < 6) {
      errs() << "x32: bad input line: " << line << "\n";
      exit(1);
    }
    Input in;
    in.kind = p[0];
    in.unit = p[1];
    in.group = p[2];
    in.tuid = p[3];
    in.prefix = p[4] == "-" ? "" : p[4];
    in.path = p[5];
    for (size_t i = 6; i < p.size(); i++) {
      size_t e = p[i].find('=');
      if (e != std::string::npos) in.rename[p[i].substr(0, e)] = p[i].substr(e + 1);
    }
    out.push_back(in);
  }
  return out;
}

// A name x32 link put in its generated module to mean one key exactly.
static const char kKeyPrefix[] = "x32key:";

std::string symName(const GlobalValue *g, const Input &in) {
  std::string n = g->getName().str();
  if (!n.empty() && n[0] == '\1') n = n.substr(1);
  auto r = in.rename.find(n);
  if (r != in.rename.end()) n = r->second;
  if (!g->hasLocalLinkage() && !in.prefix.empty() && n.rfind(kKeyPrefix, 0) != 0) n = in.prefix + n;
  return n;
}

std::string keyOf(const GlobalValue *g, const Input &in) {
  std::string n = symName(g, in);
  if (n.rfind(kKeyPrefix, 0) == 0) return n.substr(sizeof kKeyPrefix - 1);
  return (g->hasLocalLinkage() ? in.tuid : in.unit) + "." + n;
}

// Every function definition: the name calls find it by (its C name, or its
// key when file-local), its fixed parameter count and whether it is variadic.
static int scanMain(int argc, char **argv) {
  std::string list, out;
  for (int i = 2; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--list") list = argv[++i];
    else if (a == "-o") out = argv[++i];
  }
  std::vector<Input> ins = readInputs(list);
  std::map<std::string, std::pair<unsigned, bool>> sigs;
  for (const Input &in : ins) {
    if (in.kind != "bc") continue;
    LLVMContext ctx;
    SMDiagnostic d;
    auto m = parseIRFile(in.path, d, ctx);
    if (!m) {
      errs() << "x32 scan: cannot read " << in.path << "\n";
      return 1;
    }
    for (Function &f : *m) {
      if (f.isDeclaration() || f.isIntrinsic()) continue;
      std::string n = f.hasLocalLinkage() ? keyOf(&f, in) : symName(&f, in);
      sigs.emplace(n, std::make_pair(f.getFunctionType()->getNumParams(), f.isVarArg()));
    }
  }
  std::string tmp = out + ".tmp";
  FILE *o = fopen(tmp.c_str(), "w");
  for (auto &[n, s] : sigs) fprintf(o, "%s %u %u\n", n.c_str(), s.first, s.second ? 1 : 0);
  fclose(o);
  // unchanged: leave the old file, so nothing that depends on it rebuilds
  std::ifstream a(out), b(tmp);
  std::stringstream sa, sb;
  sa << a.rdbuf();
  sb << b.rdbuf();
  if (a && sa.str() == sb.str()) {
    remove(tmp.c_str());
  } else {
    rename(tmp.c_str(), out.c_str());
  }
  return 0;
}

}  // namespace x32

int main(int argc, char **argv) {
  std::string cmd = argc > 1 ? argv[1] : "";
  if (cmd == "lower") return x32::lowerMain(argc, argv);
  if (cmd == "opt") return x32::optMain(argc, argv);
  if (cmd == "link") return x32::linkMain(argc, argv);
  if (cmd == "scan") return x32::scanMain(argc, argv);
  fprintf(stderr, "usage: x32 scan|lower|link ...\n");
  return 2;
}
