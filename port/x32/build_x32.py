#!/usr/bin/env python3
"""build_x32.py: the game as a 64-bit program (port/docs/X32.md).

Compiles every file the normal build compiles, with the same flags, to i386
LLVM IR, then lets the x32 tool lay out the data and turn each file into
native 64-bit code, and links that with the host layer.

    build_x32.py [--build port/build] [--out <build>/x32] [--target x86_64-pc-linux-gnu] [-j 7]
(the CMake option XSG_X32=ON runs it as the target xsg_x32)

For Windows, --target x86_64-w64-windows-gnu with a MinGW-w64 sysroot (--sysroot, or
XSG_MINGW_SYSROOT) makes xsg64.exe: the IR is the same Linux flavour, the host layer is
host/host_win_*.c instead of the POSIX files, the link is lld's PE one (port/docs/X32.md).

The file list and flags come from the normal build's compile database
(ninja -t compdb in --build), so the two builds always compile the same
sources.  Steps, each skipped when its inputs did not change:
  ir      clang --target=i386-pc-linux-gnu -emit-llvm, per file
  data    llvm-mc: port/data/<unit>/*.s, the IOP driver's data
  tool    the x32 tool itself (port/x32/*.cpp, against llvm-config)
  scan    x32 scan: every function's fixed argument count (for calls through
          prototypes that do not say)
  link    x32 link: symbols, data image, generated tables
  lower   x32 lower, per file -> native objects
  native  the host layer (port/x32/host) and the final link
"""
import argparse
import hashlib
import json
import os
import re
import shlex
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.dirname(HERE)
ROOT = os.path.dirname(PORT)
UNITS = ["main", "ov01", "ov02", "ov10", "ov11", "ov12"]

# target in the normal build -> (unit, group, prefix)
TARGETS = {
    "xsg_main": ("main", "game", ""),
    "xsg_ov01": ("ov01", "game", ""), "xsg_ov02": ("ov02", "game", ""), "xsg_ov10": ("ov10", "game", ""),
    "xsg_ov11": ("ov11", "game", ""), "xsg_ov12": ("ov12", "game", ""),
    "xsg_runtime": ("main", "rt", ""), "xsg_chdr": ("main", "rt", ""), "xsg_gs": ("main", "rt", ""),
    "xsg_rcheevos": ("main", "rt", ""),
    "xsg_ssd": ("main", "iop", "ssdiop_"), "xsg_rssd": ("main", "iop", "ssdiop_"),
}

# flags of the normal build that do not apply to IR for x32
DROP = {"-m32", "-g", "-MD", "-c", "-pipe"}
DROP_ARG = {"-MT", "-MF", "-o"}
# what clang needs in addition to compile what GCC accepts
CLANG_C = ["-gline-tables-only", "-Wno-error", "-w", "-Wno-implicit-function-declaration", "-Wno-int-conversion",
           "-Wno-incompatible-pointer-types", "-Wno-incompatible-function-pointer-types",
           "-Wno-return-type", "-Wno-implicit-int", "-Wno-unknown-warning-option",
           # __FILE__ (assert's messages) relative to the checkout: the 32-bit build gets it relative to its build
           # folder from Ninja, so neither program carries the build machine's paths (XSG_PACKAGED, PACKAGING.md)
           "-fmacro-prefix-map=" + ROOT + "/=",
           "-DX32_WORLD=1"]   # (x32abi.h; prof.c samples through the host)
CLANG_CXX = ["-fno-exceptions", "-fno-threadsafe-statics", "-fno-rtti"]


def log(*a):
    print("build_x32:", *a, flush=True)


def run(cmd, **kw):
    r = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **kw)
    if r.returncode:
        raise RuntimeError("%s\n%s" % (" ".join(shlex.quote(c) for c in cmd), r.stdout[-6000:]))
    return r.stdout


def stale(out, deps):
    if not os.path.exists(out):
        return True
    t = os.path.getmtime(out)
    return any(not os.path.exists(d) or os.path.getmtime(d) > t for d in deps)


