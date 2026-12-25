// x32 lower: one i386 IR file -> a 64-bit native object (port/docs/X32.md).
//
//   x32 lower --target <triple> --list <inputs.txt> --index <n> -o <out.o> [--ll <out.ll>]
//
// Every pointer becomes an i32: an offset into the window.  A memory access
// adds it to the window's base (x32_base).  Locals whose address is taken live
// on a shadow stack in the window (x32_sp, one per thread).  A function value
// is a token (x32 link numbers them); an indirect call looks it up in
// x32_fntab.  Data symbols have no storage here: their addresses are the
// constants A.<key> that x32 link defines, the data itself is x32 link's image.
//
// The calling convention between translated functions passes only integers:
// pointers and floats as i32, doubles as i64, small integers widened to i32.
// A call through a mismatched prototype then sees the same bits as on i386
// instead of the wrong register class.  A variadic function gets the address
// of its arguments, laid out as on the i386 stack, as one more argument.
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "x32.h"
#include "llvm/Bitcode/BitcodeWriter.h"
#include "llvm/Transforms/Utils/ModuleUtils.h"
#include "llvm/ADT/PostOrderIterator.h"
#include "llvm/Bitcode/BitcodeReader.h"
#include "llvm/IR/CFG.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/IR/DebugInfo.h"
#include "llvm/IR/GetElementPtrTypeIterator.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/InlineAsm.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/IR/IntrinsicInst.h"
#include "llvm/IR/Intrinsics.h"
#include "llvm/IR/IntrinsicsX86.h"
#include "llvm/IR/LegacyPassManager.h"
#include "llvm/IR/Operator.h"
#include "llvm/IR/Verifier.h"
#include "llvm/IRReader/IRReader.h"
#include "llvm/MC/TargetRegistry.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/Support/FileSystem.h"
#include "llvm/Support/SourceMgr.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/Target/TargetMachine.h"
#include "llvm/Target/TargetOptions.h"
#include "llvm/TargetParser/Host.h"
#include "llvm/Transforms/Utils/Local.h"

using namespace llvm;

namespace x32 {

[[noreturn]] static void die(const Twine &msg) {
  errs() << "x32 lower: " << msg << "\n";
  exit(1);
}

static std::string dump(const Value *v) {
  std::string s;
  raw_string_ostream os(s);
  v->print(os);
  return s.substr(0, 400);
}

// Functions the native side provides with plain C types (no translation of
// their arguments beyond pointer -> i32): the host layer (x32h_*) and libm.
static bool isNative(StringRef n) {
  static const std::set<std::string> math = {
      "sinf", "cosf", "tanf", "asinf", "acosf", "atanf", "atan2f", "sqrtf", "expf", "exp2f", "logf",
      "log2f", "log10f", "powf", "floorf", "ceilf", "fmodf", "fabsf", "roundf", "truncf", "lrintf",
      "lroundf", "rintf", "nearbyintf", "remainderf", "hypotf", "cbrtf", "ldexpf", "sinhf", "coshf",
      "tanhf", "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "sqrt", "exp", "exp2", "log",
      "log2", "log10", "pow", "floor", "ceil", "fmod", "fabs", "round", "trunc", "lrint", "lround",
      "rint", "nearbyint", "remainder", "hypot", "cbrt", "ldexp", "sinh", "cosh", "tanh",
      "llrint", "llrintf", "llround", "llroundf", "fmin", "fmax", "fminf", "fmaxf", "copysign",
      "copysignf"};
  return n.starts_with("x32h_") || math.count(n.str());
}

// libm's float functions differ in the last bit between systems (glibc, Apple's, Windows'): one in a hundred
// sinf results, enough for figures in a room to walk elsewhere.  The double function rounded to float gives
// the same bits on all of them, so the game is computed as these (the double name; its float one ends in f).
static const std::set<std::string> floatMathViaDouble = {
    "sin", "cos", "tan", "asin", "acos", "atan", "atan2", "exp", "exp2", "log", "log2", "log10",
    "pow", "sinh", "cosh", "tanh", "cbrt", "hypot"};

// The alignment an access in the window may claim: i386 code was only ever run with 4, and the game's own
// arithmetic leaves 16-byte types at 4 (SeisanInit's quadwords), where an aligned SSE move (movaps) faults.
// Unaligned moves cost nothing on aligned data; atomics keep theirs.
static Align winAlign(MaybeAlign a) { return std::min(a.valueOrOne(), Align(4)); }

static bool hasPtr(Type *t) {
  if (t->isPointerTy()) return true;
  if (auto *v = dyn_cast<VectorType>(t)) return hasPtr(v->getElementType());
  if (auto *a = dyn_cast<ArrayType>(t)) return hasPtr(a->getElementType());
  if (auto *s = dyn_cast<StructType>(t)) {
    for (Type *e : s->elements())
      if (hasPtr(e)) return true;
  }
  if (auto *f = dyn_cast<FunctionType>(t)) {
    if (hasPtr(f->getReturnType())) return true;
    for (Type *e : f->params())
      if (hasPtr(e)) return true;
  }
  return false;
}

struct Lower {
  Module &S;
  const DataLayout &SDL;
  Module &D;
  LLVMContext &C;
  const Input &in;
  bool x86;
  Type *I1, *I8, *I32, *I64, *P, *Void;
  GlobalVariable *gBase, *gSp, *gFnTab, *gNFn, *gLastTok;
  Function *fBad = nullptr;
  std::map<std::string, GlobalVariable *> consts;  // A.* / T.* keys
  std::map<std::string, Function *> fns;           // F.* keys

  Lower(Module &s, Module &d, const Input &i, bool x)
      : S(s), SDL(s.getDataLayout()), D(d), C(s.getContext()), in(i), x86(x) {
    I1 = Type::getInt1Ty(C);
    I8 = Type::getInt8Ty(C);
    I32 = Type::getInt32Ty(C);
    I64 = Type::getInt64Ty(C);
    P = PointerType::get(C, 0);
    Void = Type::getVoidTy(C);
    auto ext = [&](const char *n, Type *t, bool tls) {
      auto *g = new GlobalVariable(D, t, false, GlobalValue::ExternalLinkage, nullptr, n, nullptr,
                                   tls ? GlobalValue::GeneralDynamicTLSModel
                                       : GlobalValue::NotThreadLocal);
      return g;
    };
    gBase = ext("x32_base", P, false);
    gSp = ext("x32_sp", I32, true);
    gFnTab = ext("x32_fntab", ArrayType::get(P, 0), false);
    gNFn = ext("x32_nfn", I32, false);
    gLastTok = ext("x32_lasttok", I32, false);
  }

  // ---- types --------------------------------------------------------------
  Type *tm(Type *t) {  // in-function value types: pointers become i32
    if (t->isPointerTy()) return I32;
    if (auto *v = dyn_cast<VectorType>(t)) return VectorType::get(tm(v->getElementType()), v->getElementCount());
    if (auto *a = dyn_cast<ArrayType>(t)) return ArrayType::get(tm(a->getElementType()), a->getNumElements());
    if (auto *s = dyn_cast<StructType>(t)) {
      if (!hasPtr(s)) return s;
      std::vector<Type *> el;
      for (Type *e : s->elements()) el.push_back(tm(e));
      return StructType::get(C, el, s->isPacked());
    }
    return t;
  }
  Type *abiTy(Type *t) {  // the x32 calling convention: integers only
    if (t->isVoidTy()) return t;
    if (t->isPointerTy()) return I32;
    if (t->isIntegerTy()) return t->getIntegerBitWidth() < 32 ? I32 : t;
    if (t->isFloatTy()) return I32;
    if (t->isDoubleTy()) return I64;
    if (auto *v = dyn_cast<FixedVectorType>(t)) {
      unsigned bits = SDL.getTypeSizeInBits(v);
      if (bits <= 128) return IntegerType::get(C, bits < 32 ? 32 : bits);
    }
    die("no x32 ABI for type " + std::to_string(t->getTypeID()));
  }
  FunctionType *abiFT(FunctionType *ft) {
    std::vector<Type *> ps;
    for (Type *p : ft->params()) ps.push_back(abiTy(p));
    if (ft->isVarArg()) ps.push_back(I32);
    return FunctionType::get(abiTy(ft->getReturnType()), ps, false);
  }
  FunctionType *nativeFT(FunctionType *ft) {
    std::vector<Type *> ps;
    for (Type *p : ft->params()) ps.push_back(tm(p));
    return FunctionType::get(tm(ft->getReturnType()), ps, ft->isVarArg());
  }

