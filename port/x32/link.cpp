// x32 link: the translated program's data and tables (port/docs/X32.md).
//
//   x32 link --target <triple> --list <inputs.txt> --root <repo> --syms <port/data/syms> --out <dir>
//
// Resolves every symbol the way port/scripts/link_xsg.py does for the 32-bit
// build (overlay scoping, globalized statics, the PS2 alias scripts,
// trampolines for overlay addresses, stubs for the rest), lays the data of
// all files out in the window from kImageBase on, and writes:
//   image.bin   the data's initial bytes (pointers already resolved)
//   gen.bc      generated functions and tables (i386 IR, lowered like any file)
//   gen.s       native: A.* addresses, T.* tokens, x32_fntab, the image
//   aliases.ld / aliases.txt   F.* names that are another file's definition (ELF linker script,
//               Mach-O -alias_list; on COFF they are -alternatename directives inside gen.s)
//   x32.map     address and name of every data symbol (for the agent tools)
#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <regex>
#include <sstream>

#include "x32.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/IR/Constants.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Operator.h"
#include "llvm/IR/Verifier.h"
#include "llvm/IRReader/IRReader.h"
#include "llvm/Object/ELFObjectFile.h"
#include "llvm/Object/ObjectFile.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/TargetParser/Triple.h"

using namespace llvm;

namespace x32 {

[[noreturn]] static void die(const Twine &msg) {
  errs() << "x32 link: " << msg << "\n";
  exit(1);
}

static const std::vector<std::string> kOverlays = {"ov01", "ov02", "ov10", "ov11", "ov12"};
static bool isOverlay(const std::string &u) { return u.size() == 4 && u.rfind("ov", 0) == 0; }

struct Chunk {  // one contiguous piece of the image: a C global or an ELF section
  int file;
  std::string osec;
  uint64_t size = 0;
  uint32_t align = 1;
  bool bss = false;
  uint32_t addr = 0;
  GlobalVariable *gv = nullptr;
  std::vector<uint8_t> bytes;
  struct Rel {
    uint64_t off;
    std::string sym;  // a named symbol, or empty: the section `chunk` itself
    int chunk;
    int64_t addend;
    bool pcrel;
  };
  std::vector<Rel> rels;
};

struct Sym {  // a definition
  std::string name;  // C name (prefixed)
  std::string key;   // F./A./T. key
  int file;
  bool local = false, weak = false, func = false, linkonce = false;
  int chunk = -1;
  uint64_t off = 0;
  uint32_t value = 0;  // address or token
  uint64_t size = 0;   // data: the object's size (0: not known)
  GlobalAlias *alias = nullptr;
};

struct Ref {
  int file;
  std::string name;
  bool func;
  bool weak;
};

struct Linker {
  std::string triple, root, syms, outDir;
  bool macho = false, coff = false;
  std::vector<Input> ins;
  LLVMContext ctx;
  std::vector<std::unique_ptr<Module>> mods;  // by file (null for obj)
  std::vector<std::unique_ptr<object::ObjectFile>> objs;
  std::vector<std::unique_ptr<MemoryBuffer>> bufs;
  std::vector<Chunk> chunks;
  std::vector<Sym> syms_;
  std::vector<Ref> refs;
  std::map<std::string, int> byKey;  // definition key -> sym
  std::vector<std::pair<int, std::string>> ctors;  // priority, key

  // namespaces
  std::map<std::string, int> G;                                   // global
  std::map<std::string, std::map<std::string, int>> U;           // overlay-own
  std::map<std::string, std::map<std::string, std::vector<int>>> L;  // file-local by unit
  std::map<std::string, uint32_t> absolute;                      // name -> value
  struct Expr {
    std::string base;
    int64_t off;
    int file;  // whose names the base is looked up in (-1: the global ones)
  };
  std::map<std::string, Expr> exprs;  // name = base + off

  // ---- loading ---------------------------------------------------------------
  void addSym(Sym s) {
    int i = syms_.size();
    syms_.push_back(s);
    if (!s.key.empty() && (!byKey.count(s.key) || (syms_[byKey[s.key]].weak && !s.weak))) byKey[s.key] = i;
  }

  std::string cSection(GlobalVariable *g, const Input &in) {
    std::string s;
    if (g->hasSection()) {
      s = g->getSection().str();
    } else {
      Constant *init = g->getInitializer();
      bool zero = init->isNullValue() || isa<UndefValue>(init);
      s = g->isConstant() ? ".rodata" : zero ? ".bss" : ".data";
    }
    return outSection(s, in);
  }
  std::string outSection(const std::string &s, const Input &in) {
    if (isOverlay(in.unit) && s == ".data") return "xsgcd_" + in.unit;
    if (isOverlay(in.unit) && s == ".bss") return "xsgcb_" + in.unit;
    return s;
  }

