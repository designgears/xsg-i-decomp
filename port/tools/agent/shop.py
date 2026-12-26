"""Shopping as a player does it at a shop, through the native shop page (pcmenu/pm_shop.h) and the party page's Equip
(pm_chars.h), both taken while the shop is open (pm_core.c): gear first, the dearest piece that someone in the party
gains by (the page's `better`: some stat rises, none falls, no skill lost), put on at once; then the items of a list
with what is left.  A list of names (a guide's, play_plan.py) buys those instead of the page's choice; a plan's step
(play_plan.STEPS: sell, buy, keep) sells and buys its lists instead (follow.py puts the pieces on).

    import shop
    shop.open_here(ctl)                         # the room's shop, walked to (g.pm_screen() == 2)
    shop.gear(g, log=say)
    shop.items(g, [(shop.MED_KIT, 40), (shop.ETHER_PACK, 60)], log=say)
    shop.close(ctl)
"""
import math
import struct

import nav

PM_SHOP_BUY, PM_SHOP_SELL, PM_SHOP_PREVIEW = 801, 802, 805
PM_CHARS_EQUIP = 502
PV_FITS, PV_SLOT = 1, 2
WEAPONS, ACCS = 1, 2            # the characters' tabs (PM_SHOP_WEAPONS, PM_SHOP_ACCS)
NAME, DESC, MSG = 48, 256, 256  # pm.h PM_NAME, PM_DESC, PM_MSG
TABS, CHAR_STATS, AGWS_STATS, CREW = 9, 7, 6, 6
STOCK_MAX = 147
# PmShop: open, shop, money, can_buy, can_sell, can_tune, discount[5], name, why_not_buy, tab_name[9], char_stat[7],
# agws_stat[6], chars, chr[6] (id, name), units, unit[6] (6 ints, 3 names), stocks, stock[]
CHARS_AT = 11 * 4 + NAME + MSG + (TABS + CHAR_STATS + AGWS_STATS) * NAME
UNITS_AT = CHARS_AT + 4 + CREW * (4 + NAME)
STOCKS_AT = UNITS_AT + 4 + CREW * (6 * 4 + 3 * NAME)
STOCK = 25 * 4 + NAME + DESC + 3 * NAME     # 14 ints, effect[7], users (4 ints), name, desc, ammo, weapon, skill
RESERVE = 2000                  # left for Med Kits and Ether Packs (a player's healing between save points)
MED_KIT, ETHER_PACK, REVIVE = 1 << 16 | 1, 1 << 16 | 5, 1 << 16 | 10     # PM_PACK(PM_CAT_ITEM, n)
SHOP_UNIT = 0x40000000          # a map unit's flag: it opens the room's shop (route.py shop_open)


def open_here(ctl, m=None, tries=4):
    """To the room's shop (its map unit with SHOP_UNIT) and CIRCLE until the native shop is up.  With m (the stick's
    ways) straight at it, not by nav's plan, which can take a door beside it (cf1450's to cf1460); without, by nav's
    plan.  A room with no such unit: its shopkeeper's talk (talk_for_shop).  True once open."""
    base = ctl(op="sym", name="MapUnit")["addr"]
    g = ctl.g
    for _ in range(8):   # a room just entered has its map units a moment later (cf1240 from the dock's door)
        for i in range(64):
            u = bytes.fromhex(ctl(op="peek", addr=base + i * nav.MAPUNIT_SIZE, n=0xA8)["hex"])
            if struct.unpack_from("<I", u)[0] & SHOP_UNIT and struct.unpack_from("<h", u, 0xA4)[0] != -1:
                x, _, z = struct.unpack_from("<3f", u, 0x10)
                break
        else:
            g.step(0, n=15)
            continue
        break
    else:
        return talk_for_shop(ctl)
    room = ctl(op="state")["scene"]
    for _ in range(tries):
        away = lambda s: s.get("mode") != 2 or s["scene"] != room   # noqa: E731
        if m is None:
            nav.go_to(ctl, x, z, tol=0.9, stop=away)
        else:
            nav.walk_to(ctl, x, z, tol=0.9, m=m, stop=away)
        nav.walk_to(ctl, x, z, tol=0.1, max_steps=2, m=m)
        ctl(op="press", buttons="CIRCLE", hold=2, gap=40)
        if g.until(lambda g: g.pm_screen() == 2, limit=300):
            return True
    return False


def talk_for_shop(ctl):
    """A room whose shop is a shopkeeper's talk (cf1240: the script's npc1 calls Runtime.enterShop) and no map unit:
    each actor who talks, the nearest first, until one opens the shop page; his words read on with CIRCLE.  True once
    open."""
    import autoplay
    g = ctl.g
    p = ctl(op="state")["player"]
    for a in sorted((a for a in nav.script_actors(ctl) if a["talk"]), key=lambda a: math.hypot(a["x"] - p[0], a["z"] - p[2])):
        nav.interact(ctl, a["x"], a["z"], y=a["y"])
        for _ in range(60):
            if g.pm_screen() == 2:
                print(f"  the shop is the talk of the actor at ({a['x']:.2f}, {a['z']:.2f})", flush=True)
                return True
            if autoplay.windows(ctl):
                ctl(op="press", buttons="CIRCLE", hold=2, gap=20)
            else:
                g.step(0, n=10)
    return False


def close(ctl):
    """Out of the shop, back to the field."""
    g = ctl.g
    for _ in range(6):
        if not g.pm_screen():
            return
        g.ui("back", gap=30)


