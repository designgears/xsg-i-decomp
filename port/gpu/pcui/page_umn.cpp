/* The native PC UI: the U.M.N.  Mail (the box on the left, the mail on the right, its answers and attachment beside it), the
 * database's Gnosis and keywords, the areas of the Environmental Simulator, and the plug-ins.
 *
 * Which mail is open is the game's to say (PmUmn.open): reading has effects, and some mails cannot be left before they are
 * answered or talked about.  Looking through the box only peeks at mails that have been read before. */
#include "aloud.h"
#include "app.h"
#include "umn_doc.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace pcui {
namespace {

constexpr int kShion = 3;   // her party id
enum Tab { kMail, kGnosis, kWords, kAreas, kPlugins, kTabs };
int g_tab;
int g_mail = -1;            // the mail under the focus, by its id: new ones push the rows down
List g_box, g_beasts, g_words, g_areas;
List g_page;                // the text being read: only its scrolling
int g_answer = -1;          // the answer that has the focus; -1: the text has it
bool g_reading;             // a keyword's text has the focus: it is longer than the page
size_t g_line;              // the talk: the lines shown so far
int g_arrived = -1;         // a mail that came with the talk
bool g_leaving;             // asked to leave a mail or a talk and not answered yet: a second time would leave what comes next

const PmUmn& U() { return S().umn; }

/* ------------------------------------------------------------- the text on the page */
struct {
    Sheet sheet;
    int serial = -1, device = -1;
    float w = 0, scale = 0, k = 0;
} g_set;

/* The open text, set for this width at [display] text_size: again only when something about it has changed.  A mail laid out
   in the PS2's columns grows only as far as the width lets it: its frames and tables do not wrap. */
const Sheet& Page(float w) {
    const PmUmnDoc& d = U().doc;
    const float k = ReadK();
    if (d.serial != g_set.serial || g_set.device != int(ui.device == kPad) || g_set.w != w || g_set.scale != ui.s || g_set.k != k) {
        if (d.serial != g_set.serial) g_page = List();
        g_set.serial = d.serial, g_set.device = ui.device == kPad, g_set.w = w, g_set.scale = ui.s, g_set.k = k;
        if (d.fixed) {
            g_set.sheet = SetColumns(d);
            SheetScale(g_set.sheet, k > 1 ? std::min(k, std::max(1.0f, w / g_set.sheet.w)) : k);
        } else {
            g_set.sheet = SetProse(d.text, d.span, d.spans, 0, w / k, kRow, false);
            SheetScale(g_set.sheet, k);
        }
    }
    return g_set.sheet;
}

/* A mail's text as it is read aloud: the frames and bullets of the business mails left out, a word still in code said so,
   the PS2's line breaks as spaces */
std::string Said(const char* s) {
    std::string out;
    bool code = false;
    for (const char* p = s; *p;) {
        const auto* u = reinterpret_cast<const unsigned char*>(p);
        unsigned c = u[0];
        int len = 1;
        if (c >= 0xE0 && c < 0xF0 && u[1] && u[2]) c = (c & 15) << 12 | unsigned(u[1] & 63) << 6 | (u[2] & 63), len = 3;
        else if (c >= 0xC0 && c < 0xE0 && u[1]) c = (c & 31) << 6 | (u[1] & 63), len = 2;
        if (c == PM_UMN_CIPHER) {
            if (!code) out += std::string(" ") + _("(a word in code)") + " ";
            code = true;
        } else {
            code = false;
            const bool shape = (c >= 0x2500 && c < 0x2600) || c == 0x2015 || c == 0xB7 || c == '\n' || c == '\t';
            if (shape) out += ' ';
            else out.append(p, size_t(len));
        }
        p += len;
    }
    std::string tidy;
    for (char ch : out) if (ch != ' ' || (!tidy.empty() && tidy.back() != ' ')) tidy += ch;
    while (!tidy.empty() && tidy.back() == ' ') tidy.pop_back();
    return tidy;
}

/* Scrolls the text in `area`: the wheel over it always, the keys when it has the focus. */
void Scroll(const R& area, float content, bool focus) {
    List& l = g_page;
    const float room = std::max(0.0f, content - area.h), step = LineH(kRow) * 3;
    if (focus && Hit(kUp)) l.target -= step;
    if (focus && Hit(kDown)) l.target += step;
    if (Over(area)) l.target -= ui.nav.wheel * step;
    l.target = std::clamp(l.target, 0.0f, room);
    l.scroll += (l.target - l.scroll) * Follow(20);
    if (std::fabs(l.target - l.scroll) < 0.5f) l.scroll = l.target;
    l.scroll = std::clamp(l.scroll, 0.0f, room);
}

/* Asks for the text of what the focus has rested on for a moment, once. */
void Fetch(int op, int kind, int id) {
    static int want_op, want, asked;
    static double since;
    if (want_op != op || want != id) want_op = op, want = id, asked = 0, since = ui.t;
    const PmUmnDoc& d = U().doc;
    if (d.kind == kind && d.id == id) return;
    if (Waiting() || ui.t - since < (asked ? 0.6 * asked : 0.09) || asked > 4) return;
    ++asked;
    since = ui.t;
    Send(op, id);
}

/* ------------------------------------------------------------- mail */
const PmUmnMail* Find(int id) {
    for (int i = 0; i < U().mails; ++i) if (U().mail[i].id == id) return &U().mail[i];
    return nullptr;
}
const PmUmnMail* AnswerTo(int id) {
    for (int i = 0; i < U().mails; ++i) if (U().mail[i].mine && U().mail[i].reply_to == id) return &U().mail[i];
    return nullptr;
}
std::string From(const PmUmnMail& m) {
    if (!m.mine) return m.sender;
    const PmUmnMail* to = Find(m.reply_to);
    return to ? TS("Shion, to %s", to->sender) : "Shion";
}
const char* AttachIcon(int kind) {
    switch (kind) {
    case PM_UMN_ATTACH_PLUGIN: return ic::kPlug;
    case PM_UMN_ATTACH_ITEM: return ic::kFirstAidKit;
    case PM_UMN_ATTACH_WEAPON: return ic::kSword;
    case PM_UMN_ATTACH_MONEY: return ic::kCoins;
    default: return ic::kPackage;
    }
}
std::string AttachName(const PmUmnMail& m, int count) {
    if (m.attach == PM_UMN_ATTACH_MONEY) return TS("%s G", Group(count).c_str());
    if (m.attach == PM_UMN_ATTACH_UNKNOWN) return _("Attachment");
    return count > 1 ? std::string(m.attach_name) + " x" + std::to_string(count) : m.attach_name;
}

void Open(int id) {
    Cmd k{PM_UMN_READ};
    k.arg[0] = id;
    Send(k, [id](const PmReply& r) {
        if (r.code != PM_OK) return;
        Sfx(PM_SFX_OK);
        g_mail = id;
        g_answer = -1;
        g_page = List();
        if (r.msg[0]) Toast(r.msg, false);
    });
}

/* Leaves the open mail, then goes on with `then`; unless leaving it starts a talk (or the game refuses). */
void Leave(std::function<void()> then) {
    if (U().open.id < 0) { if (then) then(); return; }
    if (g_leaving) return;
    g_leaving = true;
    Send(Cmd{PM_UMN_BACK}, [then](const PmReply& r) {
        g_leaving = false;
        if (r.code != PM_OK) return;
        g_answer = -1;
        g_line = 1;
        g_arrived = r.val[1];
        if (r.val[0]) Sfx(PM_SFX_OK);
        else if (then) then();
    });
}

void SaveFile(const PmUmnMail& m) {
    Cmd k{PM_UMN_SAVE_FILE};
    k.arg[0] = m.id;
    const PmUmnMail was = m;
    auto go = [k, was] {
        Send(k, [was](const PmReply& r) {
            if (r.code != PM_OK) return;
            Sfx(PM_SFX_OK);
            const PmUmnMail* now = Find(was.id);       // its name, if it was not known before
            const PmUmnMail& m = now ? *now : was;
            Toast(m.attach == PM_UMN_ATTACH_MONEY ? TS("%s received.", AttachName(m, r.val[2]).c_str()).c_str()
                  : r.val[2] ? TS("%s saved.", AttachName(m, r.val[2]).c_str()).c_str() : _("Nothing was received."), false);
        });
    };
    if (m.attach_lost) {
        char t[200];
        if (m.attach == PM_UMN_ATTACH_UNKNOWN) TF(t, sizeof t, "You can carry up to 99 of each item. The rest of this attachment would be lost.");
        else if (m.attach_lost == m.attach_count) TF(t, sizeof t, "You already carry 99 of these. The attachment would be lost.");
        else TF(t, sizeof t, "You can carry up to 99 of these. %d of %d would be lost.", m.attach_lost, m.attach_count);
        AskYes(m.attach == PM_UMN_ATTACH_UNKNOWN ? _("Save the attachment?") : TS("Save %s?", AttachName(m, m.attach_count).c_str()), t, _("Save"), go, true);
    } else {
        go();
    }
}

void Answer(int choice) {
    const PmUmnOpen& o = U().open;
    if (o.reply == PM_UMN_REPLY_MONEY) {
        Toast(TS("You have %s G too little.", Group(o.missing).c_str()).c_str(), true);
        return;
    }
    std::string t = std::string("\"") + o.choice[choice].subject + "\"\n";
    if (o.cost > 0) t += TS("This costs %s G. %s G are left afterwards.\n", Group(o.cost).c_str(), Group(U().money - o.cost).c_str());
    t += _("You can't change your reply later.");
    Cmd k{PM_UMN_REPLY};
    k.arg[0] = o.id;
    k.arg[1] = choice;
    AskYes(_("Send this reply?"), t, _("Send"), [k] {
        Send(k, [](const PmReply& r) {
            if (r.code != PM_OK) return;
            Sfx(PM_SFX_OK);
            g_answer = -1;
            Toast(_("Reply sent."), false);
        });
    }, true);
}

// Subject over sender, spaced by their sizes, which text_size and a small screen grow.
float MailRowH() { return 22 + Step(kRow, kRow, 25) + Step(kRow, kLabel, 29); }

void MailRow(const PmUmnMail& m, const R& r, Look l) {
    const R q = r.in(0, 2);
    const float y1 = q.y + Step(kRow, kRow, 25), y2 = y1 + Step(kRow, kLabel, 29);
    const bool fresh = !m.read && !m.mine;
    Slab(q, l);
    Icon(kIcoS, m.mine ? ic::kUploadSimple : fresh ? ic::kEnvelope : ic::kEnvelopeOpen, q.x + 30, q.cy(),
         l == kFocus ? c::kInk : fresh ? c::kGold : c::kText3);
    const ImU32 quiet = l == kFocus ? InkOf(l) : l == kCurrent ? c::kGold : c::kText2;
    const float x = q.x + 60, w = q.r() - x - (m.attach ? 58 : 20);
    Text(fresh ? kRowB : kRow, x, y1, fresh && l != kFocus ? c::kText : quiet, m.subject, kL, w);
    const float tag = m.replied ? TextW(kMicro, _("Replied")) + 14 : 0;
    Text(kLabel, x, y2, l == kPlain && !fresh ? c::kText3 : Ink2Of(l), From(m).c_str(), kL, w - tag);
    if (tag > 0) Text(kMicro, x + w, y2 + 1, l == kFocus ? Ink2Of(l) : c::kText3, _("Replied"), kRt);
    if (m.attach) Icon(kIcoS, m.saved ? ic::kCheck : ic::kPackage, q.r() - 30, q.cy(), l == kFocus ? c::kInk : m.saved ? c::kText3 : c::kGold);
}

/* One line that says how something stands */
float Note(const R& r, const char* icon, ImU32 col, const char* s) {
    Icon(kIcoS, icon, r.x + 13, r.y + 14, col);
    return std::max(28.0f, Para(kBody, r.x + 38, r.y, r.w - 38, col == c::kWarn ? c::kWarn : c::kText2, s));
}

std::vector<const PmUmnMail*> Chain(const PmUmnMail& m) {     // the PS2's "History"
    std::vector<const PmUmnMail*> v;
    for (int id = m.thread, n = 0; id >= 0 && n < 24; ++n) {
        const PmUmnMail* k = Find(id);
        if (k) v.push_back(k);
        id = k ? k->next : -1;
    }
    return v;
}

/* Beside the mail: what is attached, how to answer it, and the mails it belongs with */
void Rail(R r, const PmUmnMail& m, const std::vector<const PmUmnMail*>& chain) {
    const PmUmnOpen& o = U().open;
    const bool open = o.id == m.id;
    if (m.attach) {
        Heading(r.x, r.y + 12, _("Attachment"), r.w);
        r.top(34);
        const bool known = m.attach != PM_UMN_ATTACH_UNKNOWN;
        R card = r.top(m.saved ? 84 : 148, 28);
        Fill(card, c::kRaised, 12);
        const R box{card.x + 14, card.y + 14, 56, 56};
        Fill(box, c::kWell, 9);
        Icon(kIcoM, AttachIcon(m.attach), box.cx(), box.cy(), m.saved ? c::kText3 : c::kGold);
        const float x = box.r() + 16, w = card.r() - x - 16;
        Text(kRowB, x, card.y + 29, c::kText, AttachName(m, m.attach_count).c_str(), kL, w);
        Text(kLabel, x, card.y + 58, m.saved ? c::kUp : c::kText2, m.saved ? _("Saved") : known ? _("Not saved yet") : _("Read the mail to reveal it"), kL, w);
        if (!m.saved) {
            const R b{card.x + 14, card.b() - 62, card.w - 28, 48};
            Fill(b, Over(b) ? Fade(c::kText, 0.16f) : Fade(c::kText, 0.07f), 9);
            const float pw = Prompt(kAlt, 0, 0, 25, false), tw = TextW(kRowB, _("Save"));
            Prompt(kAlt, b.cx() - (pw + 12 + tw) * 0.5f, b.cy(), 25);
            Text(kRowB, b.cx() + (pw + 12 - tw) * 0.5f, b.cy(), c::kText, _("Save"));
            if (Clicked(b)) PressNext(kAlt);
        }
    }

    const PmUmnMail* sent = m.replied ? AnswerTo(m.id) : nullptr;
    if ((open && o.reply != PM_UMN_REPLY_NONE) || m.replied) {
        Heading(r.x, r.y + 12, _("Reply"), r.w);
        r.top(34);
        if (m.replied) {
            r.top(Note(r, ic::kCheckCircle, c::kUp, sent ? TS("Sent: %s", sent->subject).c_str() : _("Sent.")) + 28);
        } else if (o.reply == PM_UMN_REPLY_LATE) {
            r.top(Note(r, ic::kClock, c::kText3, _("It is too late to reply.")) + 28);
        } else if (o.reply == PM_UMN_REPLY_TALK) {
            r.top(Note(r, ic::kInfo, c::kText3, _("Shion wants to talk about this first. Go back to start the conversation.")) + 28);
        } else {
            if (o.must_reply) r.top(Note(r, ic::kInfo, c::kText3, _("You have to reply to this mail before doing anything else.")) + 14);
            if (o.cost > 0) {
                const struct { const char* n; int v; ImU32 col; } f[2] = {
                    {N_("Cost"), o.cost, o.missing ? c::kWarn : c::kText}, {N_("You have"), U().money, c::kText}};
                for (const auto& q : f) {
                    const R row = r.top(42);
                    Text(kLabel, row.x, row.cy(), c::kText2, _(q.n));
                    Num(kNum, row.r(), row.cy(), q.col, q.v, "G");
                    Line(row.x, row.b() - 1, row.r(), row.b() - 1, c::kLine, 1);
                }
                r.top(16);
            }
            for (int i = 0; i < o.choices && i < PM_UMN_REPLIES; ++i) {
                if (!o.choice[i].id) continue;
                const R b = r.top(54, 8);
                if (Clicked(b)) g_answer = i;
                const Look l = g_answer == i ? kFocus : Over(b) ? kHover : kPlain;
                const bool can = o.reply == PM_UMN_REPLY_OK;
                Fill(b, c::kRaised, 9);
                Slab(b, l);
                Icon(kIcoS, ic::kUploadSimple, b.x + 28, b.cy(), l == kFocus ? InkOf(l, can) : can ? c::kText2 : c::kText3);
                Text(kRow, b.x + 54, b.cy(), InkOf(l, can), o.choice[i].subject, kL, b.w - 70);
                if ((g_answer == i && Hit(kOk)) || Clicked(b)) Answer(i);
            }
            r.top(20);
        }
    }

    if (chain.size() > 1) {
        Heading(r.x, r.y + 12, _("Conversation"), r.w);
        r.top(32);
        for (const PmUmnMail* k : chain) {
            if (r.h < 42) break;
            const R q = r.top(42);
            const bool on = k->id == m.id;
            if (Over(q) && !on) Slab(q, kHover);
            const bool fresh = !k->read && !k->mine;
            Icon(kIcoS, k->mine ? ic::kUploadSimple : fresh ? ic::kEnvelope : ic::kEnvelopeOpen, q.x + 14, q.cy(), on ? c::kGold : c::kText3);
            Text(kLabel, q.x + 38, q.cy(), on ? c::kGold : c::kText2, k->subject, kL, q.w - 44);
            if (Clicked(q) && !on) {
                const int id = k->id;
                Leave([id] { Open(id); });
            }
        }
    }
}

/* The text with its ground and pictures; returns whether it is longer than its place. */
bool Letter(const R& area, bool focus) {
    const PmUmnDoc& d = U().doc;
    const Sheet& s = Page(area.w - 28);
    Scroll(area, s.h, focus);
    PushClip(area);
    const float y = area.y - g_page.scroll, x = area.x;
    // the pictures keep the lines the PS2 left free for them, and their own shape
    const float sx = kUmnCell / 10 * s.k, sy = kUmnLine / 24 * s.k, k = std::min(sx, sy);
    for (int i = 0; i < d.images && i < PM_UMN_IMAGES - 1; ++i) {
        const PmUmnImage& im = d.image[i];
        const uint64_t tex = UmnPicture(d.serial, i + 1);
        const float w = float(im.w) * k, h = float(im.h) * k;
        const R q{x + (float(im.x) + float(im.w) * 0.5f) * sx - w * 0.5f, y + (float(im.y) + float(im.h) * 0.5f) * sy - h * 0.5f, w, h};
        if (q.b() < area.y || q.y > area.b()) continue;
        if (tex) Image(tex, q);
        else Fill(q, c::kWell);
    }
    SheetDraw(s, x, y, area);
    PopClip();
    ListScrollbar(g_page, area, s.h, 1);
    return s.h > area.h + 1;
}

/* The conversation so far, down the page; once that is full the newest line stays at the foot. */
void Talk(const R& r) {
    static struct { std::vector<Sheet> line; std::vector<float> top; int event; float w, scale, k; } set;     // each line in type, once
    const PmUmnTalk& t = U().talk;
    const int n = std::clamp(int(g_line), 1, t.lines);
    const float w = std::min(r.w - 110, 900.0f), x = r.x + 92, k = ReadK();
    auto head = [&](int i) { return i == 0 || t.line[i - 1].speaker != t.line[i].speaker; };
    if (set.event != t.event || set.w != w || set.scale != ui.s || set.k != k || int(set.line.size()) != t.lines) {
        set.event = t.event, set.w = w, set.scale = ui.s, set.k = k;
        set.line.clear();
        set.top.clear();
        float y = 0;
        for (int i = 0; i < t.lines; ++i) {
            y += head(i) ? (i ? 56.0f : 34.0f) : 10.0f;
            set.top.push_back(y);
            set.line.push_back(SetProse(t.pool + t.line[i].text, t.span, t.spans, t.line[i].text, w / k, kRow, true));
            SheetScale(set.line.back(), k);
            y += std::max(set.line.back().h, head(i) ? 36.0f : 0.0f);
        }
    }
    static int told_event = -1, told = -1;     // the newest line, once, with who says it
    if (told_event != t.event || told != n) {
        told_event = t.event, told = n;
        AloudNow(TS("%s: %s", t.line[n - 1].speaker == PM_UMN_SPEAKER_SHION ? "Shion" : _("Her A.I."), Said(t.pool + t.line[n - 1].text).c_str()));
    }
    const float y0 = r.y + std::min(0.0f, r.h - set.top[size_t(n - 1)] - set.line[size_t(n - 1)].h);
    PushClip(r);
    for (int i = 0; i < n; ++i) {
        const float y = y0 + set.top[size_t(i)];
        if (y + set.line[size_t(i)].h + 40 < r.y) continue;
        const bool shion = t.line[i].speaker == PM_UMN_SPEAKER_SHION, now = i == n - 1;
        SheetDraw(set.line[size_t(i)], x, y, r, now ? 0 : 0.42f);
        if (!head(i)) continue;
        Text(kLabel, x, y - 20, now ? (shion ? c::kText : c::kEp) : c::kText3, shion ? "Shion" : _("Her A.I."));
        const R f{r.x, y - 32, 68, 68};
        Fill(f, c::kWell, 10);
        if (shion) Face(kShion, f, 10, now ? 0 : 0.45f);
        else Icon(kIcoM, ic::kRobot, f.cx(), f.cy(), now ? c::kEp : c::kText3);
    }
    PopClip();
}

void TalkEnd() {
    if (g_leaving) return;
    g_leaving = true;
    Send(Cmd{PM_UMN_TALK_END}, [](const PmReply&) {
        g_leaving = false;
        if (g_arrived >= 0) Toast(_("New mail has arrived."), false);
        g_arrived = -1;
        const int reply = U().open.reply;      // an answer is due now: the mail stays, but OK must not run on into one
        if (reply != PM_UMN_REPLY_OK && reply != PM_UMN_REPLY_MONEY) Leave(nullptr);
    });
}

void Mail(R b) {
    const PmUmn& u = U();
    if (!u.mails) { Panel(b); Empty(b, ic::kEnvelope, _("No mail.")); return; }
    const bool open = u.open.id >= 0, talking = open && u.talk.event && u.talk.lines > 0;
    if (open) g_mail = u.open.id;
    int cur = -1;
    for (int i = 0; i < u.mails; ++i) if (u.mail[i].id == g_mail) cur = i;
    if (cur < 0) {             // the newest one that is waiting to be read
        cur = 0;
        for (int i = u.mails; i-- > 0;) if (!u.mail[i].read && !u.mail[i].mine) cur = i;
        g_mail = u.mail[cur].id;
        g_box.scroll = g_box.target = std::max(0.0f, float(cur - 1) * 76);
    }

    // a narrow window shows the box or the mail; the open mail then has the room for its side
    const bool narrow = b.w < 1500;
    if (!(narrow && open)) {
        R left = narrow ? b.left(std::floor(b.w * 0.4f), 20) : b.left(std::min(b.w * 0.31f, 560.0f), 20);
        Panel(left);
        g_box.sel = cur;
        const bool keep = ui.block;
        ui.block |= talking;       // nothing else before it is over
        const int act = ListRun(g_box, left.in(12, 12), MailRowH(), u.mails, !open, [&](int i, const R& r, Look l) { MailRow(u.mail[i], r, l); });
        ui.block = keep;
        const int go = open && g_box.clicked ? g_box.sel : act;       // from an open mail one click goes to another
        if (!open) g_mail = u.mail[cur = g_box.sel].id;
        else g_box.sel = cur;
        if (go >= 0 && !(open && u.mail[go].id == u.open.id)) {
            const int id = u.mail[go].id;
            Leave([id] { Open(id); });
        }
    }
    const PmUmnMail& m = u.mail[cur];
    const bool fresh = !m.read && !m.mine;
    if (!open && !fresh) Fetch(PM_UMN_PEEK, PM_UMN_DOC_MAIL, m.id);
    const bool here = u.doc.kind == PM_UMN_DOC_MAIL && u.doc.id == m.id;

    Panel(b);
    // the paper: the tile the PS2 fills the page with, under the ink
    if (const uint64_t tile = here && !talking ? UmnPicture(u.doc.serial, 0) : 0) {
        const float side = 64;
        for (const R& part : {R{b.x, b.y, b.w, b.h - 18}, R{b.x, b.b() - 18, b.w - 18, 18}}) {     // not over the cut corner
            PushClip(part);
            for (float y = b.y; y < b.b(); y += side)
                for (float x = b.x; x < b.r() && y + side > part.y && y < part.b(); x += side)
                    Image(tile, {x, y, side, side}, {0, 0}, {1, 1}, IM_COL32(110, 110, 110, 50));
            PopClip();
        }
    }
    R in = b.in(36, 28);
    R head = in.top(66, 22);
    Text(kHead, head.x, head.y + 16, c::kText, m.subject, kL, head.w);
    Text(kLabel, head.x, head.y + 50, c::kText2, (m.mine ? TS("Sent by %s", From(m).c_str()) : TS("From %s", From(m).c_str())).c_str(), kL, head.w);
    Line(in.x, in.y - 11, in.r(), in.y - 11, c::kLine);

    if (talking) {
        if (Hit(kOk) || Clicked(b)) {
            Sfx(PM_SFX_MOVE);
            if (int(g_line) < u.talk.lines) ++g_line;
            else TalkEnd();
        }
        Talk(in);
        Hint(kOk, int(g_line) < u.talk.lines ? _("Next") : _("Done"));
        if (int(g_line) < u.talk.lines) Hint(kBack, _("Skip conversation"));
        if (Back()) TalkEnd();
        return;
    }
    if (open && u.talk.event) TalkEnd();       // a talk without a line (the disc)

    const float text_w = 47.4f * kUmnCell + 28;
    R rail = in;
    const std::vector<const PmUmnMail*> chain = Chain(m);
    const bool side = in.w - text_w > 330 && (m.attach || m.replied || (open && u.open.reply != PM_UMN_REPLY_NONE) || chain.size() > 1);
    if (side) {
        const R page = rail.left(text_w, 40);
        Line(rail.x - 20, rail.y, rail.x - 20, rail.b(), c::kLine);
        in = page;
        Rail(rail, m, chain);
    }

    bool more = false;
    if (fresh && !open) {
        Icon(kIcoL, ic::kEnvelope, in.cx(), in.cy() - 60, c::kGold);
        Text(kRow, in.cx(), in.cy() + 8, c::kText2, _("Unread"), kC);
        if (m.attach && !m.saved && !side) Text(kLabel, in.cx(), in.cy() + 42, c::kText3, _("Has an attachment"), kC);
        const R btn{in.cx() - 110, in.cy() + 70, 220, 54};
        if (Button(btn, _("Read"), false)) Open(m.id);
    } else if (here) {
        more = Letter(in, open && g_answer < 0);
        static int told = -1;  // an opened mail, whole, once
        if (open && told != u.doc.serial) {
            told = u.doc.serial;
            AloudPage(AloudJoin({m.subject, m.mine ? TS("Sent by %s", From(m).c_str()) : TS("From %s", From(m).c_str()), Said(u.doc.text)}));
        }
    }

    // ---- what the buttons do
    const bool answers = open && (u.open.reply == PM_UMN_REPLY_OK || u.open.reply == PM_UMN_REPLY_MONEY);
    if (!answers) g_answer = -1;
    if (open && g_answer >= 0) {
        const int was = g_answer;
        auto step = [&](int d) {
            for (int i = g_answer + d; i >= 0 && i < u.open.choices; i += d)
                if (u.open.choice[i].id) { g_answer = i; break; }
        };
        if (Hit(kUp)) step(-1);
        if (Hit(kDown)) step(1);
        if (was != g_answer) Sfx(PM_SFX_MOVE);
        Hint(kOk, _("Send reply"));
        Hint(kBack, _("Back to mail"));
        if (Hit(kLeft) || Back()) g_answer = -1;
    } else if (open) {
        if (answers) {
            Hint(kOk, _("Reply"));
            if (Hit(kOk) || Hit(kRight)) {
                for (g_answer = 0; g_answer < u.open.choices - 1 && !u.open.choice[g_answer].id;) ++g_answer;
                Sfx(PM_SFX_MOVE);
            }
        }
        if (more) Hint(kDown, _("Scroll"));
        const std::vector<float>& mark = g_set.sheet.mark;
        const float room = std::max(0.0f, g_set.sheet.h - in.h);
        if (more && !mark.empty() && (mark.size() > 1 || mark[0] > in.h * 0.5f)) {
            Hint(kAlt2, _("Next part"));
            if (Hit(kAlt2)) {
                float to = 0;
                for (float y : mark) if (y > g_page.target + 4 && g_page.target < room - 1) { to = y; break; }
                g_page.target = std::min(to, room);
                Sfx(PM_SFX_MOVE);
            }
        }
        if (m.attach && !m.saved) Hint(kAlt, _("Save attachment"));
        if (!u.open.must_reply) Hint(kBack, u.open.talk ? _("Talk about it") : _("Back to inbox"));   // Back starts Shion's talk then
        else Hint(kOk, _("Reply"));      // the only way out: Back says so
        if (Back()) Leave(nullptr);
    } else {
        Hint(kOk, _("Read"));
        if (m.attach && !m.saved) Hint(kAlt, _("Save attachment"));
    }
    if (Hit(kAlt) && m.attach && !m.saved) SaveFile(m);
}

/* ------------------------------------------------------------- the database */
void Gnosis(R b) {
    // kElements: the bits after those, "Ar" and "Cu", are on none of the disc's Gnosis
    const PmUmn& u = U();
    std::vector<const PmUmnGnosis*> v;
    for (const PmUmnGnosis& g : u.gnosis) if (g.found) v.push_back(&g);
    if (v.empty()) { Panel(b); Empty(b, ic::kSkull, _("No entries yet. Gnosis are added once you defeat them.")); return; }
    R left = b.left(std::floor(b.w * 0.42f), 24);
    Panel(left);
    ListRun(g_beasts, left.in(12, 12), 52, int(v.size()), true, [&](int i, const R& r, Look l) {
        const PmUmnGnosis& g = *v[size_t(i)];
        const R q = r.in(0, 2);
        Slab(q, l);
        Icon(kIcoS, ic::kSkull, q.x + 30, q.cy(), l == kFocus ? c::kInk : g.analysed ? c::kText2 : c::kText3);
        Text(kRow, q.x + 60, q.cy(), InkOf(l), g.name, kL, q.w - 240);
        if (!g.analysed) Text(kLabel, q.r() - 24, q.cy(), l == kFocus ? Ink2Of(l) : c::kText3, _("Not analyzed"), kRt);
    });
    const PmUmnGnosis& g = *v[size_t(g_beasts.sel)];
    Panel(b);
    R in = b.in(36, 30);
    Fill({in.x, in.y, 60, 60}, c::kWell, 10);
    Icon(kIcoM, ic::kSkull, in.x + 30, in.y + 30, c::kGold);
    Text(kHead, in.x + 80, in.y + 17, c::kText, g.name, kL, in.w - 80);
    Text(kLabel, in.x + 80, in.y + 50, c::kText2, g.analysed ? _("Analyzed") : _("Defeated, not analyzed"));
    in.top(92);
    // not analyzed: the same figures, weaknesses and drops, each a "?", under how to learn them (the note alone left the
    // panel empty, and the Progress page's enemy book shows what is not known the same way)
    const bool known = g.analysed;
    // TR: Analyze is the battle command
    if (!known) in.top(Note(in, ic::kInfo, c::kText3, _("Use Analyze in battle to reveal its stats, weaknesses and drops.")) + 18);
    // TR: HP is hit points, T.Pts, E.Pts and S.Pts are the tech, Ether and skill points
    const struct { const char* n; int v; const char* unit; } f[6] = {{N_("HP"), g.hp, ""}, {N_("T.Pts"), g.tpts, ""}, {N_("Experience"), g.exp, ""},
                                                                    {N_("E.Pts"), g.epts, ""}, {N_("Money"), g.money, "G"}, {N_("S.Pts"), g.spts, ""}};
    const float cw = (in.w - 32) / 2;
    for (int i = 0; i < 6; ++i) {
        const R q{in.x + float(i % 2) * (cw + 32), in.y + float(i / 2) * 46, cw, 46};
        if (i == 4 && known && !g.money) continue;      // the Gnosis carry none
        Text(kLabel, q.x, q.cy(), c::kText2, _(f[i].n));
        if (known) Num(kNum, q.r(), q.cy(), c::kText, f[i].v, f[i].unit);
        else Text(kNum, q.r(), q.cy(), c::kText3, "?", kRt);
        Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
    }
    in.top(3 * 46 + 30);
    Heading(in.x, in.y + 12, _("Weak to"), in.w);
    in.top(36);
    float x = in.x;
    for (int i = 0; i < 8 && known; ++i) {
        if (!(g.weak >> i & 1)) continue;
        const float w = TextW(kRowB, _(kElements[i])) + 36;
        if (x + w > in.r()) x = in.x, in.top(54);
        Fill({x, in.y, w, 44}, c::kRaised, 9);
        Text(kRowB, x + 18, in.y + 22, c::kText, _(kElements[i]));
        x += w + 8;
    }
    if (!g.weak || !known) Text(kRow, in.x, in.y + 20, c::kText3, known ? _("Nothing") : "?");
    in.top(74);
    Heading(in.x, in.y + 12, _("Drops"), in.w);
    in.top(30);
    const struct { const char* n; const char* v; } d[2] = {{N_("Often"), g.item}, {N_("Rarely"), g.rare}};
    for (const auto& k : d) {
        const R q = in.top(46);
        Text(kLabel, q.x, q.cy(), c::kText2, _(k.n));
        Text(kRow, q.x + 120, q.cy(), known && k.v[0] ? c::kText : c::kText3, !known ? "?" : k.v[0] ? k.v : _("Nothing"), kL, q.w - 120);
        Line(q.x, q.b() - 1, q.r(), q.b() - 1, c::kLine, 1);
    }
}

void Words(R b) {
    const PmUmn& u = U();
    std::vector<const PmUmnKeyword*> v;
    struct Initial { int c, first, found; };
    std::vector<Initial> index;
    for (int i = 0; i < u.keywords; ++i) {
        const PmUmnKeyword& k = u.keyword[i];
        if (index.empty() || index.back().c != k.letter) index.push_back({k.letter, int(v.size()), 0});
        if (!k.found) continue;
        index.back().found++;
        v.push_back(&k);
    }
    if (v.empty()) { Panel(b); Empty(b, ic::kBookOpen, _("No entries yet. Keywords are added as they come up in the story.")); return; }
    R left = b.left(std::floor(b.w * 0.42f), 24);
    Panel(left);
    R in = left.in(12, 12);
    const R strip = in.left(44, 10);
    int cur = 0;
    for (size_t i = 0; i < index.size(); ++i) if (index[i].found && index[i].first <= g_words.sel) cur = int(i);
    auto jump = [&](int i) {
        const float room = std::max(0.0f, float(v.size()) * 48 - in.h);
        g_words.sel = index[size_t(i)].first;
        g_words.target = std::min(room, float(g_words.sel) * 48);
        Sfx(PM_SFX_MOVE);
    };
    if (!g_reading) {
        const int n = int(index.size());
        for (int d : {-1, 1})
            if (Hit(d < 0 ? kLeft : kRight)) {
                int i = cur;
                do i = (i + d + n) % n;
                while (!index[size_t(i)].found);
                jump(cur = i);
            }
    }
    const float lh = std::min(strip.h / float(index.size()), 34.0f);
    for (size_t i = 0; i < index.size(); ++i) {
        const R q{strip.x, strip.y + float(i) * lh, strip.w, lh};
        const char one[2] = {char(index[i].c), 0};
        const bool on = int(i) == cur, some = index[i].found > 0;
        if (Over(q) && some && !on) Fill(q, IM_COL32(255, 255, 255, 20));
        if (on) Fill(q, Fade(c::kGold, 0.16f));
        Text(kLabel, q.cx(), q.cy(), on ? c::kGold : some ? c::kText2 : Fade(c::kText3, 0.5f), one, kC);
        if (some && Clicked(q)) g_reading = false, jump(int(i));
    }
    const int act = ListRun(g_words, in, 48, int(v.size()), !g_reading, [&](int i, const R& r, Look l) {
        const R q = r.in(0, 1);
        Slab(q, l);
        Text(kRow, q.x + 20, q.cy(), InkOf(l), v[size_t(i)]->name, kL, q.w - 50);
    });
    if (g_words.clicked) g_reading = false;
    const PmUmnKeyword& k = *v[size_t(g_words.sel)];
    Fetch(PM_UMN_KEYWORD, PM_UMN_DOC_KEYWORD, k.id);

    Panel(b);
    R p = b.in(36, 30);
    Text(kHead, p.x, p.y + 16, c::kText, k.name, kL, p.w);
    p.top(56);
    bool more = false;
    if (u.doc.kind == PM_UMN_DOC_KEYWORD && u.doc.id == k.id) {
        more = Letter({p.x, p.y, std::min(p.w, 900.0f), p.h}, g_reading);
        AloudHelp(Said(u.doc.text));   // after the name, which the list's focus says: the whole text, after a moment as help is
    }
    if (!more) g_reading = false;
    if (g_reading) {
        Hint(kDown, _("Scroll"));
        Hint(kBack, _("Back to list"));
        if (Back()) g_reading = false;
        return;
    }
    if (more) {
        Hint(kOk, _("Read more"));
        if (act >= 0) g_reading = true, Sfx(PM_SFX_OK);
    }
    Hint(kRight, _("Next letter"));
}

/* ------------------------------------------------------------- the simulator, the plug-ins */
void Areas(R b) {
    const PmUmn& u = U();
    if (!u.areas) { Panel(b); Empty(b, ic::kPlanet, _("No areas available yet.")); return; }
    R left = b.left(std::floor(b.w * 0.42f), 24);
    Panel(left);
    int act = ListRun(g_areas, left.in(12, 12), 64, u.areas, true, [&](int i, const R& r, Look l) {
        const R q = r.in(0, 2);
        Slab(q, l);
        Icon(kIcoS, ic::kPlanet, q.x + 32, q.cy(), l == kFocus ? c::kInk : u.at_evs ? c::kGold : c::kText3);
        Text(kRow, q.x + 64, q.cy(), InkOf(l), u.area[i].name, kL, q.w - 84);
    });
    if (g_areas.clicked) act = g_areas.sel;     // choosing an area shows nothing new: a click asks at once
    const PmUmnArea& a = u.area[g_areas.sel];
    Panel(b);
    R in = b.in(36, 30);
    Fill({in.x, in.y, 60, 60}, c::kWell, 10);
    Icon(kIcoM, ic::kPlanet, in.x + 30, in.y + 30, c::kGold);
    Text(kHead, in.x + 80, in.y + 17, c::kText, a.name, kL, in.w - 80);
    Text(kLabel, in.x + 80, in.y + 50, c::kText2, _("Environmental Simulator (EVS)"));
    in.top(92);
    in.top(Para(kBody, in.x, in.y, in.w, c::kText, _("Returns you to this area so that you can find what you missed.")) + 24);
    Note(in, u.at_evs ? ic::kCheckCircle : ic::kInfo, u.at_evs ? c::kUp : c::kText3,
         u.at_evs ? _("You are standing at an EVS point and can start from here.")
                  : _("To start, go to an EVS point and open the menu."));
    if (u.at_evs) Hint(kOk, _("Start simulation"));
    if (act < 0) return;
    if (!u.at_evs) { Toast(_("Only available at an EVS point."), true); return; }
    Cmd k{PM_UMN_SIMULATE};
    k.arg[0] = act;
    AskYes(TS("Go to %s?", u.area[act].name), _("This closes the menu and starts the simulation."), _("Go"), [k] { Send(k); });
}

void Plugins(R b) {
    std::vector<const PmUmnPlugin*> v;
    for (const PmUmnPlugin& p : U().plugin) if (p.owned) v.push_back(&p);
    if (v.empty()) { Panel(b); Empty(b, ic::kPlug, _("No plug-ins yet. They arrive as mail attachments.")); return; }
    const float gap = 16, w = (b.w - gap) / 2, h = 164;
    for (size_t i = 0; i < v.size(); ++i) {
        const R q{b.x + float(i % 2) * (w + gap), b.y + float(i / 2) * (h + gap), w, h};
        Panel(q);
        const R box{q.x + 28, q.y + 28, 60, 60};
        Fill(box, c::kWell, 10);
        Icon(kIcoM, ic::kPlug, box.cx(), box.cy(), c::kGold);
        const float x = box.r() + 22, tw = q.r() - x - 28;
        Text(kRowB, x, q.y + 42, c::kText, v[i]->name, kL, tw);
        std::string d = v[i]->desc;
        std::replace(d.begin(), d.end(), '\n', ' ');
        Para(kBody, x, q.y + 62, tw, c::kText2, d.c_str(), 3);
    }
}

void Locked(const R& b, const char* s) {
    Panel(b);
    Empty(b, ic::kLock, s);
}

}  // namespace