  void loadBC(int fi) {
    const Input &in = ins[fi];
    SMDiagnostic d;
    std::unique_ptr<Module> m = parseIRFile(in.path, d, ctx);
    if (!m) die("cannot read " + in.path + ": " + d.getMessage());
    addModule(fi, std::move(m));
  }
  void addModule(int fi, std::unique_ptr<Module> m) {
    const Input &in = ins[fi];
    const DataLayout &dl = m->getDataLayout();
    for (GlobalVariable &g : m->globals()) {
      if (g.getName() == "llvm.global_ctors") {
        if (auto *ca = dyn_cast<ConstantArray>(g.getInitializer()))
          for (Use &u : ca->operands()) {
            auto *cs = cast<ConstantStruct>(u.get());
            auto *fn = dyn_cast<Function>(cs->getOperand(1));
            if (fn) ctors.push_back({(int)cast<ConstantInt>(cs->getOperand(0))->getSExtValue(), keyOf(fn, in)});
          }
        continue;
      }
      if (g.getName().starts_with("llvm.") || g.isThreadLocal()) continue;
      if (g.isDeclaration()) {
        refs.push_back({fi, symName(&g, in), false, g.hasExternalWeakLinkage()});
        continue;
      }
      Chunk c;
      c.file = fi;
      c.gv = &g;
      c.osec = cSection(&g, in);
      c.size = dl.getTypeAllocSize(g.getValueType());
      if (!c.size) c.size = 1;
      c.align = std::max<uint32_t>(g.getAlign() ? g.getAlign()->value() : dl.getPreferredAlign(&g).value(), 1);
      c.bss = c.osec == ".bss" || c.osec.rfind("xsgcb_", 0) == 0 || c.osec.rfind(".bss.", 0) == 0;
      int ci = chunks.size();
      chunks.push_back(c);
      Sym s;
      s.name = symName(&g, in);
      s.key = keyOf(&g, in);
      s.file = fi;
      s.local = g.hasLocalLinkage();
      s.weak = g.hasWeakLinkage() || g.hasLinkOnceLinkage() || g.hasCommonLinkage();
      s.linkonce = g.hasLinkOnceLinkage();
      s.chunk = ci;
      s.size = dl.getTypeAllocSize(g.getValueType());
      addSym(s);
    }
    // top-level asm: only constants (.set name, value) are understood
    {
      std::string text;
      for (const Module::GlobalAsmFragment &fr : m->getModuleInlineAsm()) text += fr.Asm;
      std::istringstream as(text);
      std::string line;
      std::regex setre(R"(\s*\.(?:set|equ)\s+([\w.$]+)\s*,\s*(0x[0-9A-Fa-f]+|\d+)\s*)");
      std::regex ok(R"(\s*(\.globl|\.global)\s+[\w.$]+\s*|\s*)");
      while (std::getline(as, line)) {
        std::smatch mm;
        if (std::regex_match(line, mm, setre))
          absolute[in.prefix + mm[1].str()] = std::stoul(mm[2].str(), nullptr, 0);
        else if (!std::regex_match(line, ok))
          die("top-level asm not understood in " + in.path + ": " + line);
      }
    }
    for (Function &f : *m) {
      if (f.isIntrinsic()) continue;
      if (f.isDeclaration() || f.hasAvailableExternallyLinkage()) {
        if (f.isDeclaration()) refs.push_back({fi, symName(&f, in), true, f.hasExternalWeakLinkage()});
        continue;
      }
      Sym s;
      s.name = symName(&f, in);
      s.key = keyOf(&f, in);
      s.file = fi;
      s.func = true;
      s.local = f.hasLocalLinkage();
      s.weak = f.hasWeakLinkage() || f.hasLinkOnceLinkage();
      s.linkonce = f.hasLinkOnceLinkage();
      addSym(s);
    }
    for (GlobalAlias &a : m->aliases()) {
      Sym s;
      s.name = symName(&a, in);
      s.key = keyOf(&a, in);
      s.file = fi;
      s.local = a.hasLocalLinkage();
      s.weak = a.hasWeakLinkage();
      s.func = isa<Function>(a.getAliaseeObject());
      s.alias = &a;
      addSym(s);
    }
    mods[fi] = std::move(m);
  }

  void loadObj(int fi) {
    const Input &in = ins[fi];
    auto mb = MemoryBuffer::getFile(in.path);
    if (!mb) die("cannot read " + in.path);
    auto ob = object::ObjectFile::createObjectFile((*mb)->getMemBufferRef());
    if (!ob) die("not an object: " + in.path);
    object::ObjectFile &o = **ob;
    std::map<uint64_t, int> secChunk;  // section index -> chunk
    for (const object::SectionRef &sec : o.sections()) {
      auto *es = cast<object::ELFObjectFileBase>(&o);
      (void)es;
      uint64_t flags = object::ELFSectionRef(sec).getFlags();
      if (!(flags & ELF::SHF_ALLOC)) continue;
      Expected<StringRef> nm = sec.getName();
      if (!nm) die("section name");
      if (nm->starts_with(".text") && sec.getSize() == 0) continue;
      if (nm->starts_with(".note")) continue;
      Chunk c;
      c.file = fi;
      c.osec = outSection(nm->str(), in);
      c.size = sec.getSize();
      c.align = std::max<uint64_t>(sec.getAlignment().value(), 1);
      c.bss = sec.isBSS();
      if (!c.bss) {
        Expected<StringRef> data = sec.getContents();
        if (!data) die("section contents");
        c.bytes.assign(data->begin(), data->end());
      }
      secChunk[sec.getIndex()] = chunks.size();
      chunks.push_back(std::move(c));
    }
    for (const object::SymbolRef &sym : o.symbols()) {
      Expected<object::SymbolRef::Type> ty = sym.getType();
      Expected<StringRef> nm = sym.getName();
      Expected<uint32_t> fl = sym.getFlags();
      if (!ty || !nm || !fl) die("symbol in " + in.path);
      if (*ty == object::SymbolRef::ST_File || nm->empty()) continue;
      Expected<object::section_iterator> si = sym.getSection();
      if (!si) die("symbol section");
      std::string name = nm->str();
      bool global = *fl & object::BasicSymbolRef::SF_Global;
      bool weak = *fl & object::BasicSymbolRef::SF_Weak;
      if (!global && !weak && !in.prefix.empty()) name = in.prefix + name;
      else if (!in.prefix.empty()) name = in.prefix + name;
      if (*fl & object::BasicSymbolRef::SF_Undefined) {
        refs.push_back({fi, name, false, weak});
        continue;
      }
      if (*si == o.section_end() || !secChunk.count((*si)->getIndex())) {
        if (*fl & object::BasicSymbolRef::SF_Absolute) absolute[name] = cantFail(sym.getValue());
        continue;
      }
      Sym s;
      s.name = name;
      s.file = fi;
      s.local = !global && !weak;
      s.weak = weak;
      s.chunk = secChunk[(*si)->getIndex()];
      s.off = cantFail(sym.getValue());
      s.size = object::ELFSymbolRef(sym).getSize();
      s.key = (s.local ? in.tuid : in.unit) + "." + name;
      addSym(s);
    }
    for (const object::SectionRef &sec : o.sections()) {
      Expected<object::section_iterator> target = sec.getRelocatedSection();
      if (!target || *target == o.section_end() || !secChunk.count((*target)->getIndex())) continue;
      Chunk &c = chunks[secChunk[(*target)->getIndex()]];
      for (const object::RelocationRef &r : sec.relocations()) {
        uint64_t type = r.getType();
        if (type != ELF::R_386_32 && type != ELF::R_386_PC32) die("relocation type " + std::to_string(type) + " in " + in.path);
        Chunk::Rel rel;
        rel.off = r.getOffset();
        rel.pcrel = type == ELF::R_386_PC32;
        int32_t a;
        memcpy(&a, &c.bytes[rel.off], 4);
        rel.addend = a;
        rel.chunk = -1;
        object::symbol_iterator s = r.getSymbol();
        Expected<object::SymbolRef::Type> st = s->getType();
        if (st && *st == object::SymbolRef::ST_Debug) {  // a section symbol
          object::section_iterator ss = cantFail(s->getSection());
          rel.chunk = secChunk.count(ss->getIndex()) ? secChunk[ss->getIndex()] : -1;
          rel.addend += cantFail(s->getValue());
          if (rel.chunk < 0) die("relocation against an unplaced section in " + in.path);
        } else {
          std::string nm = cantFail(s->getName()).str();
          uint32_t fl = cantFail(s->getFlags());
          if (!in.prefix.empty()) nm = in.prefix + nm;
          bool local = !(fl & (object::BasicSymbolRef::SF_Global | object::BasicSymbolRef::SF_Weak)) &&
                       !(fl & object::BasicSymbolRef::SF_Undefined);
          if (local) {
            object::section_iterator ss = cantFail(s->getSection());
            rel.chunk = secChunk[ss->getIndex()];
            rel.addend += cantFail(s->getValue());
          } else {
            rel.sym = nm;
          }
        }
        c.rels.push_back(rel);
      }
    }
    bufs.push_back(std::move(*mb));
    objs.push_back(std::move(*ob));
  }