  // value <-> ABI representation
  Value *toAbi(IRBuilder<> &b, Value *v, Type *src, bool sext) {
    Type *a = abiTy(src);
    if (v->getType() == a) return v;
    if (src->isIntegerTy()) return sext ? b.CreateSExt(v, a) : b.CreateZExt(v, a);
    if (src->isFloatingPointTy()) return b.CreateBitCast(v, a);
    if (src->isVectorTy()) {
      unsigned bits = SDL.getTypeSizeInBits(src);
      Value *i = b.CreateBitCast(v, IntegerType::get(C, bits));
      return bits < 32 ? b.CreateZExt(i, a) : i;
    }
    die("toAbi");
  }
  Value *fromAbi(IRBuilder<> &b, Value *v, Type *src) {
    Type *t = tm(src);
    if (v->getType() == t) return v;
    if (src->isIntegerTy()) return b.CreateTrunc(v, t);
    if (src->isFloatingPointTy()) return b.CreateBitCast(b.CreateTrunc(v, IntegerType::get(C, t->getPrimitiveSizeInBits())), t);
    if (src->isVectorTy()) {
      unsigned bits = SDL.getTypeSizeInBits(src);
      return b.CreateBitCast(b.CreateTrunc(v, IntegerType::get(C, bits)), t);
    }
    die("fromAbi");
  }

  // ---- symbols ------------------------------------------------------------
  GlobalVariable *constVar(const std::string &name) {
    auto &g = consts[name];
    if (!g) {
      g = new GlobalVariable(D, I32, true, GlobalValue::ExternalLinkage, nullptr, name);
      g->setAlignment(Align(4));
    }
    return g;
  }
  Function *fnFor(const std::string &key, FunctionType *ft) {
    auto &f = fns[key];
    if (!f) f = Function::Create(ft, GlobalValue::ExternalLinkage, "F." + key, D);
    return f;
  }
  std::string key(const GlobalValue *g) { return keyOf(g, in); }

  // TLS variables stay native (their address never leaves the thread's own code).
  std::map<const GlobalVariable *, GlobalVariable *> tls;
  GlobalVariable *tlsVar(const GlobalVariable *g) {
    auto &t = tls[g];
    if (t) return t;
    Constant *init = nullptr;
    if (g->hasInitializer()) {
      init = const_cast<Constant *>(g->getInitializer());
      if (hasPtr(init->getType()) || !isa<ConstantData>(init)) die("thread-local with pointer initializer: " + g->getName());
    }
    bool local = g->hasLocalLinkage();
    t = new GlobalVariable(D, g->getValueType(), false,
                           g->isDeclaration() ? GlobalValue::ExternalLinkage
                           : local            ? GlobalValue::InternalLinkage
                                              : g->getLinkage(),
                           init, "TLS." + key(g), nullptr, GlobalValue::GeneralDynamicTLSModel);
    t->setAlignment(g->getAlign().valueOrOne());
    return t;
  }

  // ---- per function -------------------------------------------------------
  Function *SF = nullptr, *DF = nullptr;
  IRBuilder<> *B = nullptr;  // where the current instruction goes
  IRBuilder<> *PB = nullptr; // the prologue (constants, frame)
  DenseMap<const Value *, Value *> vm;
  DenseMap<Value *, Value *> natm;          // i32 pointer -> native pointer
  DenseMap<const Value *, Value *> natOnly; // thread-local addresses
  DenseMap<const BasicBlock *, BasicBlock *> bbm, lastBB;
  DenseMap<const AllocaInst *, uint32_t> slot;
  Value *base = nullptr, *spAddr = nullptr, *sp0 = nullptr, *fp = nullptr, *natfp = nullptr;
  uint32_t outSize = 0;
  std::vector<std::pair<PHINode *, PHINode *>> phis;

  Value *nat(Value *v) {  // native address of an i32 pointer
    auto it = natm.find(v);
    if (it != natm.end()) return it->second;
    IRBuilder<> b(C);
    if (auto *i = dyn_cast<Instruction>(v)) {
      if (isa<PHINode>(i))
        b.SetInsertPoint(i->getParent(), i->getParent()->getFirstInsertionPt());
      else
        b.SetInsertPoint(i->getParent(), std::next(i->getIterator()));
    } else {
      b.SetInsertPoint(PB->GetInsertBlock(), PB->GetInsertPoint());
    }
    Value *n = b.CreateGEP(I8, base, b.CreateZExt(v, I64));
    natm[v] = n;
    return n;
  }

  Value *v(Value *s) {  // the translated value of a source operand
    auto it = vm.find(s);
    if (it != vm.end()) return it->second;
    if (auto *c = dyn_cast<Constant>(s)) {
      Value *r = lowerConst(c);
      vm[s] = r;
      return r;
    }
    if (isa<MetadataAsValue>(s)) return s;
    die("operand used before its definition: " + dump(s) + " in " + SF->getName());
  }

  Value *lowerConst(Constant *c) {
    if (isa<ConstantPointerNull>(c)) return ConstantInt::get(I32, 0);
    if (isa<PoisonValue>(c)) return PoisonValue::get(tm(c->getType()));
    if (isa<UndefValue>(c)) return UndefValue::get(tm(c->getType()));
    if (auto *g = dyn_cast<GlobalVariable>(c)) {
      if (g->isThreadLocal()) die("thread-local address taken: " + g->getName());
      return PB->CreateLoad(I32, constVar("A." + key(g)), "a." + g->getName());
    }
    if (auto *f = dyn_cast<Function>(c)) {
      if (f->isIntrinsic()) die("intrinsic used as a value");
      if (isNative(symName(f, in))) return PB->CreateLoad(I32, constVar("T.native." + symName(f, in)));
      return PB->CreateLoad(I32, constVar("T." + key(f)), "t." + f->getName());
    }
    if (auto *a = dyn_cast<GlobalAlias>(c)) {
      bool fn = isa<Function>(a->getAliaseeObject());
      return PB->CreateLoad(I32, constVar((fn ? "T." : "A.") + key(a)));
    }
    if (auto *e = dyn_cast<ConstantExpr>(c)) {
      Instruction *tmp = e->getAsInstruction();
      IRBuilder<> *save = B;
      B = PB;
      Value *r = lowerInst(tmp);
      B = save;
      // a GEP's native address, made while lowering it, is keyed by the result
      tmp->deleteValue();
      return r;
    }
    if (!hasPtr(c->getType()) && (isa<ConstantData>(c) || !containsGlobal(c))) return c;
    // an aggregate or vector with pointers or symbols inside
    Type *t = tm(c->getType());
    Value *r = PoisonValue::get(t);
    unsigned n = c->getType()->isVectorTy() ? cast<FixedVectorType>(c->getType())->getNumElements()
                                            : c->getNumOperands();
    for (unsigned i = 0; i < n; i++) {
      Constant *el = c->getAggregateElement(i);
      Value *ev = lowerConst(el);
      r = t->isVectorTy() ? PB->CreateInsertElement(r, ev, (uint64_t)i) : PB->CreateInsertValue(r, ev, i);
    }
    return r;
  }
  static bool containsGlobal(const Constant *c) {
    if (isa<GlobalValue>(c) || isa<ConstantExpr>(c)) return true;
    for (const Use &u : c->operands())
      if (auto *k = dyn_cast<Constant>(u.get()))
        if (containsGlobal(k)) return true;
    return false;
  }

  // ---- frame ---------------------------------------------------------------
  // the outgoing area of a call: variadic arguments first, then byval copies (lowerCall)
  uint32_t callOutSize(CallBase *cb, unsigned fixed, bool var) {
    uint32_t va = 0;
    if (var)
      for (unsigned k = fixed; k < cb->arg_size(); k++) {
        uint64_t sz = cb->isByValArgument(k) ? SDL.getTypeAllocSize(cb->getParamByValType(k))
                                             : SDL.getTypeAllocSize(cb->getArgOperand(k)->getType());
        va = alignTo(va, 4) + alignTo(sz, 4);
      }
    uint32_t out = alignTo(va, 16);
    for (unsigned k = 0; k < fixed && k < cb->arg_size(); k++)
      if (cb->isByValArgument(k)) out = alignTo(out, 16) + SDL.getTypeAllocSize(cb->getParamByValType(k));
    return var ? std::max<uint32_t>(out, 4) : out;
  }

