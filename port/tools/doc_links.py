#!/usr/bin/env python3
"""Lists the links in README.md and port/docs/**/*.md that point to a file or folder that is not there.
    python3 port/tools/doc_links.py            (from anywhere in the checkout; exit status 1 when one is missing)
Markdown links and pictures ([text](path), ![text](path)) and HTML src/href are read; web addresses, mail and
links within a page (#...) are left alone, a link's own #part is cut before the file is looked for.  Code (`...` and
fenced blocks) is skipped: a path written there is an example, not a link.  A file git ignores (.work, a build) counts
as missing: it is on this disk but not in the repository."""
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
LINK = re.compile(r'!?\[[^\]]*\]\(\s*<?([^)\s>]+)>?(?:\s+"[^"]*")?\s*\)|(?:src|href)\s*=\s*"([^"]+)"')
CODE = re.compile(r'`[^`\n]*`')
# what the repository has, and new files not ignored; each folder of them too
KEPT = {'.'}
for f in subprocess.run(['git', '-C', ROOT, 'ls-files', '--cached', '--others', '--exclude-standard'],
                        capture_output=True, text=True, check=True).stdout.splitlines():
    while f and f not in KEPT:
        KEPT.add(f)
        f = os.path.dirname(f)


def pages():
    yield os.path.join(ROOT, 'README.md')
    for d, _, names in os.walk(os.path.join(ROOT, 'port', 'docs')):
        for n in sorted(names):
            if n.endswith('.md'):
                yield os.path.join(d, n)


missing = seen = 0
for page in pages():
    fenced = False
    with open(page, encoding='utf-8') as f:
        for no, line in enumerate(f, 1):
            if line.lstrip().startswith('```'):
                fenced = not fenced
                continue
            if fenced:
                continue
            for m in LINK.finditer(CODE.sub('', line)):
                target = m.group(1) or m.group(2)
                if re.match(r'[a-z][a-z0-9+.-]*:', target, re.I) or target.startswith('#'):
                    continue   # (a web address, mail, or a place in this page)
                seen += 1
                path = target.split('#', 1)[0].split('?', 1)[0]
                full = os.path.normpath(os.path.join(os.path.dirname(page), path))
                if os.path.relpath(full, ROOT).replace(os.sep, '/').rstrip('/') not in KEPT:
                    print(f'{os.path.relpath(page, ROOT)}:{no}: {target}')
                    missing += 1
print(f'{seen} links to files, {missing} missing', file=sys.stderr)
sys.exit(1 if missing else 0)