  // ---- resolution ----------------------------------------------------------
  // the PS2 link's alias and undefined-symbol scripts: name -> (expression, unit)
  std::map<std::string, std::pair<std::string, std::string>> aliasScripts;
  std::vector<std::tuple<uint32_t, uint32_t, std::string>> mainData;  // PS2 addr, size, name
  std::set<std::string> gameMainGlobals;
  std::map<std::string, std::set<std::string>> cfgNames;  // unit -> names config/symbols/<unit>.txt lists

  void readScripts() {
    std::regex re(R"rx((?:PROVIDE\()?"?([\w.]+)"?\s*=\s*([^;)]+)\)?;)rx");
    for (const char *u : {"main", "ov01", "ov02", "ov10", "ov11", "ov12"})
      for (const char *f : {"undefined_syms_auto.txt", "undefined_funcs_auto.txt", "aliases.ld", "externals.ld"}) {
        std::ifstream in(syms + "/" + u + "/" + f);
        std::string line;
        while (std::getline(in, line)) {
          line = std::regex_replace(line, std::regex(R"(/\*.*?\*/)"), "");
          size_t a = line.find_first_not_of(" \t");
          if (a == std::string::npos) continue;
          line = line.substr(a);
          std::smatch m;
          if (std::regex_search(line, m, re) && m.position(0) == 0) {
            std::string e = m[2].str();
            while (!e.empty() && isspace((unsigned char)e.back())) e.pop_back();
            aliasScripts.emplace(m[1].str(), std::make_pair(e, std::string(u)));
          }
        }
      }
    for (const char *u : {"main", "ov01", "ov02", "ov10", "ov11", "ov12"}) {
      std::ifstream cf(root + "/config/symbols/" + u + ".txt");
      std::string l;
      std::regex nre(R"(\s*([A-Za-z_][\w.]*)\s*=\s*0x[0-9A-Fa-f]+;.*)");
      while (std::getline(cf, l)) {
        std::smatch m;
        if (std::regex_match(l, m, nre)) cfgNames[u].insert(m[1].str());
      }
    }
    std::ifstream in(root + "/config/symbols/main.txt");
    std::string line;
    std::regex sre(R"(\s*(\S+)\s*=\s*0x([0-9A-Fa-f]+);(.*))"), zre(R"(size:0x([0-9A-Fa-f]+))");
    while (std::getline(in, line)) {
      std::smatch m, z;
      if (!std::regex_match(line, m, sre) || m[3].str().find("type:func") != std::string::npos) continue;
      std::string rest = m[3].str();
      if (std::regex_search(rest, z, zre))
        mainData.emplace_back(std::stoul(m[2].str(), nullptr, 16), std::stoul(z[1].str(), nullptr, 16), m[1].str());
    }
    std::sort(mainData.begin(), mainData.end());
  }

  static bool better(const Sym &a, const Sym &b) {  // a wins over b
    return !a.weak && b.weak;
  }

  // statics link_xsg.py makes global (its step 3): those of a unit's game files
  // that the unit's files name from outside the file, or its table
  // (config/symbols/<unit>.txt) lists, when the unit has one static of the
  // name and no global
  std::set<int> globalized;
  void globalize() {
    std::map<std::string, std::set<std::string>> want, glob;
    std::map<std::string, std::map<std::string, std::vector<int>>> loc;
    for (const Ref &r : refs)
      if (ins[r.file].group == "game") want[ins[r.file].unit].insert(r.name);
    for (auto &[u, names] : cfgNames) want[u].insert(names.begin(), names.end());
    for (size_t i = 0; i < syms_.size(); i++) {
      const Sym &s = syms_[i];
      if (ins[s.file].group != "game") continue;
      if (s.local) loc[ins[s.file].unit][s.name].push_back(i);
      else glob[ins[s.file].unit].insert(s.name);
    }
    for (auto &[u, names] : want)
      for (const std::string &n : names) {
        auto l = loc[u].find(n);
        if (l != loc[u].end() && l->second.size() == 1 && !glob[u].count(n)) globalized.insert(l->second[0]);
      }
    outs() << "x32 link: " << globalized.size() << " statics globalized\n";
  }

  void buildNamespaces() {
    globalize();
    std::map<std::string, std::set<std::string>> gl;  // unit -> non-local names (game units)
    for (size_t i = 0; i < syms_.size(); i++) {
      const Sym &s = syms_[i];
      const Input &in = ins[s.file];
      if (s.local) L[in.unit][s.name].push_back(i);
      if (s.local && !globalized.count(i)) continue;
      if (in.group == "game" || isOverlay(in.unit)) gl[in.unit].insert(s.name);
      if (in.unit == "main" && in.group == "game") gameMainGlobals.insert(s.name);
    }
    std::map<std::string, std::set<std::string>> clash;
    for (const std::string &u : kOverlays)
      for (const std::string &n : gl[u]) {
        bool c = gl["main"].count(n);
        for (const std::string &v : kOverlays)
          if (v != u && gl[v].count(n)) c = true;
        if (c && n != "xsg_ovtab_" + u) clash[u].insert(n);
      }
    for (size_t i = 0; i < syms_.size(); i++) {
      const Sym &s = syms_[i];
      if (s.local && !globalized.count(i)) continue;
      const std::string &u = ins[s.file].unit;
      if (isOverlay(u)) {
        auto &m = U[u];
        if (!m.count(s.name) || better(s, syms_[m[s.name]])) m[s.name] = i;
        if (clash[u].count(s.name)) continue;
      }
      if (!G.count(s.name) || better(s, syms_[G[s.name]])) G[s.name] = i;
    }
    size_t n = 0;
    for (auto &[u, c] : clash) n += c.size();
    outs() << "x32 link: " << n << " overlay symbols scoped\n";
  }

  // -1: not defined anywhere
  int lookup(const std::string &unit, const std::string &name) {
    if (isOverlay(unit)) {
      auto it = U[unit].find(name);
      if (it != U[unit].end()) return it->second;
    }
    auto it = G.find(name);
    if (it != G.end()) return it->second;
    return -1;
  }