  // A direct call goes by the definition's shape when x32 scan saw it (sigs):
  // an implicit `int printf()` still passes printf's variadic arguments.
  std::map<std::string, std::pair<unsigned, bool>> sigs;
  const std::pair<unsigned, bool> *sigOf(CallBase *cb) {
    auto *f = dyn_cast<Function>(cb->getCalledOperand());
    if (!f || f->isIntrinsic()) return nullptr;
    auto it = sigs.find(resolveName(f));
    return it == sigs.end() ? nullptr : &it->second;
  }
  std::string resolveName(Function *f) {  // the name the definition is known by everywhere
    return f->hasLocalLinkage() ? key(f) : symName(f, in);
  }
  // A call with no prototype in scope (C's `f()`: `(...)` with no fixed parameter) to a function scan did not
  // see (an overlay trampoline, a function pointer) is a plain call: C calls a variadic function only through
  // its prototype.  menu_1.c's func_A1A548(itemId) got a pointer to its arguments as the item.
  bool unprototyped(CallBase *cb) {
    if (sigOf(cb)) return false;
    auto *f = dyn_cast<Function>(cb->getCalledOperand());
    if (f && f->isIntrinsic()) return false;
    FunctionType *ft = f ? f->getFunctionType() : cb->getFunctionType();
    return ft->isVarArg() && ft->getNumParams() == 0;
  }
  unsigned fixedParams(CallBase *cb) {
    FunctionType *ft = cb->getFunctionType();
    if (auto *s = sigOf(cb)) return s->second ? std::min<unsigned>(s->first, cb->arg_size()) : cb->arg_size();
    if (unprototyped(cb)) return cb->arg_size();
    if (auto *f = dyn_cast<Function>(cb->getCalledOperand()))
      if (!f->isIntrinsic() && f->isVarArg() != ft->isVarArg()) return f->getFunctionType()->getNumParams();
    return ft->isVarArg() ? ft->getNumParams() : cb->arg_size();
  }
  bool isVarCall(CallBase *cb) {
    if (auto *s = sigOf(cb)) return s->second;
    if (unprototyped(cb)) return false;
    if (auto *f = dyn_cast<Function>(cb->getCalledOperand()))
      if (!f->isIntrinsic()) return f->isVarArg();
    return cb->getFunctionType()->isVarArg();
  }

  void lowerFunction(Function &sf) {
    SF = &sf;
    DF = fns[key(&sf)];
    vm.clear();
    natm.clear();
    natOnly.clear();
    bbm.clear();
    lastBB.clear();
    slot.clear();
    phis.clear();
    removeUnreachableBlocks(sf);

    // frame: every alloca, and the outgoing area of the biggest call
    uint32_t frame = 0, maxAlign = 16;
    outSize = 0;
    for (BasicBlock &bb : sf)
      for (Instruction &i : bb) {
        if (auto *cb = dyn_cast<CallBase>(&i)) {
          if (auto *f = dyn_cast<Function>(cb->getCalledOperand()))
            if (f->isIntrinsic() || isNative(symName(f, in))) continue;
          outSize = std::max(outSize, callOutSize(cb, fixedParams(cb), isVarCall(cb)));
        }
      }
    frame = alignTo(outSize, 16);
    for (BasicBlock &bb : sf)
      for (Instruction &i : bb)
        if (auto *a = dyn_cast<AllocaInst>(&i)) {
          auto *n = dyn_cast<ConstantInt>(a->getArraySize());
          if (!n) die("dynamic alloca in " + sf.getName());
          uint64_t sz = SDL.getTypeAllocSize(a->getAllocatedType()) * n->getZExtValue();
          uint32_t al = std::max<uint32_t>(a->getAlign().value(), 4);
          maxAlign = std::max(maxAlign, al);
          frame = alignTo(frame, al);
          slot[a] = frame;
          frame += sz ? sz : 1;
        }
    frame = alignTo(frame, 16);
    bool hasFrame = frame > 0;

    BasicBlock *pro = BasicBlock::Create(C, "x32.pro", DF);
    for (BasicBlock &bb : sf) bbm[&bb] = BasicBlock::Create(C, bb.getName(), DF);
    IRBuilder<> pb(pro);
    // line tables (gdb, crash reports): the source's locations go onto what each instruction becomes
    DISubprogram *dsp = lines ? sf.getSubprogram() : nullptr;
    if (dsp) {
      DF->setSubprogram(dsp);
      pb.SetCurrentDebugLocation(DILocation::get(C, dsp->getScopeLine(), 0, dsp));
    }
    auto *ld = pb.CreateLoad(P, gBase, "base");
    ld->setMetadata(LLVMContext::MD_invariant_load, MDNode::get(C, {}));
    base = ld;
    if (hasFrame) {
      spAddr = pb.CreateIntrinsic(Intrinsic::threadlocal_address, {P}, {gSp});
      sp0 = pb.CreateLoad(I32, spAddr, "sp0");
      fp = pb.CreateAnd(pb.CreateSub(sp0, ConstantInt::get(I32, frame)), ConstantInt::get(I32, -(int64_t)maxAlign), "fp");
      pb.CreateStore(fp, spAddr);
      natfp = pb.CreateGEP(I8, base, pb.CreateZExt(fp, I64), "natfp");
    } else {
      spAddr = sp0 = fp = natfp = nullptr;
    }
    auto *br = pb.CreateBr(bbm[&sf.getEntryBlock()]);
    pb.SetInsertPoint(br);
    PB = &pb;

    // arguments
    unsigned ai = 0;
    for (Argument &a : sf.args()) {
      Value *x = DF->getArg(ai++);
      vm[&a] = a.hasByValAttr() ? x : fromAbi(pb, x, a.getType());
    }
    Value *vaArg = sf.isVarArg() ? DF->getArg(ai) : nullptr;
    this->vaArg = vaArg;

    ReversePostOrderTraversal<Function *> rpo(&sf);
    for (BasicBlock *sbb : rpo) {
      IRBuilder<> b(bbm[sbb]);
      B = &b;
      for (Instruction &i : *sbb) {
        if (dsp) b.SetCurrentDebugLocation(i.getDebugLoc() ? i.getDebugLoc() : pb.getCurrentDebugLocation());
        Value *r = lowerInst(&i);
        if (r) vm[&i] = r;
      }
      lastBB[sbb] = b.GetInsertBlock();
    }
    for (auto &[sp, dp] : phis)
      for (unsigned k = 0; k < sp->getNumIncomingValues(); k++) {
        BasicBlock *pred = sp->getIncomingBlock(k);
        if (!lastBB.count(pred)) continue;
        IRBuilder<> *save = B;
        Value *iv = v(sp->getIncomingValue(k));
        B = save;
        dp->addIncoming(iv, lastBB[pred]);
      }
    // blocks the traversal never reached (none after removeUnreachableBlocks)
    for (auto &[s, d] : bbm)
      if (d->empty()) new UnreachableInst(C, d);
    PB = nullptr;
    B = nullptr;
  }
  Value *vaArg = nullptr;
  bool lines = false;  // carry the source's line tables

  // The source was written for x86, whose stores are seen in order by every thread: a volatile flag between
  // threads (sound, disc, the game) then publishes what was written before it. arm64 keeps that only with
  // acquire loads and release stores, so a volatile access becomes one where it can be a plain atomic.
  template <class I> bool weakVolatile(I *i, Type *t) {
    if (x86 || !i->isVolatile()) return false;
    if (!t->isIntegerTy() && !t->isFloatingPointTy() && !t->isPointerTy()) return false;
    uint64_t n = SDL.getTypeStoreSize(t);
    return (n == 1 || n == 2 || n == 4) && i->getAlign().value() >= n;
  }

