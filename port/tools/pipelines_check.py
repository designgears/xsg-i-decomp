"""Does the list of pipelines made ahead (port/gpu/engine/eg_warm_list.inc) still fit the program?  Run by the build
(port/gpu/CMakeLists.txt), no graphics card needed.

pipelines_check.py LIST STAMP [--strict] SPIRV...   SPIRV: the shaders' word lists (glslc -mfmt=num) and paraLLEl-GS's
banks (slangmosh.hpp).  Every name must be one the sources give eg::warm::Name, and every '?' entry's shaders (by
Granite's Shader::hash, an FNV-1 of the words) must be among SPIRV: the program finds them by hash at the start and
drops, unseen, what is not there, so those pipelines are made in play, a stutter on a player's first run.  Names stay
good when a shader changes: the state in the list is all the C++'s.  Bad entries are listed; --strict (the packaged
build) stops the build then.  STAMP is written when all is well."""
import glob, os, re, sys

M = (1 << 64) - 1


def shader_hash(words):
    h = 0xcbf29ce484222325
    for w in words:
        h = ((h * 0x100000001b3) & M) ^ w
    return h


def hashes(path):
    text = open(path, encoding='utf-8', errors='replace').read()
    if '0x07230203' not in text:        # (not SPIR-V: the fonts' bytes, made the same way)
        return set()
    if 'spirv_bank[]' not in text:      # (one shader, glslc's word list)
        return {shader_hash([int(v, 16) for v in re.findall(r'0x([0-9a-fA-F]+)', text)])}
    bank = [int(v, 16) for v in re.findall(r'0x([0-9a-fA-F]+)u', text.split('spirv_bank[] =')[1].split('};')[0])]
    return {shader_hash(bank[int(at):int(at) + int(size) // 4])
            for at, size in re.findall(r'request_\w+\(spirv_bank \+ (\d+), (\d+)', text)}


def main(args):
    strict = '--strict' in args
    args = [a for a in args if a != '--strict']
    if len(args) < 3:
        sys.exit(__doc__)
    lst, stamp, spirv = args[0], args[1], args[2:]
    have = set()
    for f in spirv:
        have |= hashes(f)
    gpu = os.path.join(os.path.dirname(os.path.abspath(lst)), '..')
    names = set()
    for f in glob.glob(os.path.join(gpu, '**', '*.cpp'), recursive=True):
        names |= set(re.findall(r'warm::Name\([^,()]+,\s*"([^"]+)"\)', open(f, encoding='utf-8', errors='replace').read()))
    bad = []
    for n, line in enumerate(open(lst, encoding='utf-8'), 1):
        m = re.match(r'"([GC]) (\S+) ', line)
        if not m:
            continue
        name = m.group(2)
        if name.startswith('?'):
            gone = [x for x in name[1:].split('.') if int(x, 16) not in have]
            if gone:
                bad.append(f'line {n}: {m.group(1)} {name}: shader {", ".join(gone)} is no longer in the build')
        elif name not in names:
            bad.append(f'line {n}: {m.group(1)} {name}: no program has this name (eg::warm::Name)')
    if bad:
        print(f'{lst}: {len(bad)} entries no longer fit the program, so play would make them itself:', file=sys.stderr)
        for b in bad:
            print('  ' + b, file=sys.stderr)
        print('Record the list again: port/docs/ENGINE.md, "Pipelines ahead".', file=sys.stderr)
        if strict:
            sys.exit(1)
        print('(warning only: a packaged build stops here)', file=sys.stderr)
    open(stamp, 'w').write(f'{len(bad)} entries out of date\n')


if __name__ == '__main__':
    main(sys.argv[1:])