  // what is defined nowhere: link_xsg.py's step 5
  std::vector<std::pair<std::string, uint32_t>> tramps;
  std::vector<std::string> fstubs, dstubs;
  std::vector<std::string> aliased;

  void resolveUndefined() {
    std::set<std::string> ovlExternals;
    for (auto &[n, eu] : aliasScripts)
      if (eu.second == "main" && n.rfind("data", 0) == 0) ovlExternals.insert(n);
    std::map<std::string, bool> undef;  // name -> referenced as code
    std::map<std::string, bool> weakOnly;
    // what layout defines as ld does: __start_/__stop_ of each output section, the text range
    std::set<std::string> ldNames = {"__executable_start", "etext", "_etext", "__etext"};
    for (const Chunk &c : chunks) ldNames.insert("__start_" + c.osec), ldNames.insert("__stop_" + c.osec);
    for (const Ref &r : refs) {
      const std::string &u = ins[r.file].unit;
      if (lookup(u, r.name) >= 0 || absolute.count(r.name) || isNative(r.name) || isMath(r.name) ||
          ldNames.count(r.name))
        continue;
      undef[r.name] = undef[r.name] || r.func;
      weakOnly[r.name] = (weakOnly.count(r.name) ? weakOnly[r.name] : true) && r.weak;
    }
    std::regex fre(R"(func_(?:00)?([0-9A-Fa-f]{6}))");
    // an asm name that is an expression (__asm__("D_28-0x28")): GCC writes it into
    // the assembly as it is, and gas computes it
    std::regex ere(R"(([A-Za-z_][\w.]*)([+-])(0x[0-9A-Fa-f]+|\d+))");
    for (const Ref &r : refs) {
      std::smatch m;
      if (!undef.count(r.name) || !std::regex_match(r.name, m, ere)) continue;
      int64_t off = std::stoll(m[3].str(), nullptr, 0);
      exprs[r.name] = {m[1].str(), m[2].str() == "-" ? -off : off, r.file};
    }
    for (auto &[name, isText] : undef) {
      if (exprs.count(name) && exprs[name].file >= 0) continue;
      if (weakOnly[name]) {  // an undefined weak symbol is 0, as ld makes it
        absolute[name] = 0;
        continue;
      }
      auto al = aliasScripts.find(name);
      std::string expr = al != aliasScripts.end() ? al->second.first : "";
      int64_t addr = -1;
      std::smatch m;
      if (!expr.empty() && std::regex_match(expr, std::regex("0x[0-9A-Fa-f]+"))) addr = std::stoll(expr, nullptr, 16);
      else if (std::regex_match(name, m, fre)) addr = std::stoll(m[1].str(), nullptr, 16);
      bool inOvl = addr >= 0xA00000 && addr < 0xC00000;
      if (inOvl && (name.rfind("func_", 0) == 0 || ovlExternals.count(name))) {
        tramps.push_back({name, (uint32_t)addr});
      } else if (addr >= 0x338600 && addr < 0xA00000 && containing(addr)) {
        auto [host, off] = *containing(addr);
        exprs[name] = {host, off, -1};
        aliased.push_back(name + " = " + host + "+" + std::to_string(off));
      } else if (addr >= 0) {
        absolute[name] = addr;
        if (isText) fstubs.push_back(name);  // a call to a bare address: say so instead of jumping there
      } else if (!expr.empty()) {
        std::smatch b;
        std::regex_search(expr, b, std::regex(R"(^\s*([A-Za-z_][\w.]*)\s*(?:([+-])\s*(0x[0-9A-Fa-f]+|\d+))?)"));
        std::string base = b[1].str();
        if (G.count(base)) {
          int64_t off = b[3].matched ? std::stoll(b[3].str(), nullptr, 0) : 0;
          exprs[name] = {base, b[2].str() == "-" ? -off : off, -1};
        } else {
          (isText ? fstubs : dstubs).push_back(name);
        }
      } else {
        (isText ? fstubs : dstubs).push_back(name);
      }
    }
  }
  std::optional<std::pair<std::string, int64_t>> containing(uint32_t addr) {
    std::optional<std::pair<std::string, int64_t>> best;
    for (auto &[a, n, name] : mainData) {
      if (a > addr) break;
      if (addr < a + n && gameMainGlobals.count(name)) best = {{name, (int64_t)(addr - a)}};
    }
    return best;
  }
  static bool isNative(const std::string &n) {
    // the host layer, and setjmp (x32 lower makes it a native call)
    return n.rfind("x32h_", 0) == 0 || n == "_setjmp" || n == "setjmp" || n == "sigsetjmp" || n == "__sigsetjmp";
  }

