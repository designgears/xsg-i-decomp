#!/usr/bin/env python3
"""Whether port/docs/MENU.md's "settings.ini reference" names every setting of port/runtime/xsg_settings_table.h,
with the table's default, and nothing the table does not have.  Exit status 1 and the differences when not.
    python3 port/tests/check_settings_doc.py
A row may name several keys of one section (`[gamepad] invert_lx`, `invert_ly`); a default shown as ``, (empty) or
- stands for the empty one."""
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
SETTING = re.compile(r'XSG_SETTING\(\s*"([^"]+)"\s*,\s*(?:0|"[^"]*")\s*,\s*"((?:[^"\\]|\\.)*)"')
ROW = re.compile(r'^\| (`\[(\w+)\] [^|]*?) \| ([^|]*?) \|', re.M)
EMPTY = {'``', '(empty)', '–', '-', ''}


def table():
    with open(os.path.join(ROOT, 'port', 'runtime', 'xsg_settings_table.h'), encoding='utf-8') as f:
        text = re.sub(r'/\*.*?\*/', '', f.read(), flags=re.S)
    return {k: v.encode().decode('unicode_escape') for k, v in SETTING.findall(text)}


def documented():
    with open(os.path.join(ROOT, 'port', 'docs', 'MENU.md'), encoding='utf-8') as f:
        text = f.read()
    start = text.index('### settings.ini reference')
    end = text.find('\n### ', start + 1)
    rows = {}
    for cell, section, default in ROW.findall(text[start:end if end > 0 else len(text)]):
        default = '' if default in EMPTY else default.strip('`')
        for name in re.findall(r'`(?:\[\w+\] )?([\w.]+)`', cell):
            rows[f'{section}.{name}'] = default
    return rows


def main():
    keys, rows = table(), documented()
    problems = [f'{k}: not in MENU.md' for k in keys if k not in rows]
    problems += [f'{k}: in MENU.md, not in the table' for k in rows if k not in keys]
    problems += [f'{k}: the default is "{keys[k]}", MENU.md says "{rows[k]}"' for k in keys
                 if k in rows and rows[k] != keys[k]]
    for p in problems:
        print('check_settings_doc:', p)
    print(f'check_settings_doc: {len(keys)} settings, {len(problems)} differences')
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
