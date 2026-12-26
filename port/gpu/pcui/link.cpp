/* The native PC UI's link to the game.  See link.h. */
#include "link.h"

#include "gpu_ipc.h"
#include "ui.h"
#include "xsg_lang.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <unordered_map>

namespace pcui {
namespace {

PmShared* g_shm;
std::unique_ptr<PmShared> g_copy;    // allocated when a menu first opens, freed when it has been closed a while
uint32_t g_seen[PM_PAGE_COUNT];
uint32_t g_gen;                      // counts page changes: a preview asked before one is stale

struct Pending { uint32_t seq; int op; bool quiet; Done done; };
std::deque<Pending> g_pending;
struct Asked { uint32_t gen = ~0u; bool waiting = false, valid = false; double used = 0; PmReply reply{}; };
std::unordered_map<uint64_t, Asked> g_asked;

struct Part { int page; size_t off, size; };
const Part kParts[] = {
    {PM_PAGE_CORE, offsetof(PmShared, core), sizeof(PmCore)},
#define X(page, member, publish, cmd) {page, offsetof(PmShared, member), sizeof(PmShared::member)},
    PM_PAGES(X)
#undef X
};

/* One page, when it changed; false: the game is writing it right now (next frame then). */
bool Copy(const Part& p) {
    const uint32_t s0 = __atomic_load_n(&g_shm->seq[p.page], __ATOMIC_ACQUIRE);
    if (s0 == g_seen[p.page]) return true;
    if (s0 & 1) return false;
    std::memcpy(reinterpret_cast<uint8_t*>(g_copy.get()) + p.off, reinterpret_cast<const uint8_t*>(g_shm) + p.off, p.size);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&g_shm->seq[p.page], __ATOMIC_RELAXED) != s0) return false;
    g_seen[p.page] = s0;
    if (p.page != PM_PAGE_CORE && p.page != PM_PAGE_OPTIONS) g_gen++;   // the clock changes no preview
    return true;
}

}  // namespace

void LinkInit(void* shm_base) {
    g_shm = shm_base ? reinterpret_cast<PmShared*>(static_cast<uint8_t*>(shm_base) + XSG_GPU_PM_OFF) : nullptr;
}

const PmShared& S() {
    static const std::unique_ptr<PmShared> none(new PmShared());
    return g_copy ? *g_copy : *none;
}

bool LinkNotice(std::string* text, bool* bad) {
    static uint32_t seen;
    if (!g_shm || g_shm->core.notice == seen) return false;
    const uint32_t s0 = __atomic_load_n(&g_shm->seq[PM_PAGE_CORE], __ATOMIC_ACQUIRE);
    if (s0 & 1) return false;   // being written: next frame
    PmCore c;
    std::memcpy(&c, &g_shm->core, sizeof c);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    if (__atomic_load_n(&g_shm->seq[PM_PAGE_CORE], __ATOMIC_RELAXED) != s0) return false;
    seen = c.notice;
    text->assign(c.notice_text, strnlen(c.notice_text, sizeof c.notice_text));
    *bad = c.notice_code != PM_OK;
    return true;
}

bool LinkGoal(PmLogHud* out) {
    if (!g_shm) return false;
    const PmLogHud& h = g_shm->loghud;
    for (int tries = 0; tries < 8; ++tries) {
        const uint32_t s0 = __atomic_load_n(&h.seq, __ATOMIC_ACQUIRE);
        if (s0 & 1) continue;
        std::memcpy(static_cast<void*>(out), const_cast<const PmLogHud*>(&h), sizeof *out);
        __atomic_thread_fence(__ATOMIC_ACQUIRE);
        if (__atomic_load_n(&h.seq, __ATOMIC_RELAXED) == s0) return true;
    }
    return false;   // being written all along: the last copy stays
}

bool LinkFrame() {
    if (!g_shm) return false;
    const bool open = __atomic_load_n(&g_shm->core.screen, __ATOMIC_ACQUIRE) != PM_SCREEN_NONE;
    if (!open) {
        g_pending.clear();
        g_asked.clear();
        g_copy.reset();   // ~1.5 MB: not kept through hours of play
        std::memset(g_seen, 0, sizeof g_seen);
        return false;
    }
    if (!g_copy) g_copy.reset(new PmShared());
    const uint32_t answered = __atomic_load_n(&g_shm->cmd_r, __ATOMIC_ACQUIRE);   // before the pages: they show at least this
    for (const Part& p : kParts)
        for (int tries = 0; tries < 50 && !Copy(p); ++tries) {}
    if (!g_seen[PM_PAGE_CORE]) return false;
    while (!g_pending.empty() && int32_t(answered - g_pending.front().seq) >= 0) {
        Pending k = std::move(g_pending.front());
        g_pending.pop_front();
        const PmReply r = g_shm->rep[(k.seq - 1) % PM_RING];
        if (r.seq != k.seq) continue;   // overwritten (more than PM_RING commands in one frame)
        if (r.code == PM_BAD) std::fprintf(stderr, "[pcui] op %d: bad command: %.*s\n", k.op, PM_MSG, r.msg);
        if (r.code == PM_DENIED && !k.quiet) Toast(r.msg, true);
        if (k.done) k.done(r);
    }
    for (auto it = g_asked.begin(); it != g_asked.end();)
        it = ui.t - it->second.used > 2.0 && !it->second.waiting ? g_asked.erase(it) : std::next(it);
    return true;
}

void Send(const Cmd& cmd, Done done) {
    if (!g_shm) return;
    const uint32_t seq = g_shm->cmd_w + 1;
    if (seq - __atomic_load_n(&g_shm->cmd_r, __ATOMIC_ACQUIRE) > PM_RING) return;   // the game stands still
    PmCmd& k = g_shm->cmd[(seq - 1) % PM_RING];
    std::memset(&k, 0, sizeof k);
    k.seq = seq;
    k.op = cmd.op;
    std::copy(cmd.arg, cmd.arg + PM_ARGS, k.arg);
    std::snprintf(k.text, sizeof k.text, "%s", cmd.text ? cmd.text : "");
    __atomic_store_n(&g_shm->cmd_w, seq, __ATOMIC_RELEASE);
    g_pending.push_back({seq, cmd.op, cmd.quiet, std::move(done)});
}

bool Waiting() {
    for (const Pending& p : g_pending)
        if (p.op != PM_CORE_SFX) return true;
    return false;
}

const PmReply* Ask(const Cmd& cmd) {
    uint64_t key = Key("ask", cmd.op);
    for (int v : cmd.arg) key = (key ^ uint32_t(v)) * 1099511628211ull;
    Asked& a = g_asked[key];
    a.used = ui.t;
    if (a.gen != g_gen && !a.waiting) {
        a.waiting = true;
        a.gen = g_gen;
        Cmd k = cmd;
        k.quiet = true;
        Send(k, [key](const PmReply& r) {
            auto it = g_asked.find(key);
            if (it == g_asked.end()) return;
            it->second.reply = r;
            it->second.waiting = false;
            it->second.valid = true;
        });
    }
    return a.valid ? &a.reply : nullptr;
}

const char* StatWord(const char* english, const char* ctx) {
    const char* disc = S().chars.stat_name[PM_CHARS_STR];   // "Strength" on the disc
    if (!*disc || !std::strcmp(disc, "Strength")) return english;
    return ctx ? C_(ctx, english) : _(english);
}

}  // namespace pcui
