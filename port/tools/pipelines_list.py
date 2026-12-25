"""The list of pipelines made ahead (port/gpu/engine/eg_warm_list.inc) from runs with [debug] pipelines_seen.

pipelines_list.py SEEN.txt...  [--add]   The files in the order play meets them (the start first): the list keeps the
order in which its pipelines were first met, so those wanted first are made first.  --add keeps what the list has and adds
the new ones after it.  A program without a name (eg::warm::Name; paraLLEl-GS's have none) is known by the hashes of its
shaders, which hold only while they stay as they are (port/tools/pipelines_check.py, run by the build, says when they no
longer do): ours are named.  The pipelines' hashes (h=) the runs write are left out: they change with every change of a
shader, while a named entry stays good.  A run on a card without some optional feature (eg_warm.cpp Kind; on any card with
[debug] card_basic = 1, or blend for only blending set while drawing) marks its lines with the features it lacks (k=, bits), and the program makes those ahead only on a
card that lacks them too; a pipeline met on cards of several kinds keeps the features all of them lack (none: for every
card).  Only render states are in the list, nothing of the game's."""
import os, sys

LIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'gpu', 'engine', 'eg_warm_list.inc')
HEAD = ('// Made by port/tools/pipelines_list.py from runs with [debug] pipelines_seen (see eg_warm.cpp): '
        'the pipelines play meets, states only.\n')


def key(line):
    """A pipeline: its program's name and its state; not the recorded hash, which changes with the shaders, nor the kind of card."""
    return ' '.join(w for w in line.split() if not w.startswith(('h=', 'k=')))


def kind(line):
    return next((int(w[2:], 16) for w in line.split() if w.startswith('k=')), 0)


def main(args):
    add = '--add' in args
    files = [a for a in args if a != '--add']
    if not files:
        sys.exit(__doc__)
    lines, seen, other, kinds = [], set(), [], {}
    if add and os.path.exists(LIST):
        for l in open(LIST, encoding='utf-8'):
            l = l.strip()
            if l.startswith('"'):
                l = l.strip('",')
                lines.append(key(l)), seen.add(key(l)), kinds.setdefault(key(l), kind(l))
    kept = len(lines)
    for f in files:
        for l in open(f, encoding='utf-8'):
            l = l.strip()
            if l.startswith('#'):
                other.append(l)
            elif l[:2] in ('G ', 'C '):
                if key(l) not in seen:
                    seen.add(key(l)), lines.append(key(l))
                kinds[key(l)] = kinds.setdefault(key(l), kind(l)) & kind(l)
    with open(LIST, 'w', encoding='utf-8', newline='\n') as out:
        out.write(HEAD + ''.join(f'"{l}{f" k={kinds[l]:x}" if kinds[l] else ""}",\n' for l in lines))
    unnamed = sum(l.split()[1].startswith('?') for l in lines)
    print(f'{len(lines)} pipelines in {os.path.normpath(LIST)} ({len(lines) - kept} new, {unnamed} of programs known by their shaders)')
    for l in sorted(set(other)):
        print('  ' + l[2:])


if __name__ == '__main__':
    main(sys.argv[1:])