def page(g):
    """The shop page as last published: {"shop", "money", "chars": [ids], "stock": [dict]}.  Found by its shape (open 1,
    shop 1..20, a stock count that fits, the PS2's one name "Shop") in the region after the core page."""
    base = g.u32("xsg_pm_shared")
    core = base + g.CMD + g.RING * (g.CMD_SIZE + g.REP_SIZE)
    blob = b""
    while len(blob) < 1 << 21:
        try:
            blob += g.peek(core + len(blob), 1 << 16)
        except MemoryError:
            break
    off = -1
    while True:
        off = blob.find(b"Shop\0", off + 1)
        if off < 0:
            raise RuntimeError("the shop page was not found in xsg_pm_shared (is a shop open?)")
        s = off - 11 * 4
        if s < 0 or s % 4:
            continue
        o, n = struct.unpack_from("<2i", blob, s)
        stocks = struct.unpack_from("<i", blob, s + STOCKS_AT)[0]
        if o == 1 and 1 <= n <= 20 and 0 <= stocks <= STOCK_MAX:
            break
    out = {"shop": n, "money": struct.unpack_from("<i", blob, s + 8)[0],
           "chars": [struct.unpack_from("<i", blob, s + CHARS_AT + 4 + i * (4 + NAME))[0]
                     for i in range(struct.unpack_from("<i", blob, s + CHARS_AT)[0])], "stock": []}
    for i in range(stocks):
        a = s + STOCKS_AT + 4 + i * STOCK
        v = struct.unpack_from("<25i", blob, a)
        out["stock"].append({"id": v[0], "tab": v[1], "state": v[3], "price": v[4], "owned": v[7], "better": v[13],
                             "effect": v[14:21], "can": v[22],
                             "name": blob[a + 100:a + 100 + NAME].split(b"\0")[0].decode(errors="replace")})
    return out


def _put_on(g, item, who, log):
    """Equip one bought piece on who, in the slot the shop's preview picks.  True when it is on."""
    code, v, _ = g.pm(PM_SHOP_PREVIEW, item["id"], who, -1)
    if code or not v[PV_FITS]:
        return False
    code, _, msg = g.pm(PM_CHARS_EQUIP, who, v[PV_SLOT], item["id"])
    if code:
        log(f"  equip {item['name']} on {who}: {msg}")
    return code == 0


def gear(g, names=None, members=None, reserve=RESERVE, log=print):
    """Weapons, then accessories (clothing and headgear among them): for each member the dearest piece in stock the
    page marks as better for them and the money pays for (keeping reserve), bought and put on; again until nothing more
    helps.  names: only these (a guide's list), still put on whoever gains by them.  Returns what was bought."""
    bought = []
    for tab in (WEAPONS, ACCS):
        for _ in range(4):   # an accessory per slot: what is better changes with each one put on
            p = page(g)
            who = members or p["chars"]
            done = False
            for m in who:
                offer = [s for s in p["stock"] if s["tab"] == tab and s["better"] >> m & 1 and s["state"] == 0
                         and s["price"] <= p["money"] - reserve and (names is None or s["name"] in names)]
                if not offer:
                    continue
                s = max(offer, key=lambda s: s["price"])
                code, v, msg = g.pm(PM_SHOP_BUY, s["id"], 1)
                if code:
                    log(f"  buy {s['name']}: {msg}")
                    continue
                if _put_on(g, s, m, log):
                    bought.append((m, s["name"], s["price"]))
                    log(f"  {s['name']} for {m} ({s['price']} G, {v[0]} G left)")
                    done = True
                    p = page(g)
            if not done:
                break
    if not bought:
        log("  no gear here better than what the party wears")
    return bought


def items(g, wants, log=print):
    """wants: [(packed item id, how many to own)], in order, as far as the money goes.  Returns {id: owned}."""
    have = {}
    p = page(g)
    for item, n in wants:
        s = [s for s in p["stock"] if s["id"] == item]
        if not s:
            continue
        need = n - s[0]["owned"]
        for k in (need, need // 2, need // 4):
            if k <= 0:
                break
            code, v, msg = g.pm(PM_SHOP_BUY, item, k)
            if code == 0:
                have[item] = v[2]
                log(f"  {k} {s[0]['name']} ({v[1]} G, {v[0]} G left)")
                break
        p = page(g)
    return have


def sell(g, wants, log=print):
    """wants: [(packed id, how many)]: sold, as many as the bag holds (equipped ones are not offered).  The page lists
    only the stock, so the count is found by asking: ten at a time, then one (a denial changes nothing)."""
    for item, n in wants:
        got = left = money = 0
        for k in (10, 1):
            while n - got >= k:
                code, v, _ = g.pm(PM_SHOP_SELL, item, k)
                if code:
                    break
                got, left, money = got + k, v[2], v[0]
        if got:
            log(f"  sold {got} of {item:#x} ({money} G now, {left} left)")


def buy(g, wants, keep=0, log=print):
    """wants: [(packed id, how many to own)], in order: bought as far as the money goes above keep; what the shop does
    not stock is left out with a line.  Worn pieces do not count as owned (the page's `owned`): what is worn of a list
    already is the list's own business.  Returns {id: owned}."""
    have = {}
    for item, n in wants:
        p = page(g)
        s = [s for s in p["stock"] if s["id"] == item]
        if not s:
            log(f"  {item:#x}: not in this shop")
            continue
        s = s[0]
        k = min(n - s["owned"], (p["money"] - keep) // max(s["price"], 1))
        if k <= 0:
            if n > s["owned"]:
                log(f"  {s['name']}: no money for it above the {keep} G kept")
            have[item] = s["owned"]
            continue
        code, v, msg = g.pm(PM_SHOP_BUY, item, k)
        if code:
            log(f"  buy {k} {s['name']}: {msg}")
            continue
        have[item] = v[2]
        log(f"  {k} {s['name']} ({v[1]} G, {v[0]} G left)")
    return have