  // ---- instructions --------------------------------------------------------
  Value *lowerInst(Instruction *i) {
    IRBuilder<> &b = *B;
    if (auto *a = dyn_cast<AllocaInst>(i)) {
      uint32_t off = slot.lookup(a);
      IRBuilder<> &p = *PB;
      Value *r = p.CreateAdd(fp, ConstantInt::get(I32, off), a->getName());
      natm[r] = p.CreateGEP(I8, natfp, ConstantInt::get(I64, off));
      return r;
    }
    if (auto *l = dyn_cast<LoadInst>(i)) {
      Value *ptr = addrOf(l->getPointerOperand());
      auto *n = b.CreateAlignedLoad(tm(l->getType()), ptr, l->isAtomic() ? l->getAlign() : winAlign(l->getAlign()),
                                    l->isVolatile(), l->getName());
      if (l->isAtomic()) n->setAtomic(l->getOrdering(), l->getSyncScopeID());
      else if (weakVolatile(l, l->getType())) n->setAtomic(AtomicOrdering::Acquire);
      return n;
    }
    if (auto *s = dyn_cast<StoreInst>(i)) {
      Value *val = v(s->getValueOperand());
      Value *ptr = addrOf(s->getPointerOperand());
      auto *n = b.CreateAlignedStore(val, ptr, s->isAtomic() ? s->getAlign() : winAlign(s->getAlign()), s->isVolatile());
      if (s->isAtomic()) n->setAtomic(s->getOrdering(), s->getSyncScopeID());
      else if (weakVolatile(s, s->getValueOperand()->getType())) n->setAtomic(AtomicOrdering::Release);
      return nullptr;
    }
    if (auto *g = dyn_cast<GEPOperator>(i)) return lowerGEP(g);
    if (auto *c = dyn_cast<CallBase>(i)) return lowerCall(c);
    if (auto *r = dyn_cast<ReturnInst>(i)) {
      if (sp0) b.CreateStore(sp0, spAddr);
      if (!r->getReturnValue() || DF->getReturnType()->isVoidTy()) {
        b.CreateRetVoid();
      } else {
        b.CreateRet(toAbi(b, v(r->getReturnValue()), r->getReturnValue()->getType(),
                          SF->getAttributes().hasRetAttr(Attribute::SExt)));
      }
      return nullptr;
    }
    if (auto *p = dyn_cast<PHINode>(i)) {
      auto *n = b.CreatePHI(tm(p->getType()), p->getNumIncomingValues(), p->getName());
      phis.push_back({p, n});
      return n;
    }
    if (auto *br = dyn_cast<BranchInst>(i)) {
      if (br->isConditional())
        b.CreateCondBr(v(br->getCondition()), bbm[br->getSuccessor(0)], bbm[br->getSuccessor(1)]);
      else
        b.CreateBr(bbm[br->getSuccessor(0)]);
      return nullptr;
    }
    if (auto *sw = dyn_cast<SwitchInst>(i)) {
      auto *n = b.CreateSwitch(v(sw->getCondition()), bbm[sw->getDefaultDest()], sw->getNumCases());
      for (auto &cs : sw->cases()) n->addCase(cs.getCaseValue(), bbm[cs.getCaseSuccessor()]);
      return nullptr;
    }
    if (isa<UnreachableInst>(i)) {
      b.CreateUnreachable();
      return nullptr;
    }
    if (auto *c = dyn_cast<CastInst>(i)) {
      Value *x = v(c->getOperand(0));
      Type *dt = tm(c->getDestTy());
      switch (c->getOpcode()) {
        case Instruction::PtrToInt:
        case Instruction::IntToPtr: return b.CreateZExtOrTrunc(x, dt);
        case Instruction::BitCast:
        case Instruction::AddrSpaceCast:
          if (x->getType() == dt) return x;
          return b.CreateBitCast(x, dt);
        default: return b.CreateCast(c->getOpcode(), x, dt, c->getName());
      }
    }
    if (auto *s = dyn_cast<SelectInst>(i))
      return b.CreateSelect(v(s->getCondition()), v(s->getTrueValue()), v(s->getFalseValue()), s->getName());
    if (auto *f = dyn_cast<FreezeInst>(i)) return b.CreateFreeze(v(f->getOperand(0)));
    if (auto *x = dyn_cast<AtomicRMWInst>(i)) {
      auto *n = b.CreateAtomicRMW(x->getOperation(), addrOf(x->getPointerOperand()), v(x->getValOperand()),
                                  x->getAlign(), x->getOrdering(), x->getSyncScopeID());
      n->setVolatile(x->isVolatile());
      return n;
    }
    if (auto *x = dyn_cast<AtomicCmpXchgInst>(i)) {
      auto *n = b.CreateAtomicCmpXchg(addrOf(x->getPointerOperand()), v(x->getCompareOperand()),
                                      v(x->getNewValOperand()), x->getAlign(), x->getSuccessOrdering(),
                                      x->getFailureOrdering(), x->getSyncScopeID());
      n->setVolatile(x->isVolatile());
      n->setWeak(x->isWeak());
      return n;
    }
    if (auto *x = dyn_cast<InsertValueInst>(i))
      return b.CreateInsertValue(v(x->getAggregateOperand()), v(x->getInsertedValueOperand()), x->getIndices());
    if (auto *x = dyn_cast<ExtractValueInst>(i)) return b.CreateExtractValue(v(x->getAggregateOperand()), x->getIndices());
    if (auto *x = dyn_cast<InsertElementInst>(i))
      return b.CreateInsertElement(v(x->getOperand(0)), v(x->getOperand(1)), v(x->getOperand(2)));
    if (auto *x = dyn_cast<ExtractElementInst>(i)) return b.CreateExtractElement(v(x->getOperand(0)), v(x->getOperand(1)));
    if (auto *x = dyn_cast<ShuffleVectorInst>(i))
      return b.CreateShuffleVector(v(x->getOperand(0)), v(x->getOperand(1)), x->getShuffleMask());
    if (isa<BinaryOperator>(i) || isa<UnaryOperator>(i) || isa<CmpInst>(i) || isa<FenceInst>(i)) {
      Instruction *n = i->clone();
      n->dropUnknownNonDebugMetadata();
      for (unsigned k = 0; k < n->getNumOperands(); k++) n->setOperand(k, v(i->getOperand(k)));
      b.Insert(n, i->getName());
      return n;
    }
    die("cannot lower " + dump(i) + " in " + SF->getName());
  }

  // the native address a load/store/atomic goes to
  Value *addrOf(Value *sp) {
    auto it = natOnly.find(sp);
    if (it != natOnly.end()) return it->second;
    if (auto *g = dyn_cast<GlobalVariable>(sp))
      if (g->isThreadLocal()) return B->CreateIntrinsic(Intrinsic::threadlocal_address, {P}, {tlsVar(g)});
    return nat(v(sp));
  }

  Value *lowerGEP(GEPOperator *g) {
    IRBuilder<> &b = *B;
    if (auto *vt = dyn_cast<FixedVectorType>(g->getType())) {  // the vectorizer's: lane by lane in <n x i32>
      unsigned n = vt->getNumElements();
      auto *VT = FixedVectorType::get(I32, n);
      auto lanes = [&](Value *x) -> Value * {
        x = v(x);
        if (x->getType()->isVectorTy())
          return b.CreateSExtOrTrunc(x, VT);
        return b.CreateVectorSplat(n, b.CreateSExtOrTrunc(x, I32));
      };
      Value *r = lanes(g->getPointerOperand());
      for (gep_type_iterator gi = gep_type_begin(g), ge = gep_type_end(g); gi != ge; ++gi) {
        Value *idx = gi.getOperand();
        if (StructType *st = gi.getStructTypeOrNull()) {
          uint64_t f = cast<ConstantInt>(idx->getType()->isVectorTy() ? cast<Constant>(idx)->getSplatValue() : idx)
                           ->getZExtValue();
          uint64_t o = SDL.getStructLayout(st)->getElementOffset(f);
          if (o) r = b.CreateAdd(r, ConstantVector::getSplat(ElementCount::getFixed(n), ConstantInt::get(I32, o)));
          continue;
        }
        uint64_t sz = gi.getSequentialElementStride(SDL).getFixedValue();
        if (auto *c = dyn_cast<Constant>(idx))
          if (c->isNullValue()) continue;
        Value *x = lanes(idx);
        if (sz != 1) x = b.CreateMul(x, ConstantVector::getSplat(ElementCount::getFixed(n), ConstantInt::get(I32, sz)));
        r = b.CreateAdd(r, x);
      }
      return r;
    }
    SmallMapVector<Value *, APInt, 4> var;
    APInt off(32, 0);
    if (!g->collectOffset(SDL, 32, var, off)) die("GEP offset in " + SF->getName());
    Value *p = v(g->getPointerOperand());
    Value *o = ConstantInt::get(I32, off.getSExtValue());
    for (auto &[idx, scale] : var) {
      Value *x = b.CreateSExtOrTrunc(v(idx), I32);
      if (scale != 1) x = b.CreateMul(x, ConstantInt::get(I32, scale.getSExtValue()));
      o = isa<ConstantInt>(o) && cast<ConstantInt>(o)->isZero() ? x : b.CreateAdd(o, x);
    }
    if (auto *k = dyn_cast<ConstantInt>(o))
      if (k->isZero()) return p;
    Value *r = b.CreateAdd(p, o, g->getName());
    if (!natm.count(r)) {
      Value *np = nat(p);
      natm[r] = b.CreateGEP(I8, np, b.CreateSExt(o, I64));
    }
    return r;
  }