  // ---- generated module ----------------------------------------------------------
  std::unique_ptr<Module> makeGen() {
    auto m = std::make_unique<Module>("x32-gen", ctx);
    const DataLayout &dl0 = mods[firstBC()]->getDataLayout();
    m->setDataLayout(dl0);
    m->setTargetTriple(mods[firstBC()]->getTargetTriple());
    Type *I32 = Type::getInt32Ty(ctx), *I64 = Type::getInt64Ty(ctx), *P = PointerType::get(ctx, 0);
    Type *V = Type::getVoidTy(ctx);
    // trampolines: PS2 overlay address -> the active overlay's function
    FunctionCallee ps2f = m->getOrInsertFunction("xsg_ps2_func", FunctionType::get(P, {I32}, false));
    std::vector<Type *> a16(16, I64);
    FunctionType *tft = FunctionType::get(I64, a16, false);
    for (auto &[name, addr] : tramps) {
      Function *f = Function::Create(tft, GlobalValue::ExternalLinkage, name, *m);
      IRBuilder<> b(BasicBlock::Create(ctx, "", f));
      Value *fn = b.CreateCall(ps2f, {ConstantInt::get(I32, addr)});
      std::vector<Value *> args;
      for (Argument &x : f->args()) args.push_back(&x);
      b.CreateRet(b.CreateCall(tft, fn, args));
    }
    // stubs for what nothing defines (link_xsg.py's autostubs.c)
    FunctionCallee hit = m->getOrInsertFunction("xsg_autostub_hit", FunctionType::get(V, {P, P, P}, false));
    for (const std::string &n : fstubs) {
      bool abs = absolute.count(n);
      std::string fname = abs ? "x32.absfn." + n : n;
      Function *f = Function::Create(FunctionType::get(I32, false), abs ? GlobalValue::InternalLinkage : GlobalValue::ExternalLinkage,
                                     fname, *m);
      IRBuilder<> b(BasicBlock::Create(ctx, "", f));
      Constant *str = b.CreateGlobalString(n, "x32.stubname." + n, 0, m.get());
      auto *cnt = new GlobalVariable(*m, I32, false, GlobalValue::InternalLinkage, ConstantInt::get(I32, 0), "x32.stubcount." + n);
      b.CreateCall(hit, {str, cnt, ConstantPointerNull::get(cast<PointerType>(P))});
      b.CreateRet(ConstantInt::get(I32, 0));
      if (abs) absFnStub[n] = "gen." + fname;
    }
    for (const std::string &n : dstubs) {
      auto *g = new GlobalVariable(*m, ArrayType::get(Type::getInt8Ty(ctx), 4096), false, GlobalValue::ExternalLinkage,
                                   ConstantAggregateZero::get(ArrayType::get(Type::getInt8Ty(ctx), 4096)), n);
      g->setAlignment(Align(16));
    }
    // per unit: {PS2 address, function} for every function config/symbols/<unit>.txt names and the unit defines
    StructType *ent = StructType::get(ctx, {I32, P});
    for (const char *u : {"main", "ov01", "ov02", "ov10", "ov11", "ov12"}) {
      std::ifstream in(root + "/config/symbols/" + u + ".txt");
      std::string line;
      std::regex re(R"(\s*(\S+)\s*=\s*0x([0-9A-Fa-f]+);.*type:func.*)");
      std::vector<std::pair<uint32_t, std::string>> tab;
      while (std::getline(in, line)) {
        std::smatch mm;
        if (!std::regex_match(line, mm, re)) continue;
        std::string name = mm[1].str();
        int s = ownDef(u, name);
        if (s >= 0 && syms_[s].func) tab.push_back({(uint32_t)std::stoul(mm[2].str(), nullptr, 16), syms_[s].key});
      }
      std::sort(tab.begin(), tab.end());
      std::vector<Constant *> els;
      for (auto &[addr, key] : tab) {
        Function *f = cast<Function>(m->getOrInsertFunction("x32key:" + key, FunctionType::get(V, false)).getCallee());
        els.push_back(ConstantStruct::get(ent, {ConstantInt::get(I32, addr), f}));
      }
      els.push_back(ConstantStruct::get(ent, {ConstantInt::get(I32, 0), ConstantPointerNull::get(cast<PointerType>(P))}));
      auto *at = ArrayType::get(ent, els.size());
      new GlobalVariable(*m, at, true, GlobalValue::ExternalLinkage, ConstantArray::get(at, els), std::string("xsg_ovtab_") + u);
    }
    // per unit: the achievements' address table (link_xsg.py's ram_table, runtime/ach_map.c): PS2 address, size,
    // object and name of every variable of the unit that the port defines by the same name, at the same size
    StructType *rent = StructType::get(ctx, {I32, I32, P, P});
    for (const char *u : {"main", "ov01", "ov02", "ov10", "ov11", "ov12"}) {
      struct PS2Sym { uint32_t addr, size; std::string name; bool func; };
      std::vector<PS2Sym> mine;
      std::ifstream in(root + "/config/symbols/" + u + ".txt");
      std::string line;
      std::regex re(R"(\s*(\S+)\s*=\s*0x([0-9A-Fa-f]+);(.*))"), sz(R"(size:0x([0-9A-Fa-f]+))");
      bool ov = std::string(u) != "main";
      while (std::getline(in, line)) {
        std::smatch mm, zm;
        if (!std::regex_match(line, mm, re)) continue;
        uint32_t addr = std::stoul(mm[2].str(), nullptr, 16);
        std::string rest = mm[3].str();
        uint32_t size = std::regex_search(rest, zm, sz) ? std::stoul(zm[1].str(), nullptr, 16) : 0;
        if ((addr >= 0xA00000) == ov) mine.push_back({addr, size, mm[1].str(), rest.find("type:func") != std::string::npos});
      }
      // the variables the symbol list does not have: D_<address> in the port, their PS2 place in their name
      std::set<uint32_t> listed;
      for (auto &x : mine) listed.insert(x.addr);
      std::set<std::string> own;
      for (auto &s : syms_)
        if (ins[s.file].unit == u && !s.func) own.insert(s.name);
      std::regex dre("D_([0-9A-F]{8})");
      for (auto &name : own) {
        std::smatch mm;
        if (!std::regex_match(name, mm, dre)) continue;
        uint32_t addr = std::stoul(mm[1].str(), nullptr, 16);
        if ((addr >= 0xA00000) == ov && !listed.count(addr)) mine.push_back({addr, 0, name, false});
      }
      std::stable_sort(mine.begin(), mine.end(), [](auto &a, auto &b) { return a.addr < b.addr; });
      std::vector<Constant *> rows;
      uint32_t hi = 0;
      for (size_t i = 0; i < mine.size(); i++) {
        const PS2Sym &x = mine[i];
        if (x.func) continue;
        uint32_t gap = i + 1 < mine.size() ? mine[i + 1].addr - x.addr : x.size;
        int si = ownDef(u, x.name);
        if (si < 0 || syms_[si].func || syms_[si].chunk < 0) continue;
        uint64_t host = syms_[si].size;  // 0: unknown, as a symbol of the data skeleton's .bss
        if (x.size && host && !(x.size <= host && host <= std::max(gap, x.size))) continue;
        // no size in the list: the port's own, never on to the next name (what lies between is another variable's)
        uint32_t n = x.size ? x.size : !host ? gap : host <= gap ? (uint32_t)host : 0;
        if (!n) continue;
        Constant *obj = m->getOrInsertGlobal("x32key:" + syms_[si].key, Type::getInt8Ty(ctx));
        Constant *nm = ConstantExpr::getPointerCast(
            IRBuilder<>(ctx).CreateGlobalString(x.name, "x32.ramname", 0, m.get()), P);
        rows.push_back(ConstantStruct::get(rent, {ConstantInt::get(I32, x.addr), ConstantInt::get(I32, n), obj, nm}));
        hi = std::max(hi, x.addr + n);
      }
      uint32_t lo = mine.empty() ? 0 : mine.front().addr;
      for (auto &x : mine) hi = std::max(hi, x.addr + x.size);
      auto *at = ArrayType::get(rent, rows.size());
      Constant *tab = ConstantStruct::getAnon(ctx, {ConstantInt::get(I32, lo), ConstantInt::get(I32, hi),
                                                    ConstantInt::get(I32, rows.size()), ConstantArray::get(at, rows)});
      new GlobalVariable(*m, tab->getType(), true, GlobalValue::ExternalLinkage, tab, std::string("xsg_ramtab_") + u);
      ramReport.push_back(std::string(u) + ": " + std::to_string(rows.size()) + " variables mapped");
    }
    // the static constructors, in order
    std::stable_sort(ctors.begin(), ctors.end(), [](auto &a, auto &b) { return a.first < b.first; });
    Function *cf = Function::Create(FunctionType::get(V, false), GlobalValue::ExternalLinkage, "x32_ctors", *m);
    IRBuilder<> b(BasicBlock::Create(ctx, "", cf));
    for (auto &[prio, key] : ctors) b.CreateCall(m->getOrInsertFunction("x32key:" + key, FunctionType::get(V, false)));
    b.CreateRetVoid();
    if (verifyModule(*m, &errs())) die("generated module is invalid");
    return m;
  }
  std::map<std::string, std::string> absFnStub;  // name -> key of its stub
  std::vector<std::string> ramReport;              // per unit: variables in the achievements' table
  int firstBC() {
    for (size_t i = 0; i < ins.size(); i++)
      if (mods[i]) return i;
    die("no IR inputs");
  }
  // the unit's own definition of name: its global, else its one static of that name
  int ownDef(const std::string &u, const std::string &name) {
    if (u == "main") {
      auto it = G.find(name);
      if (it != G.end() && ins[syms_[it->second].file].unit == "main" && ins[syms_[it->second].file].group == "game")
        return it->second;
    } else {
      auto it = U[u].find(name);
      if (it != U[u].end()) return it->second;
    }
    auto l = L[u].find(name);
    if (l != L[u].end() && l->second.size() == 1) return l->second[0];
    return -1;
  }