void PageUmn(const R& body) {
    const PmUmn& u = U();
    if (Entered()) {
        g_answer = -1, g_reading = g_leaving = false;
        if (u.open.id < 0) g_mail = -1;
    }
    R b = body;
    if (!u.ready) {
        Panel(b);
        Empty(b, ic::kWarning, _("The U.M.N. could not be read from the disc."));
        Hint(kOk, _("Try again"));
        if (Hit(kOk)) Send(Cmd{PM_UMN_BACK});
        return;
    }
    if (u.event) {             // the story has opened the mail box: there is nothing else
        const R head = b.top(56, 20);
        Icon(kIcoM, ic::kEnvelope, head.x + 19, head.cy(), c::kGold);
        Text(kHead, head.x + 52, head.cy(), c::kText, _("Mail"));
        Text(kMicro, head.r(), head.cy() + 3, c::kText3, "G", kRt);
        Num(kNum, head.r() - 18, head.cy(), c::kText, u.money);
        Mail(b);
        return;
    }

    R strip = b.top(48, 20);
    static const char* const kNames[kTabs] = {N_("Mail"), N_("Gnosis"), N_("Keywords"), N_("Simulator"), N_("Plug-ins")};
    const uint32_t dim = (u.has_database ? 0u : 1u << kGnosis | 1u << kWords) | (u.has_simulator ? 0u : 1u << kAreas);
    const bool talking = u.open.id >= 0 && u.talk.event;
    int to = g_tab;
    if (!talking) {
        if (Hit(kPrevSub)) to = (g_tab + kTabs - 1) % kTabs, Sfx(PM_SFX_MOVE);
        if (Hit(kNextSub)) to = (g_tab + 1) % kTabs, Sfx(PM_SFX_MOVE);
    }
    float x = strip.x + Prompt(kPrevSub, strip.x, strip.cy(), 24) + 8;
    const bool keep = ui.block;
    ui.block |= talking;
    Tabs({x, strip.y, strip.w, strip.h}, kNames, kTabs, &to, kLabel, 20, dim);
    ui.block = keep;
    if (u.unread) Disc(x + 20 + TextW(kLabel, _(kNames[kMail])) + 7, strip.cy() - 10, 4, g_tab == kMail ? c::kInk : c::kGold);
    x = TabsEnd();
    Prompt(kNextSub, x + 4, strip.cy(), 24);
    if (to != g_tab) {
        auto turn = [to] { g_tab = to, g_reading = false, g_answer = -1; };
        if (g_tab == kMail) Leave(turn);
        else turn();
    }
    char sum[64] = "";
    if (g_tab == kMail && u.unread) TFN(sum, sizeof sum, u.mails, "%d mail, %d unread", "%d mails, %d unread", u.mails, u.unread);
    else if (g_tab == kMail) TFN(sum, sizeof sum, u.mails, "%d mail", "%d mails", u.mails);
    if (g_tab == kGnosis && u.has_database) TFN(sum, sizeof sum, u.gnosis_found, "%d recorded", "%d recorded", u.gnosis_found);
    if (g_tab == kWords && u.has_database) TF(sum, sizeof sum, "%d of %d found", u.keywords_found, u.keywords);
    Text(kLabel, strip.r(), strip.cy(), c::kText2, sum, kRt);

    switch (g_tab) {
    case kMail: Mail(b); break;
    case kGnosis:
        if (u.has_database) Gnosis(b);
        else Locked(b, _("Requires the Database Plug-in, which arrives as a mail attachment."));
        break;
    case kWords:
        if (u.has_database) Words(b);
        else Locked(b, _("Requires the Database Plug-in, which arrives as a mail attachment."));
        break;
    case kAreas:
        if (u.has_simulator) Areas(b);
        else Locked(b, _("Requires the EVS Plug-in, which arrives as a mail attachment."));
        break;
    default: Plugins(b); break;
    }
}

}  // namespace pcui