  // ---- calls ----------------------------------------------------------------
  Value *lowerCall(CallBase *cb) {
    if (isa<InvokeInst>(cb) || isa<CallBrInst>(cb)) die("invoke/callbr in " + SF->getName() + " (build with -fno-exceptions)");
    IRBuilder<> &b = *B;
    Value *callee = cb->getCalledOperand();
    FunctionType *ft = cb->getFunctionType();
    if (auto *ia = dyn_cast<InlineAsm>(callee)) return lowerAsm(cb, ia);
    Function *f = dyn_cast<Function>(callee);
    if (auto *ga = dyn_cast<GlobalAlias>(callee)) f = dyn_cast<Function>(ga->getAliaseeObject());
    if (f && f->isIntrinsic()) return lowerIntrinsic(cb, f);
    std::string name = f ? symName(f, in) : "";
    if (f && (name == "_setjmp" || name == "setjmp" || name == "sigsetjmp" || name == "__sigsetjmp"))
      return lowerSetjmp(cb);
    if (f && isNative(name)) {
      if (ft->isVarArg()) die("variadic native call " + name);
      std::vector<Value *> args;
      for (unsigned k = 0; k < cb->arg_size(); k++) args.push_back(v(cb->getArgOperand(k)));
      if (StringRef(name).ends_with("f") && floatMathViaDouble.count(name.substr(0, name.size() - 1)))
        return viaDouble(name.substr(0, name.size() - 1), args);
      FunctionCallee nf = D.getOrInsertFunction(name, nativeFT(ft));
      auto *r = b.CreateCall(nf, args);
      return ft->getReturnType()->isVoidTy() ? nullptr : r;
    }

    unsigned fixed = fixedParams(cb);
    bool var = isVarCall(cb);
    // the callee's parameter types: its definition's when it is known here
    FunctionType *cft = ft;
    if (f && f->getFunctionType()->getNumParams() == fixed) cft = f->getFunctionType();
    std::vector<Value *> args;
    uint32_t out = 0;
    // byval copies go after the variadic area
    uint32_t vaSize = 0;
    if (var)
      for (unsigned k = fixed; k < cb->arg_size(); k++) {
        uint64_t sz = cb->isByValArgument(k) ? SDL.getTypeAllocSize(cb->getParamByValType(k))
                                             : SDL.getTypeAllocSize(cb->getArgOperand(k)->getType());
        vaSize = alignTo(vaSize, 4) + alignTo(sz, 4);
      }
    out = alignTo(vaSize, 16);
    for (unsigned k = 0; k < fixed && k < cb->arg_size(); k++) {
      Value *a = cb->getArgOperand(k);
      if (cb->isByValArgument(k)) {
        Type *t = cb->getParamByValType(k);
        uint64_t sz = SDL.getTypeAllocSize(t);
        out = alignTo(out, 16);
        if (!fp) die("byval without a frame");
        Value *dst = b.CreateGEP(I8, natfp, ConstantInt::get(I64, out));
        b.CreateMemCpy(dst, Align(4), addrOf(a), Align(4), sz);
        args.push_back(b.CreateAdd(fp, ConstantInt::get(I32, out)));
        out += sz;
        continue;
      }
      Type *pt = k < cft->getNumParams() ? cft->getParamType(k) : a->getType();
      Value *x = v(a);
      if (pt != a->getType()) {  // a mismatched prototype: reinterpret as i386 would
        x = coerce(b, x, a->getType(), pt);
      }
      args.push_back(toAbi(b, x, pt, cb->paramHasAttr(k, Attribute::SExt)));
    }
    if (var) {
      uint32_t o = 0;
      for (unsigned k = fixed; k < cb->arg_size(); k++) {
        Value *a = cb->getArgOperand(k);
        o = alignTo(o, 4);
        Value *dst = b.CreateGEP(I8, natfp, ConstantInt::get(I64, o));
        if (cb->isByValArgument(k)) {
          uint64_t sz = SDL.getTypeAllocSize(cb->getParamByValType(k));
          b.CreateMemCpy(dst, Align(4), addrOf(a), Align(4), sz);
          o += alignTo(sz, 4);
        } else {
          b.CreateAlignedStore(v(a), dst, Align(4));
          o += alignTo(SDL.getTypeAllocSize(a->getType()), 4);
        }
      }
      if (!fp) die("variadic call without a frame");
      args.push_back(fp);
    }
    // the callee's x32 type, from what the call passes
    std::vector<Type *> pts;
    for (Value *a : args) pts.push_back(a->getType());
    Type *rt = abiTy(ft->getReturnType());
    FunctionType *aft = FunctionType::get(rt, pts, false);
    Value *target;
    if (f) {
      FunctionType *dft = abiFT(f->getFunctionType());
      target = fnFor(key(f), dft);
    } else {
      target = dispatch(v(callee));
    }
    CallInst *r = b.CreateCall(aft, target, args);
    if (cb->doesNotReturn()) r->setDoesNotReturn();
    if (ft->getReturnType()->isVoidTy()) return nullptr;
    return fromAbi(b, r, ft->getReturnType());
  }

  // bits of one type read as another (a call through a mismatched prototype)
  Value *coerce(IRBuilder<> &b, Value *x, Type *from, Type *to) {
    Type *tf = tm(from), *tt = tm(to);
    if (tf == tt) return x;
    unsigned bf = SDL.getTypeSizeInBits(from), bt = SDL.getTypeSizeInBits(to);
    Value *i = tf->isIntegerTy() ? x : b.CreateBitCast(x, IntegerType::get(C, bf));
    i = b.CreateZExtOrTrunc(i, IntegerType::get(C, bt));
    return tt->isIntegerTy() ? i : b.CreateBitCast(i, tt);
  }

  Value *dispatch(Value *tok) {
    IRBuilder<> &b = *B;
    b.CreateStore(tok, gLastTok);
    Value *i = b.CreateSub(tok, ConstantInt::get(I32, kTokenBase));
    Value *r = b.CreateIntrinsic(Intrinsic::fshr, {I32}, {i, i, ConstantInt::get(I32, 4)});
    auto *n = b.CreateLoad(I32, gNFn);
    n->setMetadata(LLVMContext::MD_invariant_load, MDNode::get(C, {}));
    Value *ok = b.CreateICmpULT(r, n);
    Value *idx = b.CreateSelect(ok, r, ConstantInt::get(I32, 0));
    auto *fn = b.CreateLoad(P, b.CreateGEP(P, gFnTab, b.CreateZExt(idx, I64)));
    fn->setMetadata(LLVMContext::MD_invariant_load, MDNode::get(C, {}));
    if (!fBad) fBad = Function::Create(FunctionType::get(Void, false), GlobalValue::ExternalLinkage, "x32_bad_call", D);
    return b.CreateSelect(ok, fn, fBad);
  }

  Value *lowerSetjmp(CallBase *cb) {
    IRBuilder<> &b = *B;
    // the native jmp_buf lives in this function's native frame, as long as a
    // longjmp to it may come; x32h_jmpbuf_set notes it (and the shadow stack
    // pointer) in the x32 jmp_buf for x32h_longjmp
    BasicBlock &entry = DF->getEntryBlock();
    IRBuilder<> eb(&entry, entry.getFirstInsertionPt());
    AllocaInst *nb = eb.CreateAlloca(ArrayType::get(I8, 512), nullptr, "jmpbuf");
    nb->setAlignment(Align(16));
    FunctionCallee jb = D.getOrInsertFunction("x32h_jmpbuf_set", FunctionType::get(Void, {I32, P}, false));
    b.CreateCall(jb, {v(cb->getArgOperand(0)), nb});
    // the Windows C runtime's _setjmp (UCRT's, as MinGW links it) takes the frame to unwind to as a second
    // argument: none (as MinGW's own setjmp.h passes without SEH), so that
    // x32h_longjmp restores the registers without an SEH unwind (lowered frames have no handlers)
    bool win = Triple(D.getTargetTriple()).isOSWindows();
    FunctionCallee sj = D.getOrInsertFunction("_setjmp", win ? FunctionType::get(I32, {P, P}, false)
                                                             : FunctionType::get(I32, {P}, false));
    if (auto *f = dyn_cast<Function>(sj.getCallee())) f->addFnAttr(Attribute::ReturnsTwice);
    CallInst *r = win ? b.CreateCall(sj, {nb, ConstantPointerNull::get(cast<PointerType>(P))}) : b.CreateCall(sj, {nb});
    r->addFnAttr(Attribute::ReturnsTwice);
    return r;
  }

  Value *lowerAsm(CallBase *cb, InlineAsm *ia) {
    IRBuilder<> &b = *B;
    std::string cons = ia->getConstraintString().str();
    if (!x86) {
      for (const char *k : {",~{dirflag}", ",~{fpsr}", ",~{flags}", "~{dirflag},", "~{fpsr},", "~{flags},", "~{memory}"}) {
        size_t p;
        while ((p = cons.find(k)) != std::string::npos) cons.erase(p, strlen(k));
      }
      // dr_flac's two x86 instructions: cpuid finds no features (so it never takes its lzcnt path),
      // and lzcnt (written "rep; bsr") counts the leading zeros
      std::string s = ia->getAsmString().str();
      if (s == "cpuid") return Constant::getNullValue(nativeFT(cb->getFunctionType())->getReturnType());
      if (s.rfind("rep; bsr", 0) == 0)
        return b.CreateBinaryIntrinsic(Intrinsic::ctlz, v(cb->getArgOperand(0)), b.getFalse());
      if (!s.empty()) die("inline asm '" + s + "' in " + SF->getName());
    }
    FunctionType *ft = nativeFT(cb->getFunctionType());
    InlineAsm *n = InlineAsm::get(ft, ia->getAsmString(), cons, ia->hasSideEffects(), ia->isAlignStack(), ia->getDialect());
    std::vector<Value *> args;
    for (unsigned k = 0; k < cb->arg_size(); k++) args.push_back(v(cb->getArgOperand(k)));
    CallInst *r = b.CreateCall(ft, n, args);
    return ft->getReturnType()->isVoidTy() ? nullptr : r;
  }

