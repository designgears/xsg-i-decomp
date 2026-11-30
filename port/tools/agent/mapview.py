"""Top-down image of the current room: walk mesh (colour = height), triggers, map units, actors, player."""
import sys, os
sys.path.insert(0, os.path.dirname(__file__))
from PIL import Image, ImageDraw
from autoplay import Ctl
import nav


def render(c, path, scale=30):
    m = nav.floor_mesh(c)
    xs = [v[0] for t in m for v in t[:3]]; zs = [v[2] for t in m for v in t[:3]]
    x0, x1, z0, z1 = min(xs) - 1, max(xs) + 1, min(zs) - 1, max(zs) + 1
    W, H = int((x1 - x0) * scale), int((z1 - z0) * scale)
    im = Image.new("RGB", (W, H), (20, 20, 20)); d = ImageDraw.Draw(im)
    P = lambda x, z: ((x - x0) * scale, (z - z0) * scale)
    ys = [v[1] for t in m for v in t[:3]]; ylo, yhi = min(ys), max(ys) or 1
    for t in m:
        y = sum(v[1] for v in t[:3]) / 3; k = (y - ylo) / max(1e-6, yhi - ylo)
        d.polygon([P(v[0], v[2]) for v in t[:3]], fill=(int(60 + 150 * k), 80, int(200 - 150 * k)), outline=(40, 40, 40))
    for b in nav.BLOCKED:
        x, z = P(b[0], b[1]); d.ellipse((x - 6, z - 6, x + 6, z + 6), outline=(255, 0, 0), width=2)
    for k, v in nav.triggers(c).items():
        x, z = P(v["x"], v["z"]); d.rectangle((x - 5, z - 5, x + 5, z + 5), fill=(255, 255, 0)); d.text((x + 7, z - 6), f"T{k} y{v['y']:.0f}", fill=(255, 255, 0))
    import struct
    base = c(op="sym", name="MapUnit")["addr"]
    for i in range(64):
        u = bytes.fromhex(c(op="peek", addr=base + i * 0x300, n=0xA8)["hex"])
        fl = struct.unpack_from("<I", u, 0)[0]; ident = struct.unpack_from("<h", u, 0xA4)[0]
        if fl == 0 and ident in (0, -1):
            continue
        ux, uy, uz = struct.unpack_from("<3f", u, 0x10)
        x, z = P(ux, uz); d.ellipse((x - 4, z - 4, x + 4, z + 4), fill=(0, 255, 255)); d.text((x + 5, z + 2), f"u{i}:{ident}", fill=(0, 255, 255))
    for a in nav.actors(c):
        x, z = P(a["x"], a["z"]); col = (255, 255, 255) if a["player"] else (255, 80, 80) if a["enemy"] else (80, 255, 80)
        d.ellipse((x - 6, z - 6, x + 6, z + 6), fill=col)
    im.save(path)
    return path


if __name__ == "__main__":
    print(render(Ctl(), sys.argv[1] if len(sys.argv) > 1 else "/tmp/map.png"))