  // ---- layout and values -----------------------------------------------------------
  std::vector<int> tokens;  // token index -> sym
  std::map<std::string, uint32_t> secStart, secEnd;
  uint32_t imageEnd = 0, progEnd = 0;

  void assignTokens() {
    std::map<std::string, int> fk;
    for (size_t i = 0; i < syms_.size(); i++)
      if (syms_[i].func && !syms_[i].alias && byKey[syms_[i].key] == (int)i) fk[syms_[i].key] = i;
    for (auto &[k, i] : fk) {
      syms_[i].value = kTokenBase + 16 * tokens.size();
      tokens.push_back(i);
    }
    if (kTokenBase + 16 * tokens.size() > kTokenEnd) die("too many functions");
    // linkonce copies share their key's token
    for (Sym &s : syms_)
      if (s.func && !s.alias) s.value = syms_[byKey[s.key]].value;
  }

  static int secRank(const Chunk &c) {
    const std::string &n = c.osec;
    if (c.bss) return 3;
    if (n.rfind(".rodata", 0) == 0 || n.rfind(".lit", 0) == 0) return 0;
    if (n.rfind(".data", 0) == 0 || n == ".sdata") return 1;
    return 2;
  }

  void layout() {
    std::vector<int> order(chunks.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
      int ra = secRank(chunks[a]), rb = secRank(chunks[b]);
      if (ra != rb) return ra < rb;
      return chunks[a].osec < chunks[b].osec;
    });
    uint64_t at = kImageBase;
    std::string cur;
    for (int i : order) {
      Chunk &c = chunks[i];
      if (c.osec != cur) {
        if (!cur.empty()) secEnd[cur] = at;
        at = alignTo(at, 16);
        cur = c.osec;
        secStart[cur] = at;
        if (c.bss && !progEnd) progEnd = at;
      }
      at = alignTo(at, c.align);
      c.addr = at;
      at += c.size;
    }
    if (!cur.empty()) secEnd[cur] = at;
    if (!progEnd) progEnd = at;
    imageEnd = alignTo(at, 4096);
    if (imageEnd > kImageEnd) die("the data does not fit the image range");
    for (Sym &s : syms_)
      if (!s.func && s.chunk >= 0) s.value = chunks[s.chunk].addr + s.off;
    // symbols ld provides
    for (auto &[n, a] : secStart) {
      bool ident = std::regex_match(n, std::regex(R"([A-Za-z_]\w*)"));
      if (!ident) continue;
      absolute["__start_" + n] = a;
      absolute["__stop_" + n] = secEnd[n];
    }
    absolute["__executable_start"] = kTokenBase;
    absolute["etext"] = absolute["_etext"] = absolute["__etext"] = kTokenBase + 16 * tokens.size();
    for (int pass = 0; pass < 4; pass++)  // a base may itself be an expression
      for (auto &[n, e] : exprs) {
        if (absolute.count(n)) continue;
        bool found = false;
        uint32_t v = baseValue(e, &found);
        if (found) absolute[n] = v + e.off;
        else if (pass == 3) die("expression base " + e.base + " undefined (" + n + ")");
      }
  }
  uint32_t baseValue(const Expr &e, bool *found) {
    *found = true;
    if (e.file < 0) {
      auto it = G.find(e.base);
      if (it != G.end()) return symValue(it->second);
    } else {
      int s = lookup(ins[e.file].unit, e.base);
      if (s >= 0) return symValue(s);
    }
    auto a = absolute.find(e.base);
    if (a != absolute.end()) return a->second;
    auto al = aliasScripts.find(e.base);
    if (al != aliasScripts.end() && std::regex_match(al->second.first, std::regex("0x[0-9A-Fa-f]+")))
      return std::stoul(al->second.first, nullptr, 16);
    *found = false;
    return 0;
  }
  uint32_t symValue(int s) {
    Sym &y = syms_[s];
    if (y.alias) {
      Constant *c = y.alias->getAliasee();
      return evalInt(c, y.file);
    }
    return y.value;
  }

  // the value a name has in a file
  uint32_t valueOf(int file, const std::string &name, bool *found = nullptr) {
    if (found) *found = true;
    const std::string &u = ins[file].unit;
    if (name.rfind("x32key:", 0) == 0) {
      auto it = byKey.find(name.substr(7));
      if (it == byKey.end()) die("unknown key " + name);
      return symValue(it->second);
    }
    int s = lookup(u, name);
    if (s >= 0) return symValue(s);
    auto a = absolute.find(name);
    if (a != absolute.end()) return a->second;
    if (found) {
      *found = false;
      return 0;
    }
    die("undefined: " + name + " (in " + ins[file].path + ")");
  }
  uint32_t valueOfGV(const GlobalValue *g, int file) {
    if (g->hasLocalLinkage()) {
      auto it = byKey.find(keyOf(g, ins[file]));
      if (it == byKey.end()) die("local without definition: " + g->getName());
      return symValue(it->second);
    }
    return valueOf(file, symName(g, ins[file]));
  }