def depfile_deps(d):
    if not os.path.exists(d):
        return None
    txt = open(d).read().replace("\\\n", " ")
    txt = txt.split(":", 1)[1] if ":" in txt else ""
    return [p for p in txt.split() if p != "\\"]


def write_if_changed(path, text):
    if os.path.exists(path) and open(path).read() == text:
        return
    with open(path, "w") as f:
        f.write(text)


def new_flags(bc, cmd):
    """the file was compiled with another command (the flags changed): compile it again"""
    try:
        return open(bc + ".cmd").read() != json.dumps(cmd)
    except OSError:
        return True


def tuid_of(path):
    base = re.sub(r"[^A-Za-z0-9_]", "_", os.path.basename(path))
    return "%s_%s" % (base, hashlib.sha1(path.encode()).hexdigest()[:6])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--build", default=os.path.join(PORT, "build"))
    ap.add_argument("--out", default="")
    ap.add_argument("--target", default="x86_64-pc-linux-gnu")
    ap.add_argument("-j", type=int, default=7)
    ap.add_argument("--only", default="", help="stop after this step")
    ap.add_argument("--packaged", action="store_true",
                    help="the game as an XSG_PACKAGED build has it (port/CMakeLists.txt): no build-machine folders")
    ap.add_argument("--sysroot", default=os.environ.get("XSG_MINGW_SYSROOT", ""),
                    help="Windows: the MinGW-w64 sysroot (x86_64-w64-mingw32/ and lib/gcc/ in it)")
    ap.add_argument("--rc", default="", help="Windows: a resource script for the icon, version and manifest")
    a = ap.parse_args()
    out = os.path.abspath(a.out or os.path.join(a.build, "x32"))
    os.makedirs(os.path.join(out, "bc"), exist_ok=True)
    os.makedirs(os.path.join(out, "obj"), exist_ok=True)
    os.makedirs(os.path.join(out, "data"), exist_ok=True)
    pool = ThreadPoolExecutor(a.j)
    macho = "apple" in a.target
    win = "windows" in a.target or "mingw" in a.target
    if win and not a.sysroot:
        sys.exit("build_x32: a Windows target needs --sysroot (or XSG_MINGW_SYSROOT): the MinGW-w64 sysroot")
    sysroot = ["--sysroot=" + os.path.abspath(a.sysroot)] if win else []

    # ---- tool --------------------------------------------------------------
    tool = os.path.join(out, "x32")
    srcs = [os.path.join(HERE, f) for f in ("x32.cpp", "lower.cpp", "link.cpp")]
    if stale(tool, srcs + [os.path.join(HERE, "x32.h")]):
        cxxflags = run(["llvm-config", "--cxxflags"]).split()
        ldflags = run(["llvm-config", "--ldflags", "--libs"]).split()
        objs = []
        for s in srcs:
            o = os.path.join(out, "obj", "tool_" + os.path.basename(s) + ".o")
            objs.append(o)
        list(pool.map(lambda so: run(["nice", "clang++", "-std=c++17", "-O1", "-fexceptions"] + cxxflags +
                                     ["-Wno-deprecated-declarations", "-c", so[0], "-o", so[1]]), zip(srcs, objs)))
        run(["clang++"] + objs + ldflags + ["-o", tool])
        log("tool: built")

    # ---- ir ----------------------------------------------------------------
    db = json.loads(run(["ninja", "-C", a.build, "-t", "compdb"]))
    # the sources the normal build generates (vu0gen/) and has not made yet, as in a tree that was only configured
    # (the release job's, which builds the 64-bit game for Windows): made first, by that build's own rules
    made = {l.split(":")[0] for l in run(["ninja", "-C", a.build, "-t", "targets", "all"]).splitlines()}
    gen = sorted({e["file"] for e in db if e["file"].endswith((".c", ".cpp", ".s", ".S")) and e["file"] in made
                  and not os.path.exists(os.path.join(e["directory"], e["file"]))})
    if gen:
        run(["ninja", "-C", a.build] + gen)
    inputs = []  # (kind, unit, group, tuid, prefix, path, rename)
    jobs = []
    levels = {}  # bc -> the -O the normal build gives the file: lower optimizes it the same
    for e in db:
        o = e.get("output", "")
        m = re.match(r"CMakeFiles/([^/]+)\.dir/", o)
        if not m or m.group(1) not in TARGETS or not o.endswith(".o"):
            continue
        unit, group, prefix = TARGETS[m.group(1)]
        src = e["file"]
        argv = shlex.split(e["command"])
        while argv and (argv[0].endswith("ccache")):
            argv.pop(0)
        cxx = argv[0].endswith("++") or src.endswith((".cpp", ".cc"))
        args, i = [], 1
        while i < len(argv):
            x = argv[i]
            if x in DROP_ARG:
                i += 2
                continue
            if x in DROP or x == src or x.startswith("-Wno-error=") or x.startswith("-Wl,"):
                i += 1
                continue
            if a.packaged and x.startswith("-DXSG_DEFAULT_GAME_DIR="):
                x = '-DXSG_DEFAULT_GAME_DIR=""'
            if a.packaged and x.startswith("-DXSG_DEFAULT_SHOT_DIR="):
                x = '-DXSG_DEFAULT_SHOT_DIR="shots"'
            args.append(x)
            i += 1
        tuid = tuid_of(src if not src.startswith(a.build) else o)
        bc = os.path.join(out, "bc", tuid + ".bc")
        levels[bc] = ([x for x in args if re.fullmatch(r"-O[0-3]", x)] or ["-O0"])[-1]
        keep = "-fkeep-static-functions" in args
        args = [x for x in args if x != "-fkeep-static-functions"]
        # GCC's -fkeep-static-functions: clang emits every static unoptimized, x32 opt keeps them
        raw = bc + ".raw" if keep else bc
        cmd = (["clang++" if cxx else "clang", "--target=i386-pc-linux-gnu"] + args + CLANG_C +
               (CLANG_CXX if cxx else []) +
               (["-Xclang", "-disable-llvm-passes", "-Xclang", "-femit-all-decls"] if keep else []) +
               ["-emit-llvm", "-c", src, "-o", raw, "-MD", "-MF", bc + ".d"])
        if keep:
            cmd = [cmd, [tool, "opt", "--keep", levels[bc], raw, "-o", bc]]
        rename = ["main=xsg_game_main"] if unit == "main" and group == "game" else []
        inputs.append(("bc", unit, group, tuid, prefix, bc, rename))
        deps = depfile_deps(bc + ".d")
        if deps is None or stale(bc, deps + [src]) or new_flags(bc, cmd):
            jobs.append((cmd, e["directory"], bc))
    # our own libc pieces (port/x32/libc), in the x32 world like the runtime
    libc = os.path.join(HERE, "libc")
    for f in sorted(os.listdir(libc)) if os.path.isdir(libc) else []:
        if not f.endswith((".c", ".cpp")):
            continue
        src = os.path.join(libc, f)
        cxx = f.endswith(".cpp")
        tuid = "libc_" + re.sub(r"\W", "_", f)
        bc = os.path.join(out, "bc", tuid + ".bc")
        cmd = (["clang++" if cxx else "clang", "--target=i386-pc-linux-gnu", "-O2", "-fno-pic", "-fno-stack-protector",
                "-I" + os.path.join(PORT, "runtime")] +
               (["-std=c++17"] + CLANG_CXX if cxx else ["-std=gnu11", "-fno-builtin"]) +
               ["-emit-llvm", "-c", src, "-o", bc, "-MD", "-MF", bc + ".d"])
        inputs.append(("bc", "main", "libc", tuid, "", bc, []))
        deps = depfile_deps(bc + ".d")
        if deps is None or stale(bc, deps + [src]) or new_flags(bc, cmd):
            jobs.append((cmd, out, bc))
    log("ir: %d files, %d to compile" % (len(inputs), len(jobs)))
    errs = []

    def comp(j):
        cmds, cwd, bc = j
        try:
            for cmd in (cmds if isinstance(cmds[0], list) else [cmds]):
                run(["nice", "-n", "10"] + cmd, cwd=cwd)
            write_if_changed(bc + ".cmd", json.dumps(cmds))
        except RuntimeError as ex:
            errs.append(str(ex))
    list(pool.map(comp, jobs))
    if errs:
        for x in errs[:20]:
            print(x[:3000])
        log("ir: %d files failed" % len(errs))
        sys.exit(1)
    if a.only == "ir":
        return

    # ---- data --------------------------------------------------------------
    djobs = []
    for u in UNITS:
        d = os.path.join(PORT, "data", u)
        for f in sorted(os.listdir(d)):
            if not f.endswith(".s"):
                continue
            src = os.path.join(d, f)
            obj = os.path.join(out, "data", u + "__" + f[:-2] + ".o")
            inputs.append(("obj", u, "game", "d_" + u + "_" + re.sub(r"\W", "_", f[:-2]), "", obj, []))
            if stale(obj, [src]):
                djobs.append(["llvm-mc", "-triple=i386-pc-linux-gnu", "-filetype=obj", src, "-o", obj])
    iop_s = os.path.join(PORT, "data", "iop_sound_data.S")
    iop_o = os.path.join(out, "data", "iop_sound_data.o")
    inputs.append(("obj", "main", "iop", "d_iop_sound_data", "ssdiop_", iop_o, []))
    if stale(iop_o, [iop_s]):
        djobs.append(["clang", "--target=i386-pc-linux-gnu", "-c", iop_s, "-o", iop_o])

    def asm(cmd):
        try:
            run(cmd)
        except RuntimeError as ex:
            errs.append(str(ex))
    list(pool.map(asm, djobs))
    if errs:
        for x in errs[:10]:
            print(x[:3000])
        sys.exit(1)
    log("data: %d files, %d assembled" % (sum(1 for i in inputs if i[0] == "obj"), len(djobs)))

    lst = os.path.join(out, "inputs.txt")
    write_if_changed(lst, "".join("\t".join([k, u, g, t, p or "-", path] + r) + "\n" for k, u, g, t, p, path, r in inputs))

    # ---- scan / link ---------------------------------------------------------
    sigs = os.path.join(out, "sigs.txt")
    run([tool, "scan", "--list", lst, "-o", sigs])
    gdir = os.path.join(out, "gen")
    bcs = [i[5] for i in inputs] + [lst, tool]
    if stale(os.path.join(gdir, "gen.s"), bcs) or a.only == "link":
        print(run(["nice", tool, "link", "--target", a.target, "--list", lst, "--root", ROOT,
                   "--syms", os.path.join(PORT, "data", "syms"), "--out", gdir]), end="")
    if a.only == "link":
        return

    # ---- lower -----------------------------------------------------------------
    lst2 = os.path.join(out, "inputs_gen.txt")
    allin = [i for i in inputs if i[0] == "bc"] + [("bc", "main", "gen", "gen", "", os.path.join(gdir, "gen.bc"), [])]
    write_if_changed(lst2, "".join("\t".join([k, u, g, t, p or "-", path] + r) + "\n" for k, u, g, t, p, path, r in allin))
    ljobs, nobjs = [], []
    for idx, i in enumerate(allin):
        o = os.path.join(out, "obj", i[3] + ".o")
        nobjs.append(o)
        cmd = [tool, "lower", "--target", a.target, "--list", lst2, "--index", str(idx), "--sigs", sigs,
               levels.get(i[5], "-O2"), "-o", o]
        if stale(o, [i[5], tool, sigs]) or new_flags(o, [a.target, cmd[-3]]):
            ljobs.append(cmd)

    def low(cmd):
        try:
            run(["nice", "-n", "10"] + cmd)
            with open(cmd[-1] + ".cmd", "w") as f:
                f.write(json.dumps([a.target, cmd[-3]]))
        except RuntimeError as ex:
            errs.append(str(ex))
    list(pool.map(low, ljobs))
    if errs:
        for x in errs[:20]:
            print(x[:2000])
        log("lower: %d files failed" % len(errs))
        sys.exit(1)
    log("lower: %d files, %d lowered" % (len(allin), len(ljobs)))
    if a.only == "lower":
        return

    # ---- native ----------------------------------------------------------------
    # host_win_* is the Windows host layer, which stands in for the POSIX files; the rest is shared
    host = os.path.join(HERE, "host")
    posix_only = {"host_core.c", "host_sys.c", "host_thread.c"}
    hobjs = []
    hflags = ["-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00"] if win else []
    for f in sorted(os.listdir(host)):
        if not f.endswith((".c", ".S", ".cpp")) or (f in posix_only if win else f.startswith("host_win_")):
            continue
        s = os.path.join(host, f)
        o = os.path.join(out, "obj", "host_" + f + ".o")
        hobjs.append(o)
        if stale(o, [s] + [os.path.join(host, h) for h in os.listdir(host) if h.endswith(".h")]):
            run(["clang", "--target=" + a.target] + sysroot + hflags + ["-O2", "-g", "-std=gnu11", "-Wall",
                 "-Wno-unused-function", "-I" + host, "-c", s, "-o", o])
    gs = os.path.join(out, "obj", "gen_s.o")
    run(["clang", "--target=" + a.target, "-c", os.path.join(gdir, "gen.s"), "-o", gs])
    exe = os.path.join(out, "xsg64.exe" if win else "xsg")
    if win:
        res = []
        if a.rc:
            res = [os.path.join(out, "obj", "xsg_rc.o")]
            run(["llvm-windres", "--target=pe-x86-64", "-I" + os.path.join(os.path.abspath(a.sysroot), "x86_64-w64-mingw32",
                 "include"), "-I" + os.path.dirname(os.path.abspath(a.rc)), a.rc, "-o", res[0]])
        # a console program as the 32-bit xsg.exe; 32 MB for the main thread's native stack, as Linux gives it;
        # static, so it needs no MinGW DLLs beside it.  The aliases are in gen.s (-alternatename).  --build-id: the
        # CodeView record a crash report names the build by (host_win_proc.c)
        cmd = ["clang", "--target=" + a.target] + sysroot + ["-fuse-ld=lld", "-static", "-Wl,--stack,33554432", "-Wl,--build-id"] + \
              hobjs + nobjs + [gs] + res + ["-lsynchronization", "-lws2_32", "-lwinmm", "-lshell32", "-lole32", "-lwinpthread",
                                           "-o", exe]
    elif macho:
        cmd = ["clang", "--target=" + a.target] + hobjs + nobjs + [gs, "-Wl,-alias_list," + os.path.join(gdir, "aliases.txt"),
                                                                  "-lm", "-o", exe]
    else:
        cmd = ["clang", "--target=" + a.target, "-fuse-ld=lld", "-no-pie", "-Wl,--export-dynamic", "-Wl,--build-id"] + hobjs + nobjs + \
              [gs, os.path.join(gdir, "aliases.ld"), "-lm", "-lpthread", "-ldl", "-o", exe]
    run(cmd)
    # the game starts the renderer from <its folder>/gpu/xsg-gpu: the same 64-bit renderer the 32-bit build has
    # (on Windows the package puts xsg64.exe beside xsg.exe, whose gpu\ folder it uses)
    gpu = os.path.join(out, "gpu")
    if not win and not os.path.lexists(gpu):
        os.symlink(os.path.relpath(os.path.join(os.path.abspath(a.build), "gpu"), out), gpu)
    log("native: %s" % exe)


if __name__ == "__main__":
    main()
