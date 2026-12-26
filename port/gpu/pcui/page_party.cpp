/* The native PC UI: Party.  The battle line as three large cards, the reserve below them, and the battle grid.
 * One gesture for every change: pick somebody up, put him down on somebody else (PM_CHARS_SWAP with the
 * reserve, PM_CHARS_MOVE inside the line) or on a square of the grid. */
#include "app.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace pcui {
namespace {

int g_sel;          // 0..2 the battle line, 3.. the reserve, kGrid.. the six squares
int g_held;         // the member picked up, 0 none
constexpr int kGrid = 100;

/* The reserve: everybody who has joined and is not in the line (away ones too, shown as such). */
int Reserve(int* ids) {
    const PmChars& ch = S().chars;
    int n = 0;
    for (int i = 1; i < PM_CHARS_MEMBERS && n < PM_CHARS; ++i) {
        const PmCharsMember& m = ch.member[i];
        if (m.id && !m.battle && !m.guest && m.listed) ids[n++] = m.id;
    }
    return n;
}

void Drop(int target) {     // g_held onto member `target`
    const PmCharsMember *a = Member(g_held), *b = Member(target);
    if (!a->id || !b->id || a == b) { g_held = 0; return; }
    const bool aw = a->battle != 0, bw = b->battle != 0;
    Cmd k{PM_CHARS_SWAP};
    if (aw && bw) {
        k.op = PM_CHARS_MOVE;
        k.arg[0] = a->id;
        k.arg[1] = S().chars.battle[b->battle - 1].pos;
    } else if (aw != bw) {
        k.arg[0] = aw ? a->id : b->id;
        k.arg[1] = aw ? b->id : a->id;
    } else {
        Toast(_("Both characters are in reserve."), true);
        return;
    }
    Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
    g_held = 0;
}

/* A place in the line nobody stands in: a recess with a dashed rim, so that it reads as room for one more and not as a card
   that failed to load */
void FreePlace(const R& r) {
    Fill(r, Fade(c::kWell, 0.55f), 22);
    const R q = r.in(10);
    const ImU32 rim = IM_COL32(150, 186, 255, 46);
    constexpr float dash = 14, gap = 10;
    for (float x = q.x; x < q.r(); x += dash + gap) {
        const float e = std::min(x + dash, q.r());
        Line(x, q.y, e, q.y, rim);
        Line(x, q.b(), e, q.b(), rim);
    }
    for (float y = q.y; y < q.b(); y += dash + gap) {
        const float e = std::min(y + dash, q.b());
        Line(q.x, y, q.x, e, rim);
        Line(q.r(), y, q.r(), e, rim);
    }
    Icon(kIcoL, ic::kUser, r.cx(), r.cy() - 40, IM_COL32(112, 127, 155, 90));
    Text(kRow, r.cx(), r.cy() + 28, c::kText3, _("Free place"), kC, r.w - 40);
    Text(kLabel, r.cx(), r.cy() + 28 + LineH(kRow), Fade(c::kText3, 0.75f), _("Up to three fight at once."), kC, r.w - 40);
}

/* One of the battle line */
void Card(const R& r, const PmCharsBattle& b, Look l, bool lifted) {
    const PmCharsMember* m = Member(b.id);
    if (!m->id) { FreePlace(r); return; }
    Fill(r, l == kPlain ? c::kPanel : c::kRaised, 22);
    GradH({r.x, r.y, r.w * 0.6f, r.h}, Fade(Tint(b.id), l == kPlain ? 0.16f : 0.26f), Fade(Tint(b.id), 0));     // in his own colour
    Edge(r, 22);
    const R block{r.x + r.w * 0.42f, r.y, r.w * 0.58f, r.h};
    FigureBlock(b.id, block, 68, 22, block.h, lifted ? 0 : 1);

    const float x = r.x + 28, w = r.w * 0.385f;   // the words' side of the slant
    float y = r.y + 24;
    float cx = x;
    if (m->leader) cx += Chip(cx, y, _("Leader"), c::kGold, c::kInk) + 6;
    cx += Chip(cx, y, b.row == 0 ? _("Front row") : _("Back row"), IM_COL32(255, 255, 255, 30), c::kText2) + 6;
    if (b.agws) Chip(cx, y, "A.G.W.S.", IM_COL32(98, 166, 255, 70), c::kText);
    y += 62;
    Text(kTitle, x - 2, y + 14, c::kText, m->name, kL, r.w - 50);
    y += 62;
    const float lv = Text(kLabel, x, y + 14, c::kText2, _("Level")) + TextW(kLabel, " ");
    char n[16];
    std::snprintf(n, sizeof n, "%d", m->level);
    Text(kHead, x + lv + 2, y + 12, c::kText, n);
    y += 50;
    HpEp({x, y, w, 118}, b.id, m->hp, m->hp_max, m->ep, m->ep_max);
    y += 138;
    if (m->exp_next >= 0) {
        Text(kMicro, x, y, c::kText2, _("Next level"));
        Num(kLabel, x + w, y - 1, c::kText, m->exp_next);
        Bar({x, y + 16, w, 4}, Key("exp", b.id), float(m->exp_level - m->exp_next), float(m->exp_level), c::kGold);
    }
    y += 50;
    // TR: T.Pts, E.Pts and S.Pts: the Tech, Ether and Skill points
    const struct { const char* n; int v; } pts[3] = {{N_("T.Pts"), m->tp}, {N_("E.Pts"), m->etp}, {N_("S.Pts"), m->sp}};
    for (int i = 0; i < 3; ++i) {
        const float px = x + float(i) * (w / 3);
        Text(kMicro, px, y, c::kText3, _(pts[i].n), kL, w / 3 - 6);   // a long word fits its third
        Text(kNum, px, y + 28, pts[i].v ? c::kText : c::kText3, Group(pts[i].v).c_str());
    }
    if (lifted && l != kFocus) Stroke(r, Fade(c::kGold, 0.6f), 2, 22);
}

void Small(const R& r, const PmCharsMember* m, Look l, bool lifted) {
    Fill(r, l == kPlain ? c::kPanel : c::kRaised, 16);
    GradH({r.x, r.y, r.w * 0.8f, r.h}, Fade(Tint(m->id), 0.24f), Fade(Tint(m->id), 0));
    Edge(r, 16);
    const R f{r.x, r.y, std::min(r.h * 0.78f, r.w * 0.4f), r.h};
    Face(m->id, f, 0, m->away ? 0.7f : lifted ? 0.55f : 0);
    const float x = f.r() + 18, w = r.r() - x - 20;
    const bool narrow = w < 150;      // 4:3: the level goes under the name
    float t = r.y + std::max(26.0f, r.h * 0.5f - (narrow ? 76 : 62));
    char lv[96];
    // TR: Lv, the abbreviation of Level (a number follows)
    TF(lv, sizeof lv, "Lv %d", m->level);
    Text(narrow ? kLabel : kRowB, x, t, m->away ? c::kText3 : c::kText, m->name, kL, narrow ? w + 8 : std::min(w - 48, w - TextW(kLabel, lv) - 12));
    if (narrow) Text(kMicro, x, t += 27, c::kText2, lv);
    else Text(kLabel, r.r() - 20, t, c::kText2, lv, kRt);
    if (m->away) Para(kLabel, x, t + 24, w, c::kText3, _("Away from the party"), 2);
    else HpEp({x, t + 24, w, 84}, m->id, m->hp, m->hp_max, m->ep, m->ep_max, -1, -1, true);
    if (lifted && l != kFocus) Stroke(r, Fade(c::kGold, 0.6f), 2, 16);
}

/* A click on a place chooses it; on the one chosen, or anywhere while somebody is carried, it is OK. */
void Press(const R& r, int place, bool* act) {
    if (!Clicked(r)) return;
    if (g_held || g_sel == place) *act = true;
    else Sfx(PM_SFX_MOVE);
    g_sel = place;
}

/* The battle grid from above: the enemy is at the top, the front row nearest to it. */
void Grid(const R& r, R* at, bool* act) {
    const PmChars& ch = S().chars;
    Panel(r);
    Heading(r.x + 24, r.y + 30, _("Battle positions"));
    for (const PmCharsBattle& b : ch.battle)      // a scripted fight's own place (Jr.'s A.G.W.S. alone: 8) has no square
        if (b.id && (b.pos < 1 || b.pos > 6)) {
            Text(kMicro, r.r() - 24, r.y + 30, c::kText3, _("Set by this fight"), kRt);
            break;
        }
    const float gx = r.x + 78, s = std::min((r.r() - 24 - gx - 20) / 3, (r.h - 56 - 20 - 10) / 2), gy = r.y + 56;
    // TR: Front, Back: the formation's two rows (the front row, the back row), not the button that goes back
    Text(kMicro, gx - 14, gy + s * 0.5f, c::kText3, C_("row", "Front"), kRt);
    Text(kMicro, gx - 14, gy + s * 1.5f + 10, c::kText3, C_("row", "Back"), kRt);
    for (int pos = 1; pos <= 6; ++pos) {
        const int row = (pos - 1) / 3, lane = (pos - 1) % 3;
        const R q{gx + float(lane) * (s + 10), gy + float(row) * (s + 10), s, s};
        Fill(q, c::kWell, 10);
        Stroke(q, c::kLine, 1.5f, 10);
        bool use = g_held != 0;       // an empty square is only good for putting somebody there
        for (const PmCharsBattle& b : ch.battle)
            if (b.id && b.pos == pos) Face(b.id, q, 10, g_held == b.id ? 0.6f : 0), use = true;
        if (use && Over(q)) Slab(q, kHover, 10);
        if (use) Press(q, kGrid + pos, act);
        if (g_sel == kGrid + pos) *at = q;
    }
}

}  // namespace