  uint64_t evalInt(Constant *c, int file) {
    const DataLayout &dl = mods[file]->getDataLayout();
    if (auto *ci = dyn_cast<ConstantInt>(c)) return ci->getValue().getLimitedValue();
    if (isa<ConstantPointerNull>(c) || isa<UndefValue>(c) || isa<ConstantAggregateZero>(c)) return 0;
    if (auto *g = dyn_cast<GlobalValue>(c)) return valueOfGV(g, file);
    if (auto *e = dyn_cast<ConstantExpr>(c)) {
      switch (e->getOpcode()) {
        case Instruction::GetElementPtr: {
          APInt off(32, 0);
          if (!cast<GEPOperator>(e)->accumulateConstantOffset(dl, off)) die("GEP initializer");
          return (uint32_t)(evalInt(e->getOperand(0), file) + off.getSExtValue());
        }
        case Instruction::PtrToInt:
        case Instruction::IntToPtr:
        case Instruction::BitCast:
        case Instruction::Trunc:
        case Instruction::ZExt: {
          uint64_t x = evalInt(e->getOperand(0), file);
          unsigned bits = dl.getTypeSizeInBits(e->getType());
          return bits >= 64 ? x : x & ((1ull << bits) - 1);
        }
        case Instruction::Add: return evalInt(e->getOperand(0), file) + evalInt(e->getOperand(1), file);
        case Instruction::Sub: return evalInt(e->getOperand(0), file) - evalInt(e->getOperand(1), file);
        case Instruction::Xor: return evalInt(e->getOperand(0), file) ^ evalInt(e->getOperand(1), file);
        default: break;
      }
    }
    std::string s;
    raw_string_ostream os(s);
    c->print(os);
    die("cannot evaluate initializer " + s.substr(0, 200));
  }

  void writeConst(uint8_t *p, Constant *c, int file) {
    const DataLayout &dl = mods[file]->getDataLayout();
    Type *t = c->getType();
    if (isa<ConstantAggregateZero>(c) || isa<UndefValue>(c) || isa<ConstantPointerNull>(c)) return;  // already 0
    if (auto *ds = dyn_cast<ConstantDataSequential>(c)) {
      StringRef raw = ds->getRawDataValues();
      memcpy(p, raw.data(), raw.size());
      return;
    }
    if (auto *fp = dyn_cast<ConstantFP>(c)) {
      APInt bits = fp->getValueAPF().bitcastToAPInt();
      uint64_t x = bits.getLimitedValue();
      memcpy(p, &x, dl.getTypeStoreSize(t));
      return;
    }
    if (auto *st = dyn_cast<StructType>(t)) {
      const StructLayout *sl = dl.getStructLayout(st);
      for (unsigned i = 0; i < st->getNumElements(); i++)
        writeConst(p + sl->getElementOffset(i), c->getAggregateElement(i), file);
      return;
    }
    if (auto *at = dyn_cast<ArrayType>(t)) {
      uint64_t es = dl.getTypeAllocSize(at->getElementType());
      for (unsigned i = 0; i < at->getNumElements(); i++) writeConst(p + i * es, c->getAggregateElement(i), file);
      return;
    }
    if (auto *vt = dyn_cast<FixedVectorType>(t)) {
      uint64_t es = dl.getTypeAllocSize(vt->getElementType());
      for (unsigned i = 0; i < vt->getNumElements(); i++) writeConst(p + i * es, c->getAggregateElement(i), file);
      return;
    }
    uint64_t x = evalInt(c, file);
    memcpy(p, &x, dl.getTypeStoreSize(t));
  }

  std::vector<uint8_t> image;
  void buildImage() {
    image.assign(progEnd - kImageBase, 0);
    for (Chunk &c : chunks) {
      if (c.bss) continue;
      uint8_t *p = &image[c.addr - kImageBase];
      if (c.gv) {
        writeConst(p, c.gv->getInitializer(), c.file);
        continue;
      }
      memcpy(p, c.bytes.data(), c.bytes.size());
      for (const Chunk::Rel &r : c.rels) {
        uint32_t s;
        if (r.sym.empty()) {
          s = chunks[r.chunk].addr;
        } else {
          bool found;
          s = valueOf(c.file, r.sym, &found);
          if (!found) die("undefined in data: " + r.sym + " (" + ins[c.file].path + ")");
        }
        uint32_t v = s + r.addend - (r.pcrel ? c.addr + r.off : 0);
        memcpy(p + r.off, &v, 4);
      }
    }
  }

  // ---- output --------------------------------------------------------------
  std::string mangle(const std::string &n) { return (macho ? "_" : "") + n; }

