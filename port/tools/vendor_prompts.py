"""Vendor the gamepad and mouse pictures of Kenney's Input Prompts (CC0) into port/assets/prompts.

usage: python port/tools/vendor_prompts.py <extracted pack>
Writes <family>/<style>/<button>.png (96 px, the button filling the picture) for what the game's prompts name.
Keys are not pictures: ui.cpp draws them, so that every key a player binds looks the same and "Space" can be read."""
import os
import shutil
import sys

from PIL import Image

SRC = sys.argv[1]
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'prompts')
GOLD = (243, 188, 74)                       # the UI's accent, for the pack's red marks


def pad(face, back, start, l1, r1, l2, r2, l3, r3, p):
    return dict(zip(('south', 'east', 'west', 'north'), face), back=back, start=start, lb=l1, rb=r1, lt=l2, rt=r2, l3=l3, r3=r3,
                ls=f'{p}_stick_l', rs=f'{p}_stick_r', dpad=f'{p}_dpad', up=f'{p}_dpad_up', down=f'{p}_dpad_down', left=f'{p}_dpad_left',
                right=f'{p}_dpad_right')


def style(colour):
    c = 'color_' if colour else ''
    return {
        'xbox': ('Xbox Series', pad([f'xbox_button_{c}{b}' for b in 'abxy'], 'xbox_button_view', 'xbox_button_menu', 'xbox_lb', 'xbox_rb',
                                    'xbox_lt', 'xbox_rt', 'xbox_stick_l_press', 'xbox_stick_r_press', 'xbox')),
        'playstation': ('PlayStation Series', pad([f'playstation_button_{c}{b}' for b in ('cross', 'circle', 'square', 'triangle')],
                                                  None, None,     # words on the pad: ui.cpp writes them
                                                  'playstation_trigger_l1', 'playstation_trigger_r1', 'playstation_trigger_l2',
                                                  'playstation_trigger_r2', 'playstation_button_l3', 'playstation_button_r3', 'playstation')),
        'nintendo': ('Nintendo Switch', pad([f'switch_button_{b}' for b in 'bayx'], 'switch_button_minus', 'switch_button_plus',
                                            'switch_button_l', 'switch_button_r', 'switch_button_zl', 'switch_button_zr', 'switch_stick_l_press',
                                            'switch_stick_r_press', 'switch')),
        'mouse': ('Keyboard & Mouse', {'left': 'mouse_left', 'right': 'mouse_right', 'middle': 'mouse_scroll', 'move': 'mouse_move',
                                       'wheel': 'mouse_scroll_vertical'}),
    }


def picture(path):
    im = Image.open(path).convert('RGBA')
    px = im.load()
    w, h = im.size
    seen = {}
    for y in range(h):
        for x in range(w):
            r, g, b, a = px[x, y]
            if a and r > 180 and g < 90 and b < 110 and 'color' not in os.path.basename(path):
                px[x, y] = (*GOLD, a)
            if a > 200:
                seen[px[x, y][:3]] = seen.get(px[x, y][:3], 0) + 1
    ground = max(seen, key=seen.get)
    for y in range(h):                      # what is not there has the button's colour, or smaller sizes get an edge
        for x in range(w):
            if px[x, y][3] == 0:
                px[x, y] = (*ground, 0)
    box = im.getchannel('A').getbbox()
    m = w // 8
    if box[0] >= m and box[1] >= m and box[2] <= w - m and box[3] <= h - m:
        im = im.crop((m, m, w - m, h - m))
    else:
        s = max(box[2] - box[0], box[3] - box[1])
        cx, cy = (box[0] + box[2]) // 2, (box[1] + box[3]) // 2
        im = im.crop((cx - s // 2, cy - s // 2, cx - s // 2 + s, cy - s // 2 + s))
    return im.resize((96, 96), Image.LANCZOS) if im.size != (96, 96) else im


n = 0
for d in os.listdir(OUT):
    if os.path.isdir(os.path.join(OUT, d)):
        shutil.rmtree(os.path.join(OUT, d))
for name, colour, tail in (('default', True, ''), ('white', False, ''), ('outline', True, '_outline')):
    for fam, (folder, buttons) in style(colour).items():
        for btn, stem in buttons.items():
            if not stem:
                continue
            for f in (stem + tail, stem):   # not everything has an outline
                p = os.path.join(SRC, folder, 'Double', f + '.png')
                if os.path.exists(p):
                    break
            else:
                print('missing', fam, btn, stem)
                continue
            if name != 'default' and f == stem and name == 'outline' and btn not in ('dpad', 'up', 'down', 'left', 'right', 'ls', 'rs', 'l3', 'r3'):
                print('no outline', stem)
            d = os.path.join(OUT, fam, name)
            os.makedirs(d, exist_ok=True)
            picture(p).save(os.path.join(d, btn + '.png'), optimize=True)
            n += 1
with open(os.path.join(OUT, 'LICENSE.txt'), 'w') as f:
    f.write('Button pictures: "Input Prompts" 1.5A by Kenney (https://kenney.nl/assets/input-prompts), CC0 1.0 Universal (public domain\n'
            'dedication).  A subset, cropped, its red marks in the UI\'s gold; vendored by port/tools/vendor_prompts.py.\n')
print(n, 'pictures')