void PageParty(const R& body) {
    const PmChars& ch = S().chars;
    int res[PM_CHARS];
    const int nr = Reserve(res);
    if (Entered()) g_held = 0;

    R b = body;
    R low = b.bottom(250, 20);
    R side = b;                       // cards take the whole width; the grid stands beside the reserve
    const float gap = 20, cw = (side.w - gap * 2) / 3;
    R grid = low.right(std::min(400.0f, low.w * 0.27f), 20);

    // where the focus can go
    auto step = [&](int from) {
        int to = from;
        if (from < 3) {
            if (Hit(kLeft)) to = (from + 2) % 3;
            if (Hit(kRight)) to = (from + 1) % 3;
            if (Hit(kDown)) to = nr ? 3 + std::min(from * nr / 3, nr - 1) : kGrid + 1;
        } else if (from < kGrid) {
            const int i = from - 3;
            if (Hit(kLeft)) to = i ? from - 1 : from;
            if (Hit(kRight)) to = i < nr - 1 ? from + 1 : kGrid + 1;
            if (Hit(kUp)) to = std::min(2, i * 3 / std::max(1, nr));
        } else {
            const int pos = from - kGrid, row = (pos - 1) / 3, lane = (pos - 1) % 3;
            if (Hit(kUp)) to = row ? from - 3 : 2;
            if (Hit(kDown)) to = row ? from : from + 3;
            if (Hit(kLeft)) to = lane ? from - 1 : nr ? 3 + nr - 1 : from;
            if (Hit(kRight)) to = lane < 2 ? from + 1 : from;
        }
        return to;
    };
    if (g_sel >= 3 && g_sel < kGrid && g_sel - 3 >= nr) g_sel = 0;
    const int to = step(g_sel);
    if (to != g_sel) g_sel = to, Sfx(PM_SFX_MOVE);

    int under = 0;                    // the member under the focus
    bool act = Hit(kOk);
    R at;                             // where the focus is; its frame is drawn over everything
    float cut = 12;
    const float opaque = ui.a;
    for (int i = 0; i < 3; ++i) {
        const R r{side.x + float(i) * (cw + gap), side.y, cw, side.h};
        const float in = In(Key("line", i), 0.26f, 0.05f * float(i));
        const bool some = ch.battle[i].id != 0;    // the game only lets one take another's place, not an empty one
        if (some) Press(r, i, &act);
        ui.a = opaque * in;
        Card({r.x, r.y + (1 - in) * 30, r.w, r.h}, ch.battle[i], g_sel == i ? kFocus : some && Over(r) ? kHover : kPlain, g_held && g_held == ch.battle[i].id);
        ui.a = opaque;
        if (g_sel == i) under = ch.battle[i].id, at = r, cut = 22;
    }
    Heading(low.x, low.y + 14, _("Reserve"), low.w);
    R row = low;
    row.top(36);
    const int cols = nr > 4 ? 3 : std::max(3, nr), rows = std::max(1, (nr + cols - 1) / cols);
    const float sw = (row.w - gap * float(cols - 1)) / float(cols), sh = (row.h - 14 * float(rows - 1)) / float(rows);
    for (int i = 0; i < nr; ++i) {
        const R r{row.x + float(i % cols) * (sw + gap), row.y + float(i / cols) * (sh + 14), sw, sh};
        Press(r, 3 + i, &act);
        const float in = In(Key("reserve", i), 0.24f, 0.12f + 0.03f * float(i));
        ui.a = opaque * in;
        Small({r.x, r.y + (1 - in) * 22, r.w, r.h}, Member(res[i]), g_sel == 3 + i ? kFocus : Over(r) ? kHover : kPlain, g_held == res[i]);
        ui.a = opaque;
        if (g_sel == 3 + i) under = res[i], at = r, cut = 16;
    }
    if (!nr) Text(kRow, row.x, row.y + 30, c::kText3, _("No one in reserve."));
    Grid(grid, &at, &act);
    if (at.w > 0) Frame("party", at, g_sel >= kGrid ? 10 : cut);
    if (g_sel >= kGrid) {
        under = 0;
        for (const PmCharsBattle& q : ch.battle)
            if (q.id && q.pos == g_sel - kGrid) under = q.id;
    }

    if (g_held) {
        if (under || g_sel >= kGrid) Hint(kOk, _("Place here"));
        Hint(kBack, _("Cancel"));
        const PmCharsMember* h = Member(g_held);
        if (h->battle && !h->leader) {
            Hint(kAlt, _("Make leader"));
            if (Hit(kAlt)) {
                Cmd k{PM_CHARS_LEADER};
                k.arg[0] = g_held;
                Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
                g_held = 0;
                return;
            }
        }
        if (Back()) g_held = 0;
        else if (act) {
            if (g_sel >= kGrid && !under) {     // an empty square
                Cmd k{PM_CHARS_MOVE};
                k.arg[0] = g_held;
                k.arg[1] = g_sel - kGrid;
                Send(k, [](const PmReply& r) { if (r.code == PM_OK) Sfx(PM_SFX_OK); });
                g_held = 0;
            } else if (under) Drop(under);
        }
        return;
    }
    const PmCharsMember* m = Member(under);
    if (m->id) {
        Hint(kOk, _("Move"));
        if (act) {
            const PmCharsBattle* line = m->battle ? &ch.battle[m->battle - 1] : nullptr;
            if (ch.formation_locked) Toast(_("The formation can't be changed right now."), true);
            else if (m->away) Toast(TS("%s is away from the party.", m->name).c_str(), true);
            else if (line && !line->can_move && !line->can_swap) Toast(line->note, true);
            else g_held = m->id, Sfx(PM_SFX_OK);
        }
        if (!m->away && !m->guest) {
            Hint(kAlt, _("Equip"));
            if (Hit(kAlt)) { g_member = m->id; GoPage(kPgEquip); }
        }
    }
    if (AnybodyHurt()) {
        Hint(kAlt2, _("Heal party"));
        if (Hit(kAlt2)) HealParty();
    }
}

}  // namespace pcui