  void emit() {
    sys::fs::create_directories(outDir);
    {
      std::ofstream f(outDir + "/image.bin", std::ios::binary);
      f.write((const char *)image.data(), image.size());
    }
    // A.* and T.* for every symbol any file names
    std::map<std::string, uint32_t> consts;
    std::map<std::string, std::string> falias;  // F.<key> -> F.<definition key>
    std::set<std::string> fdefs;
    for (size_t i = 0; i < syms_.size(); i++)
      if (syms_[i].func) fdefs.insert(syms_[i].key);
    for (size_t fi = 0; fi < ins.size(); fi++) {
      if (!mods[fi]) continue;
      const Input &in = ins[fi];
      for (GlobalVariable &g : mods[fi]->globals()) {
        if (g.getName().starts_with("llvm.") || g.isThreadLocal() || (g.isDeclaration() && g.use_empty())) continue;
        bool found = true;
        uint32_t v = g.hasLocalLinkage() ? valueOfGV(&g, fi) : valueOf(fi, symName(&g, in), &found);
        if (!found) die("undefined data " + symName(&g, in) + " in " + in.path);
        consts["A." + keyOf(&g, in)] = v;
      }
      for (Function &f : *mods[fi]) {
        if (f.isIntrinsic() || (f.isDeclaration() && f.use_empty())) continue;
        std::string n = symName(&f, in), k = keyOf(&f, in);
        if (isNative(n)) continue;
        bool found = true;
        uint32_t v = f.hasLocalLinkage() || n.rfind("x32key:", 0) == 0 ? valueOfGV(&f, fi) : valueOf(fi, n, &found);
        if (!found) {
          if (isMath(n)) continue;  // called natively
          die("undefined function " + n + " in " + in.path);
        }
        consts["T." + k] = v;
        if (fdefs.count(k) && !(f.isDeclaration() || f.hasAvailableExternallyLinkage())) continue;
        // F.<k> is another file's definition
        int s = f.hasLocalLinkage() || n.rfind("x32key:", 0) == 0 ? byKey[k] : lookup(in.unit, n);
        std::string target;
        if (s >= 0) {
          Sym &y = syms_[s];
          if (y.alias) {
            Constant *al = y.alias->getAliasee();
            target = keyOf(cast<GlobalValue>(al->stripPointerCasts()), ins[y.file]);
          } else {
            target = y.key;
          }
        } else if (absFnStub.count(n)) {
          target = absFnStub[n];
        } else if (absolute.count(n)) {
          continue;  // an address only (vu0 microcode entries): never called as code here
        } else {
          die("no function for " + n + " in " + in.path);
        }
        if (target != k) falias[k] = target;
      }
    }
    std::ofstream s(outDir + "/gen.s");
    s << "# generated by x32 link\n";
    const char *rodata = macho ? "\t.section __TEXT,__const\n" : coff ? "\t.section .rdata,\"dr\"\n" : "\t.section .rodata\n";
    s << rodata << "\t.p2align 2\n";
    for (auto &[n, v] : consts) {
      std::string m = mangle(n);
      s << "\t.globl \"" << m << "\"\n\"" << m << "\":\n\t.long 0x" << std::hex << v << std::dec << "\n";
    }
    s << "\t.globl " << mangle("x32_nfn") << "\n" << mangle("x32_nfn") << ":\n\t.long " << tokens.size() << "\n";
    s << "\t.globl " << mangle("x32_image_size") << "\n" << mangle("x32_image_size") << ":\n\t.long 0x" << std::hex
      << image.size() << "\n\t.globl " << mangle("x32_image_end") << "\n" << mangle("x32_image_end") << ":\n\t.long 0x"
      << imageEnd << std::dec << "\n";
    s << (macho ? "\t.section __DATA,__const\n" : coff ? rodata : "\t.section .data.rel.ro,\"aw\"\n") << "\t.p2align 3\n";
    s << "\t.globl " << mangle("x32_fntab") << "\n" << mangle("x32_fntab") << ":\n";
    for (int t : tokens) s << "\t.quad \"" << mangle("F." + syms_[t].key) << "\"\n";
    s << rodata << "\t.p2align 12\n";
    s << "\t.globl " << mangle("x32_image") << "\n" << mangle("x32_image") << ":\n\t.incbin \"" << outDir
      << "/image.bin\"\n";
    if (!macho && !coff) s << "\t.section .note.GNU-stack,\"\",@progbits\n";
    // aliases.  COFF has no symbol assignment to another object's symbol, but the linker's
    // -alternatename resolves a name nobody defines to another one, which is what these are
    if (coff) {
      s << "\t.section .drectve,\"yni\"\n";
      for (auto &[k, t] : falias) s << "\t.ascii \" -alternatename:F." << k << "=F." << t << "\"\n";
    }
    s.close();
    if (coff) return writeMaps(falias.size());
    std::ofstream al(outDir + (macho ? "/aliases.txt" : "/aliases.ld"));
    for (auto &[k, t] : falias) {
      if (macho)
        al << mangle("F." + t) << " " << mangle("F." + k) << "\n";
      else
        al << "\"F." << k << "\" = \"F." << t << "\";\n";
    }
    al.close();
    writeMaps(falias.size());
  }

  void writeMaps(size_t naliases) {
    // map for the agent tools: like nm
    std::ofstream mp(outDir + "/x32.map");
    std::vector<std::pair<uint32_t, std::string>> rows;
    for (Sym &y : syms_)
      if (!y.func && y.chunk >= 0) rows.push_back({y.value, y.name});
    for (auto &[n, v] : absolute) rows.push_back({v, n});
    std::sort(rows.begin(), rows.end());
    for (auto &[v, n] : rows) {
      char b[32];
      snprintf(b, sizeof b, "%08x D ", v);
      mp << b << n << "\n";
    }
    mp.close();
    std::ofstream rep(outDir + "/x32_link.txt");
    rep << "# trampolines\n";
    for (auto &[n, a] : tramps) rep << n << " 0x" << std::hex << a << std::dec << "\n";
    rep << "# achievements' address table\n";
    for (auto &l : ramReport) rep << l << "\n";
    rep << "# function stubs\n";
    for (auto &n : fstubs) rep << n << "\n";
    rep << "# data stubs\n";
    for (auto &n : dstubs) rep << n << "\n";
    rep << "# aliased\n";
    for (auto &n : aliased) rep << n << "\n";
    outs() << "x32 link: " << tokens.size() << " functions, image 0x" << utohexstr(image.size()) << " + bss to 0x"
           << utohexstr(imageEnd) << ", " << tramps.size() << " trampolines, " << fstubs.size() << " function stubs, "
           << dstubs.size() << " data stubs, " << naliases << " aliases\n";
  }
  static bool isMath(const std::string &n) {
    static const std::regex re(
        "(sin|cos|tan|asin|acos|atan|atan2|sqrt|exp|exp2|log|log2|log10|pow|floor|ceil|fmod|fabs|round|trunc|lrint|lround|rint|"
        "nearbyint|remainder|hypot|cbrt|ldexp|sinh|cosh|tanh|llrint|llround|fmin|fmax|copysign)f?");
    return std::regex_match(n, re);
  }

  int run() {
    macho = Triple(triple).isOSBinFormatMachO();
    coff = Triple(triple).isOSBinFormatCOFF();
    mods.resize(ins.size());
    for (size_t i = 0; i < ins.size(); i++) {
      if (ins[i].kind == "bc") loadBC(i);
      else if (ins[i].kind == "obj") loadObj(i);
      else die("unknown input kind " + ins[i].kind);
    }
    readScripts();
    buildNamespaces();
    resolveUndefined();
    // the generated module joins as one more file
    Input g;
    g.kind = "bc";
    g.unit = "main";
    g.group = "gen";
    g.tuid = "gen";
    g.path = outDir + "/gen.bc";
    ins.push_back(g);
    mods.resize(ins.size());
    int gi = ins.size() - 1;
    std::unique_ptr<Module> gm = makeGen();
    {
      sys::fs::create_directories(outDir);
      std::error_code ec;
      raw_fd_ostream os(g.path, ec);
      WriteBitcodeToFile(*gm, os);
    }
    size_t s0 = syms_.size();
    addModule(gi, std::move(gm));
    for (size_t i = s0; i < syms_.size(); i++) {  // its definitions join the namespaces
      Sym &y = syms_[i];
      if (y.local) L["main"][y.name].push_back(i);
      else if (!G.count(y.name)) G[y.name] = i;
    }
    assignTokens();
    layout();
    buildImage();
    emit();
    return 0;
  }
};

int linkMain(int argc, char **argv) {
  Linker l;
  std::string list;
  for (int i = 2; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--target") l.triple = argv[++i];
    else if (a == "--list") list = argv[++i];
    else if (a == "--root") l.root = argv[++i];
    else if (a == "--syms") l.syms = argv[++i];
    else if (a == "--out") l.outDir = argv[++i];
    else die("unknown option " + a);
  }
  l.ins = readInputs(list);
  return l.run();
}

}  // namespace x32
