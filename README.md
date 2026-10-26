# Xenosaga Episode I
[![Recovered](https://img.shields.io/badge/Recovered-7%2C006%20%2F%207%2C645%20%2891.6%25%29-blue)](#progress)
[![EE](https://img.shields.io/badge/EE%20functions-97.99%25-blue)](#progress)
[![objdiff code](https://bytematch.dev/designgears/xsg-i-decomp.svg?mode=shield&label=objdiff%20code)](https://bytematch.dev/designgears/xsg-i-decomp)
[![objdiff functions](https://bytematch.dev/designgears/xsg-i-decomp.svg?mode=shield&measure=matched_functions&label=objdiff%20functions)](https://bytematch.dev/designgears/xsg-i-decomp)

> This project is developed with AI assistance.

A matching decompilation of **Xenosaga Episode I: Der Wille zur Macht**
for the PlayStation 2.

The goal is readable C source that reproduces the original machine code.
The Sony SDK and public libraries do not need to be recovered.

## Progress

<!-- coverage-report:begin -->
Recovered 7,006 of 7,645 in-scope game function(s) (91.642%).

- `exact_c` (pure C): 6,598 function(s)
- `exact_c_with_asm`: 403 function(s)
- `exact_asm`: 5 function(s)
- `exact_vu_microcode`: no accepted VU microprogram
- empty-body functions: 0 of the counted function(s) are 8-byte `jr ra; nop` bodies
- These counts come from the tracked object tables, the tracked symbol
  tables and the published source. This tree cannot check that each
  counted function matches its accepted record under its recorded
  contract, independently reviewed: config/units and config/vu-build.json are not tracked.
<!-- coverage-report:end -->

The `objdiff` badges and the ByteMatch map are stricter: they weigh code bytes, count the
unbuilt IOP modules, and give partial credit to ~230 functions that are byte-identical in the
linked build but whose original-side disassembly lacks some relocations and literal names.

| Version | Target | Functions | Progress |
| --- | --- | ---: | ---: |
| NTSC-U | `SLUS_204.69` | 3,580 / 3,671 | 97.521% |
| NTSC-U | `OV01.OVL` | 1,053 / 1,081 | 97.410% |
| NTSC-U | `OV02.OVL` | 108 / 110 | 98.182% |
| NTSC-U | `OV10.OVL` | 357 / 361 | 98.892% |
| NTSC-U | `OV11.OVL` | 137 / 139 | 98.561% |
| NTSC-U | `OV12.OVL` | 1,771 / 1,788 | 99.049% |
| NTSC-U | `SSD.IRX` | 0 / 442 | 0.000% |
| NTSC-U | `RSSD.IRX` | 0 / 53 | 0.000% |

[![Progress map](https://bytematch.dev/designgears/xsg-i-decomp.svg?w=950&h=475)](https://bytematch.dev/designgears/xsg-i-decomp)

## Building

The historical compilers are 32-bit Linux executables. On 64-bit Ubuntu,
install `libc6-i386` and `python3-venv`. On Windows, use WSL and keep the
checkout and build on a Linux filesystem: the old compilers cannot read some
Windows filesystem metadata and report `Value too large for defined data type`.

You need three things the repository does not contain: your own copy of the
game, the original toolchain, and a Python environment for the disassembler.

### 1. The originals

Extract `SLUS_204.69`, `OV01.OVL`, `OV02.OVL`, `OV10.OVL`, `OV11.OVL`,
`OV12.OVL` and the `IOP/` directory from your own disc image and put them in one
folder. `config/originals.json` names the six files with their sizes and
SHA-256; the build refuses anything else, so it tells you immediately if you
have a different release. This project reproduces the NTSC-U release.

### 2. The toolchain

`config/toolchain-identity.json`: for every compiler and
assembler it gives the version, the SHA-256 of each payload, and the provenance
needed to obtain or rebuild it. Two of the tools are patched, and both patches
are recorded there in full:

| Tool | What the build uses it for | Where it comes from |
| --- | --- | --- |
| `ee-gcc2.96-realconv-lp7` | `cc1` for the game code (Monolith) and the C runtime (newlib/libgcc) | the published `ee-gcc2.96` archive, with twelve documented patches to `cc1` (six single bytes that restore the original decimal-literal rounding, two that restore the R5900 short-loop padding, and four multi-byte alias-analysis patches, fsv1 and fsv3: `%lo`-addressed global scalars and struct-field accesses may be reordered in either direction, and a non-small-data global's memory reference gets its type's alias set) |
| `ee-gcc2.9-991111` | `cc1` for the SCE SDK libraries (Sony's own compiler; out of recovery scope, built from original assembly) | the published `ee-gcc2.9-991111` archive, unmodified |
| `ee-as-la29-vsqrt` | assembler for every game and runtime object | GNU as 2.9-ee-991111 built from the pinned `ps2-ee-toolchain` commit with the recorded five-change diff (an overlap-safe `memmove`, the `vsqrt` opcode's bits 21-22, labels left before the hazard nops `append_insn` inserts, `la` of a base register plus a 16-bit constant as one `addiu`, and an optional `-mswap-fix` flag, off by default, that lets `append_insn` fill delay slots after macro expansions; passed only to the TUs in `config/tu/as-flags.json`) |
| `ee-as-2.9-plain` | assembler for the SCE SDK objects | the same commit, unpatched |
| `ps2dev-binutils` | linker and objcopy of every image, and modern GAS for data objects and retail blobs | ps2dev binutils 2.45.1, the linker, objcopy and modern GAS |

Lay them out under one directory as `config/toolchain-identity.json`'s
`tools.<id>.dir` / `.path` say. Then:

```bash
python3 -B tools/tu/toolchain.py --check
```

It prints where it looked and what it found, and refuses with the tool's name,
both hashes and the recipe when something is missing or different.

### 3. The disassembler

```bash
python3 -m venv .venv && .venv/bin/pip install -r requirements.txt
```

### 4. Tell the build where those three are

By environment variable:

```bash
export XENO_GAME_DIR=/path/to/extracted-iso
export XENO_TOOLCHAIN_DIR=/path/to/toolchains
export XENO_SPLAT_PYTHON=$PWD/.venv/bin/python
```

or once, in `config/toolchain-local.json` (untracked):

```json
{
  "game_dir": "/path/to/extracted-iso",
  "toolchain_root": "/path/to/toolchains",
  "splat_python": "/path/to/.venv/bin/python"
}
```

Three of the tools are built from source rather than downloaded, so their bytes
depend on the host compiler. A build of the same source that assembles the same
bytes still reproduces the images: accept it one tool at a time with
`XENO_TOOLCHAIN_ALLOW=ee-as-la29-vsqrt,ee-as-2.9-plain,ps2dev-binutils`. The
build then says which check it relaxed.

### 5. Build

```bash
./configure.py      # generate every unit build directory and build.ninja
ninja               # build and compare all six originals
ninja gate          # + per-unit status and the whole-file SHA-256 gate
```

`ninja gate` writes `build/gate.json`. `"result": "pass"` means every one of the
six files came out byte for byte identical to your original.

## Contributing

Pick an object from `config/objects/<unit>.objects.json` that has no source yet,
write the C, and build: `ninja` tells you whether the file still comes out
identical. A function counts when its translation unit's source defines it in C
and the whole-file gate passes.

## License

[GNU General Public License, version 3](LICENSE). [NOTICE.md](NOTICE.md) says what it does not cover: the game itself and
third-party code.

## Acknowledgments

Thanks to the developers and contributors of the projects on which this work relies:

- [OpokXeno/xsg-i-decomp](https://github.com/OpokXeno/xsg-i-decomp), the upstream project this
  repository builds on, and its contributors (including TreeThugga, LinuxJessi and
  derwetterfrosch), whose matched functions and recovered types are ported here.
- [splat](https://github.com/ethteck/splat),
  [spimdisasm](https://github.com/Decompollaborate/spimdisasm), and
  [Rabbitizer](https://github.com/Decompollaborate/rabbitizer) for splitting and disassembly.
- [m2c](https://github.com/matt-kempster/m2c) for first-pass decompilation of MIPS
  assembly into C.
- [ps2dev/binutils-gdb](https://github.com/ps2dev/binutils-gdb) and
  [SSXModding/ps2-ee-toolchain](https://github.com/SSXModding/ps2-ee-toolchain) for EE toolchains.
- [decomp.me's compiler collection](https://github.com/decompme/compilers) for historical compiler distributions.
- [PCSX2](https://github.com/PCSX2/pcsx2) for its documented EE implementation and behavioral reference.

## Disclaimer

A legally obtained copy of the game is required. No original game binaries or
copyrighted game assets are distributed in this repository. All game rights belong
to their respective owners; this project is not affiliated with or endorsed by them.