  // The SSE intrinsics the source uses (VU0/VU1, the GS bridge, IPU), for targets without them: plain IR with
  // the x86 results, NaNs, saturation and out-of-range conversions included.  MXCSR is the host's
  // (x32h_ldmxcsr / x32h_stmxcsr: rounding and flush-to-zero in the target's own register).
  Value *lowerX86(CallBase *cb, StringRef n) {
    IRBuilder<> &b = *B;
    auto arg = [&](unsigned k) { return v(cb->getArgOperand(k)); };
    auto minmax = [&](Value *x, Value *y, bool mx) {  // x86: the second operand unless x is strictly less (more)
      return b.CreateSelect(mx ? b.CreateFCmpOGT(x, y) : b.CreateFCmpOLT(x, y), x, y);
    };
    auto pack = [&](Type *to, int64_t lo, int64_t hi) {  // both halves, saturated, narrowed
      Value *x = arg(0), *y = arg(1);
      unsigned k = cast<FixedVectorType>(x->getType())->getNumElements();
      SmallVector<int, 16> idx;
      for (unsigned i = 0; i < 2 * k; i++) idx.push_back(i);
      Value *c = b.CreateShuffleVector(x, y, idx);
      Type *t = c->getType();
      c = b.CreateBinaryIntrinsic(Intrinsic::smax, c, ConstantInt::getSigned(t, lo));
      c = b.CreateBinaryIntrinsic(Intrinsic::smin, c, ConstantInt::getSigned(t, hi));
      return b.CreateTrunc(c, to);
    };
    auto cvt = [&](Value *x) {  // cvt(t)ps2dq: NaN and out of range give 0x80000000
      Type *it = cb->getType();
      Value *r = b.CreateIntrinsic(Intrinsic::fptosi_sat, {it, x->getType()}, {x});
      Value *bad = b.CreateFCmpUGE(x, ConstantFP::get(x->getType(), 2147483648.0));
      return b.CreateSelect(bad, ConstantInt::get(it, 0x80000000u), r);
    };
    if (n == "llvm.x86.sse.min.ps" || n == "llvm.x86.sse.max.ps") return minmax(arg(0), arg(1), n.ends_with("max.ps"));
    if (n == "llvm.x86.sse.min.ss" || n == "llvm.x86.sse.max.ss") {
      Value *x = arg(0), *y = arg(1);
      Value *r = minmax(b.CreateExtractElement(x, uint64_t(0)), b.CreateExtractElement(y, uint64_t(0)), n.ends_with("max.ss"));
      return b.CreateInsertElement(x, r, uint64_t(0));
    }
    if (n == "llvm.x86.sse41.blendvps" || n == "llvm.x86.sse41.pblendvb") {  // the mask's sign bits choose the second
      Value *m = arg(2);
      Type *mt = m->getType();
      if (!mt->isIntOrIntVectorTy())
        m = b.CreateBitCast(m, VectorType::getInteger(cast<VectorType>(mt)));
      return b.CreateSelect(b.CreateICmpSLT(m, Constant::getNullValue(m->getType())), arg(1), arg(0));
    }
    if (n == "llvm.x86.sse41.ptestz") {
      Type *w = IntegerType::get(C, 128);
      Value *a = b.CreateAnd(b.CreateBitCast(arg(0), w), b.CreateBitCast(arg(1), w));
      return b.CreateZExt(b.CreateICmpEQ(a, ConstantInt::get(w, 0)), I32);
    }
    if (n == "llvm.x86.sse2.pslli.d") {  // counts past 31 clear the lanes
      Value *x = arg(0), *c = arg(1);
      Value *s = b.CreateShl(x, b.CreateVectorSplat(4, c));
      return b.CreateSelect(b.CreateICmpULT(c, ConstantInt::get(I32, 32)), s, Constant::getNullValue(x->getType()));
    }
    if (n == "llvm.x86.sse2.cvttps2dq") return cvt(arg(0));
    if (n == "llvm.x86.sse2.cvtps2dq") return cvt(b.CreateUnaryIntrinsic(Intrinsic::rint, arg(0)));
    if (n == "llvm.x86.sse2.packssdw.128") return pack(cb->getType(), -32768, 32767);
    if (n == "llvm.x86.sse2.packsswb.128") return pack(cb->getType(), -128, 127);
    if (n == "llvm.x86.sse41.packusdw") return pack(cb->getType(), 0, 65535);
    if (n == "llvm.x86.sse.ldmxcsr") {
      Value *x = b.CreateAlignedLoad(I32, addrOf(cb->getArgOperand(0)), Align(4));
      b.CreateCall(D.getOrInsertFunction("x32h_ldmxcsr", FunctionType::get(Void, {I32}, false)), {x});
      return nullptr;
    }
    if (n == "llvm.x86.sse.stmxcsr") {
      Value *x = b.CreateCall(D.getOrInsertFunction("x32h_stmxcsr", FunctionType::get(I32, {}, false)));
      b.CreateAlignedStore(x, addrOf(cb->getArgOperand(0)), Align(4));
      return nullptr;
    }
    die("x86 intrinsic " + n.str() + " in " + SF->getName() + ": no translation for this target");
  }

  Value *lowerIntrinsic(CallBase *cb, Function *f) {
    IRBuilder<> &b = *B;
    Intrinsic::ID id = f->getIntrinsicID();
    auto arg = [&](unsigned k) { return v(cb->getArgOperand(k)); };
    if (!x86 && f->getName().starts_with("llvm.x86.")) return lowerX86(cb, f->getName());
    switch (id) {
      case Intrinsic::lifetime_start:
      case Intrinsic::lifetime_end:
      case Intrinsic::dbg_declare:
      case Intrinsic::dbg_value:
      case Intrinsic::dbg_label:
      case Intrinsic::experimental_noalias_scope_decl:
      case Intrinsic::invariant_end:
      case Intrinsic::prefetch:
      case Intrinsic::vaend:
      case Intrinsic::donothing:
      case Intrinsic::var_annotation:
      case Intrinsic::sideeffect:
        return nullptr;
      case Intrinsic::assume:
        if (cb->getNumOperandBundles()) return nullptr;
        b.CreateAssumption(arg(0));
        return nullptr;
      case Intrinsic::invariant_start: return UndefValue::get(P);
      case Intrinsic::memcpy:
      case Intrinsic::memcpy_inline:
      case Intrinsic::memmove: {
        auto *m = cast<MemTransferInst>(cb);
        Value *len = b.CreateZExt(arg(2), I64);
        if (id == Intrinsic::memmove)
          b.CreateMemMove(addrOf(m->getRawDest()), winAlign(m->getDestAlign()), addrOf(m->getRawSource()),
                          winAlign(m->getSourceAlign()), len, m->isVolatile());
        else
          b.CreateMemCpy(addrOf(m->getRawDest()), winAlign(m->getDestAlign()), addrOf(m->getRawSource()),
                         winAlign(m->getSourceAlign()), len, m->isVolatile());
        return nullptr;
      }
      case Intrinsic::memset:
      case Intrinsic::memset_inline: {
        auto *m = cast<MemSetInst>(cb);
        b.CreateMemSet(addrOf(m->getRawDest()), arg(1), b.CreateZExt(arg(2), I64), winAlign(m->getDestAlign()), m->isVolatile());
        return nullptr;
      }
      case Intrinsic::vastart: b.CreateAlignedStore(vaArg, addrOf(cb->getArgOperand(0)), Align(4)); return nullptr;
      case Intrinsic::vacopy: {
        Value *x = b.CreateAlignedLoad(I32, addrOf(cb->getArgOperand(1)), Align(4));
        b.CreateAlignedStore(x, addrOf(cb->getArgOperand(0)), Align(4));
        return nullptr;
      }
      case Intrinsic::threadlocal_address: {
        auto *g = cast<GlobalVariable>(cb->getArgOperand(0));
        Value *r = b.CreateIntrinsic(Intrinsic::threadlocal_address, {P}, {tlsVar(g)});
        natOnly[cb] = r;
        return UndefValue::get(I32);  // only loads and stores may use it (addrOf)
      }
      case Intrinsic::returnaddress: return ConstantInt::get(I32, 0);
      case Intrinsic::frameaddress: {
        // no frame chain in the window: a frame record {next 0, return 0} just
        // below the shadow stack, which ends any frame-pointer walk at once
        Value *sp = b.CreateLoad(I32, b.CreateIntrinsic(Intrinsic::threadlocal_address, {P}, {gSp}));
        Value *r = b.CreateSub(sp, ConstantInt::get(I32, 16));
        b.CreateAlignedStore(ConstantInt::get(I64, 0), b.CreateGEP(I8, base, b.CreateZExt(r, I64)), Align(4));
        return r;
      }
      case Intrinsic::objectsize: {
        bool min = cast<ConstantInt>(cb->getArgOperand(1))->isOne();
        return ConstantInt::get(tm(cb->getType()), min ? 0 : -1);
      }
      case Intrinsic::is_constant: return ConstantInt::getFalse(C);
      case Intrinsic::ptrmask: return b.CreateAnd(arg(0), b.CreateZExtOrTrunc(arg(1), I32));
      case Intrinsic::stacksave:
      case Intrinsic::stackrestore: die("stacksave/stackrestore in " + SF->getName());
      default: break;
    }
    // everything else: the same intrinsic on the translated types; pointer
    // arguments (x86 ldmxcsr and the like) get native addresses
    SmallVector<Type *, 4> ov;
    if (Intrinsic::isOverloaded(id)) {
      if (!Intrinsic::isSignatureValid(f, ov)) die("intrinsic signature " + f->getName());
      for (Type *&t : ov) {
        if (hasPtr(t)) die("intrinsic over pointers: " + f->getName() + " in " + SF->getName());
        t = tm(t);
      }
    }
    if (!x86 && f->getName().starts_with("llvm.x86.")) return lowerX86(cb, f);
    if (cb->getType()->isFloatTy()) {  // llvm.sin.f32 and the like: libm's float functions, as above
      StringRef base = f->getName().drop_front(5).split('.').first;
      if (floatMathViaDouble.count(base.str())) {
        std::vector<Value *> args;
        for (unsigned k = 0; k < cb->arg_size(); k++) args.push_back(v(cb->getArgOperand(k)));
        return viaDouble(base.str(), args);
      }
    }
    Function *nf = Intrinsic::getOrInsertDeclaration(&D, id, ov);
    std::vector<Value *> args;
    for (unsigned k = 0; k < cb->arg_size(); k++) {
      Value *a = cb->getArgOperand(k);
      args.push_back(a->getType()->isPointerTy() ? addrOf(a) : v(a));
    }
    CallInst *r = b.CreateCall(nf, args);
    return cb->getType()->isVoidTy() ? nullptr : r;
  }

  // fn(args) of floats as (float)fn((double)args): the native double function (floatMathViaDouble)
  Value *viaDouble(const std::string &fn, const std::vector<Value *> &args) {
    IRBuilder<> &b = *B;
    Type *d = b.getDoubleTy();
    std::vector<Value *> da;
    for (Value *a : args) da.push_back(b.CreateFPExt(a, d));
    FunctionCallee nf = D.getOrInsertFunction(fn, FunctionType::get(d, std::vector<Type *>(da.size(), d), false));
    return b.CreateFPTrunc(b.CreateCall(nf, da), b.getFloatTy());
  }

  // x86 SSE intrinsics on a target without them: the same results in generic IR
  Value *lowerX86(CallBase *cb, Function *f) {
    IRBuilder<> &b = *B;
    StringRef n = f->getName();
    auto arg = [&](unsigned k) { return v(cb->getArgOperand(k)); };
    if (n == "llvm.x86.sse.min.ps" || n == "llvm.x86.sse.max.ps") {  // a < b ? a : b, NaN -> b
      Value *x = arg(0), *y = arg(1);
      Value *c = n.ends_with("min.ps") ? b.CreateFCmpOLT(x, y) : b.CreateFCmpOGT(x, y);
      return b.CreateSelect(c, x, y);
    }
    if (n == "llvm.x86.sse.min.ss" || n == "llvm.x86.sse.max.ss") {
      Value *x = arg(0), *y = arg(1);
      Value *x0 = b.CreateExtractElement(x, (uint64_t)0), *y0 = b.CreateExtractElement(y, (uint64_t)0);
      Value *c = n.ends_with("min.ss") ? b.CreateFCmpOLT(x0, y0) : b.CreateFCmpOGT(x0, y0);
      return b.CreateInsertElement(x, b.CreateSelect(c, x0, y0), (uint64_t)0);
    }
    if (n == "llvm.x86.sse2.cvttps2dq" || n == "llvm.x86.sse2.cvtps2dq") {  // out of range -> INT_MIN
      Value *x = arg(0);
      if (n.ends_with("cvtps2dq")) x = b.CreateUnaryIntrinsic(Intrinsic::rint, x);
      Type *vi = cb->getType();
      Value *lim = ConstantFP::get(x->getType(), 2147483648.0);
      Value *ok = b.CreateAnd(b.CreateFCmpOLT(x, lim), b.CreateFCmpOGE(x, b.CreateFNeg(lim)));
      Value *safe = b.CreateSelect(ok, x, ConstantFP::get(x->getType(), 0.0));
      return b.CreateSelect(ok, b.CreateFPToSI(safe, vi), ConstantInt::get(vi, 0x80000000u));
    }
    if (n == "llvm.x86.sse41.pblendvb" || n == "llvm.x86.sse41.blendvps") {  // by each mask element's sign bit
      Value *x = arg(0), *y = arg(1), *m = arg(2);
      Type *vt = m->getType();
      Value *mi = vt->isFPOrFPVectorTy() ? b.CreateBitCast(m, VectorType::getInteger(cast<VectorType>(vt))) : m;
      Value *c = b.CreateICmpSLT(mi, Constant::getNullValue(mi->getType()));
      return b.CreateSelect(c, y, x);
    }
    if (n == "llvm.x86.sse2.packssdw.128" || n == "llvm.x86.sse2.packsswb.128") {
      bool w = n.contains("packssdw");
      Value *x = arg(0), *y = arg(1);
      unsigned ne = w ? 4 : 8;
      Type *it = w ? Type::getInt16Ty(C) : I8;
      int64_t lo = w ? -32768 : -128, hi = w ? 32767 : 127;
      auto sat = [&](Value *z) {
        Type *zt = z->getType();
        z = b.CreateBinaryIntrinsic(Intrinsic::smax, z, ConstantInt::get(zt, lo));
        z = b.CreateBinaryIntrinsic(Intrinsic::smin, z, ConstantInt::get(zt, hi));
        return b.CreateTrunc(z, VectorType::get(it, ElementCount::getFixed(ne)));
      };
      SmallVector<int, 16> mask;
      for (unsigned k = 0; k < 2 * ne; k++) mask.push_back(k);
      return b.CreateShuffleVector(sat(x), sat(y), mask);
    }
    if (n == "llvm.x86.sse.ldmxcsr" || n == "llvm.x86.sse.stmxcsr") {
      FunctionCallee h = D.getOrInsertFunction(n.ends_with("ldmxcsr") ? "x32h_ldmxcsr" : "x32h_stmxcsr",
                                               FunctionType::get(Void, {I32}, false));
      b.CreateCall(h, {arg(0)});
      return nullptr;
    }
    die("no generic form of " + n + " in " + SF->getName());
  }
};

static void initTargets() {
  static bool done = false;
  if (done) return;
  InitializeAllTargetInfos();
  InitializeAllTargets();
  InitializeAllTargetMCs();
  InitializeAllAsmPrinters();
  InitializeAllAsmParsers();
  done = true;
}

std::unique_ptr<TargetMachine> makeTM(const std::string &triple) {
  initTargets();
  std::string err;
  Triple tt(triple);
  const Target *t = TargetRegistry::lookupTarget(tt, err);
  if (!t) die(err);
  TargetOptions opt;
  opt.AllowFPOpFusion = FPOpFusion::Strict;  // a*b+c rounds twice, as on the x86 builds (arm64 would fuse it)
  bool arm = tt.isAArch64();
  if (arm) {  // LLVM 23's loop strength reduction never ends on a loop of ov02's UmnMailFolderSet for arm64
    const char *av[] = {"x32", "-disable-lsr"};
    cl::ParseCommandLineOptions(2, av);
  }
  std::unique_ptr<TargetMachine> tm(t->createTargetMachine(tt, arm ? "apple-m1" : "x86-64-v2", "", opt,
                                                           Reloc::PIC_, std::nullopt, CodeGenOptLevel::Default));
  return tm;
}

// -O0..-O3, as the normal build compiles the file (its compile database), so both builds are optimized alike
OptimizationLevel optLevel(const std::string &a) {
  static const OptimizationLevel lv[] = {OptimizationLevel::O0, OptimizationLevel::O1, OptimizationLevel::O2,
                                         OptimizationLevel::O3};
  if (a.size() != 3 || a[2] < '0' || a[2] > '3') die("bad level " + a);
  return lv[a[2] - '0'];
}

void optimizeAndEmit(Module &m, TargetMachine &tm, const std::string &out, const std::string &ll,
                     OptimizationLevel level) {
  if (verifyModule(m, &errs())) die("invalid native module " + m.getName());
  LoopAnalysisManager lam;
  FunctionAnalysisManager fam;
  CGSCCAnalysisManager cam;
  ModuleAnalysisManager mam;
  PassBuilder pb(&tm);
  pb.registerModuleAnalyses(mam);
  pb.registerCGSCCAnalyses(cam);
  pb.registerFunctionAnalyses(fam);
  pb.registerLoopAnalyses(lam);
  pb.crossRegisterProxies(lam, fam, cam, mam);
  ModulePassManager mpm = level == OptimizationLevel::O0 ? pb.buildO0DefaultPipeline(level)
                                                         : pb.buildPerModuleDefaultPipeline(level);
  mpm.run(m, mam);
  if (!ll.empty()) {
    std::error_code ec;
    raw_fd_ostream os(ll, ec);
    m.print(os, nullptr);
  }
  std::error_code ec;
  raw_fd_ostream os(out, ec, sys::fs::OF_None);
  if (ec) die("cannot write " + out);
  legacy::PassManager pm;
  if (tm.addPassesToEmitFile(pm, os, nullptr, CodeGenFileType::ObjectFile)) die("cannot emit objects");
  pm.run(m);
}

// x32 opt <in.bc> -o <out.bc> [--keep] [-O<n>]: clang's IR (emitted with -femit-all-decls and
// no optimization) optimized as for the 32-bit build.  --keep keeps every
// file-local definition, as GCC's -fkeep-static-functions does: the data
// tables and config/symbols name statics the C itself never uses.
int optMain(int argc, char **argv) {
  std::string in, out;
  bool keep = false;
  OptimizationLevel level = OptimizationLevel::O2;
  for (int i = 2; i < argc; i++) {
    std::string a = argv[i];
    if (a == "-o") out = argv[++i];
    else if (a == "--keep") keep = true;
    else if (a.rfind("-O", 0) == 0) level = optLevel(a);
    else in = a;
  }
  LLVMContext ctx;
  SMDiagnostic diag;
  std::unique_ptr<Module> m = parseIRFile(in, diag, ctx);
  if (!m) die("cannot read " + in + ": " + diag.getMessage());
  if (keep) {
    std::vector<GlobalValue *> used;
    for (Function &f : *m)
      if (!f.isDeclaration() && f.hasLocalLinkage()) used.push_back(&f);
    for (GlobalVariable &g : m->globals())
      if (!g.isDeclaration() && g.hasLocalLinkage() && !g.getName().starts_with("llvm.") &&
          !g.getName().starts_with(".str") && !g.hasGlobalUnnamedAddr())
        used.push_back(&g);
    appendToCompilerUsed(*m, used);
  }
  initTargets();
  std::string err;
  Triple tt(m->getTargetTriple());
  const Target *t = TargetRegistry::lookupTarget(tt, err);
  if (!t) die(err);
  std::unique_ptr<TargetMachine> tm(t->createTargetMachine(tt, "i686", "", TargetOptions(), Reloc::Static, std::nullopt,
                                                           CodeGenOptLevel::Default));
  LoopAnalysisManager lam;
  FunctionAnalysisManager fam;
  CGSCCAnalysisManager cam;
  ModuleAnalysisManager mam;
  PassBuilder pb(tm.get());
  pb.registerModuleAnalyses(mam);
  pb.registerCGSCCAnalyses(cam);
  pb.registerFunctionAnalyses(fam);
  pb.registerLoopAnalyses(lam);
  pb.crossRegisterProxies(lam, fam, cam, mam);
  ModulePassManager mpm = level == OptimizationLevel::O0 ? pb.buildO0DefaultPipeline(level)
                                                         : pb.buildPerModuleDefaultPipeline(level);
  mpm.run(*m, mam);
  if (verifyModule(*m, &errs())) die("invalid module after optimizing " + in);
  std::error_code ec;
  raw_fd_ostream os(out, ec, sys::fs::OF_None);
  if (ec) die("cannot write " + out);
  WriteBitcodeToFile(*m, os);
  return 0;
}

int lowerMain(int argc, char **argv) {
  std::string triple, list, out, ll, sigsFile;
  int index = -1;
  OptimizationLevel level = OptimizationLevel::O2;
  for (int i = 2; i < argc; i++) {
    std::string a = argv[i];
    if (a == "--target") triple = argv[++i];
    else if (a == "--list") list = argv[++i];
    else if (a == "--index") index = atoi(argv[++i]);
    else if (a == "-o") out = argv[++i];
    else if (a == "--ll") ll = argv[++i];
    else if (a == "--sigs") sigsFile = argv[++i];
    else if (a.rfind("-O", 0) == 0) level = optLevel(a);
    else die("unknown option " + a);
  }
  std::vector<Input> ins = readInputs(list);
  if (index < 0 || index >= (int)ins.size()) die("bad --index");
  const Input &in = ins[index];
  LLVMContext ctx;
  SMDiagnostic diag;
  std::unique_ptr<Module> src = parseIRFile(in.path, diag, ctx);
  if (!src) die("cannot read " + in.path + ": " + diag.getMessage());
  // only line tables go on (build_x32 compiles with -gline-tables-only): metadata is the context's, so the
  // locations and subprograms move to the native module as they are
  NamedMDNode *cus = src->getNamedMetadata("llvm.dbg.cu");
  bool lines = cus && cus->getNumOperands();
  if (!lines) StripDebugInfo(*src);
  std::unique_ptr<TargetMachine> tm = makeTM(triple);
  Module dst(in.path, ctx);
  dst.setTargetTriple(tm->getTargetTriple());
  dst.setDataLayout(tm->createDataLayout());
  Lower L(*src, dst, in, Triple(triple).isX86());
  if (lines) {
    L.lines = true;
    NamedMDNode *d = dst.getOrInsertNamedMetadata("llvm.dbg.cu");
    for (MDNode *cu : cus->operands()) d->addOperand(cu);
    dst.addModuleFlag(Module::Warning, "Debug Info Version", DEBUG_METADATA_VERSION);
    if (unsigned v = src->getDwarfVersion()) dst.addModuleFlag(Module::Max, "Dwarf Version", v);
  }
  if (!sigsFile.empty()) {
    FILE *sf = fopen(sigsFile.c_str(), "r");
    if (!sf) die("cannot read " + sigsFile);
    char name[4096];
    unsigned n, var;
    while (fscanf(sf, "%4095s %u %u", name, &n, &var) == 3) L.sigs[name] = {n, var != 0};
    fclose(sf);
  }

  // every definition first, with its x32 type, so calls find the right one
  std::vector<Function *> defs;
  for (Function &f : *src) {
    if (f.isDeclaration() || f.isIntrinsic()) continue;
    std::string k = keyOf(&f, in);
    Function *df = Function::Create(L.abiFT(f.getFunctionType()), GlobalValue::ExternalLinkage, "F." + k, dst);
    L.fns[k] = df;
    GlobalValue::LinkageTypes lk = f.getLinkage();
    if (f.hasLocalLinkage()) {
      df->setVisibility(GlobalValue::HiddenVisibility);  // a token may name it: x32 link's fntab
    } else if (lk == GlobalValue::LinkOnceODRLinkage || lk == GlobalValue::LinkOnceAnyLinkage) {
      // kept even when nothing here calls it: x32 link's function table may name this copy
      df->setLinkage(lk == GlobalValue::LinkOnceODRLinkage ? GlobalValue::WeakODRLinkage : GlobalValue::WeakAnyLinkage);
    } else {
      df->setLinkage(lk);
    }
    if (f.hasFnAttribute(Attribute::NoReturn)) df->addFnAttr(Attribute::NoReturn);
    if (f.hasFnAttribute(Attribute::NoInline)) df->addFnAttr(Attribute::NoInline);
    if (f.hasFnAttribute(Attribute::Cold)) df->addFnAttr(Attribute::Cold);
    df->addFnAttr(Attribute::NoUnwind);
    df->setUWTableKind(UWTableKind::Async);  // unwind tables: crash reports and gdb walk the native stack
    // Apple's arm64 ABI keeps x29 a frame record (clang's default there): macOS's backtrace follows only those
    if (Triple(triple).isOSDarwin()) df->addFnAttr("frame-pointer", "non-leaf");
    if (f.hasComdat() && (Triple(triple).isOSBinFormatELF() || Triple(triple).isOSBinFormatCOFF())) {  // one copy kept
      Comdat *c = dst.getOrInsertComdat(df->getName());
      df->setComdat(c);
    }
    defs.push_back(&f);
  }
  for (Function *f : defs) L.lowerFunction(*f);
  // thread-locals defined here
  for (GlobalVariable &g : src->globals())
    if (g.isThreadLocal() && !g.isDeclaration()) L.tlsVar(&g);
  optimizeAndEmit(dst, *tm, out, ll, level);
  return 0;
}

}  // namespace x32
