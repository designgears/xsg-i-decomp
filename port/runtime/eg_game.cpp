/*
 * [renderer] engine = new, the game's side: the parts of the models, with the program and the constants each is drawn with
 * (eg_ipc.h).  nml_packet_add.c calls at packet build and puts a MARK before a part's geometry; when the VIF stream gets
 * there (gs_bridge.cpp) VU1 data memory holds just what the program would read, and the part goes out.
 */
#include "eg_game.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <map>
#include <vector>

#include "disc_race.h"
#include "eg_ipc.h"
#include "../gpu/engine/eg_program.cpp"      /* which programs the renderer has: one table for both */
#include "gpu_client.h"
extern "C" {
#include "xsg_rt.h"
#include "xsg_settings.h"
extern int xsg_mouse_model_tag(int slot);
extern std::uint8_t s_aNormalTbl[];
extern int xsg_freecam_on(void);
extern int xsg_sky_mark(const void* block);
extern int xsg_patch_beside(const void* block);
extern char actor[];        /* act_1.h, 64 of 0xa70 bytes */
extern char GameLoopState[];
}

namespace {
using u8 = std::uint8_t;
using u16 = std::uint16_t;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

template <class T> T Get(const void* p, std::size_t off) { T v; std::memcpy(&v, static_cast<const u8*>(p) + off, sizeof v); return v; }
u32 Address(const void* p) { return u32(reinterpret_cast<std::uintptr_t>(p)); }

struct Pending {
    const u8 *block, *set;
    int own;                /* the set is of the model's own kind (nmlPacketTextureTrans), else an .xtx */
    u32 slot, family, camera, status, level, shadow;
    float place[4][4];
};
constexpr u32 kQueue = 4096;
Pending g_q[kQueue];
u32 g_head;                 /* the next to be queued; the MARK holds its low 12 bits */

/* Now, at packet build */
const u8* g_set;
int g_set_own;
u32 g_camera;
EgCamera g_cams[64], g_cam_last;
bool g_cam_have;

u64 Mix(u64 h, u64 v) { h = (h ^ v) * 0x9e3779b97f4a7c15ull; return h ^ h >> 29; }
/* Some of it, to notice another file at the same place */
u64 Some(const u8* p, u32 n) {
    u64 h = n;
    const u32 step = n < 1024 ? 8 : (n / 128) & ~7u;
    for (u32 i = 0; i + 8 <= n; i += step) h = Mix(h, Get<u64>(p, i));
    return h;
}
/* Fletcher's sums of its words from `from` to `to` (the last one filled up with zeros), going on from s: those of all words are those of
   its parts one after the other.  In 32-bit code two additions a word; a word changed, or two exchanged, changes them. */
struct Sums { u32 a, b; };
u32 Words(u32 n) { return (n + 3) / 4; }
Sums Add(Sums s, const u8* p, u32 n, u32 from, u32 to) {
    const u32 full = std::min(to, n / 4);
    for (u32 i = from; i < full; ++i) s.a += Get<u32>(p, 4 * std::size_t(i)), s.b += s.a;
    if (to > full && full >= from) {
        u32 w = 0;
        std::memcpy(&w, p + 4 * std::size_t(full), n % 4);
        s.a += w, s.b += s.a;
    }
    return s;
}

struct Asset { u32 id; u64 some; Sums all, at; u32 slice, used; };     /* at: the sums of the slices looked at so far */
std::map<u64, Asset> g_mesh, g_sets;    /* by address and size */
u32 g_next_id = 1;
u32 g_time;                             /* vblanks */
u32 g_cam_sent = ~0u;                   /* the camera sent last */
bool g_normals;                         /* s_aNormalTbl is there */

/* A new xsg-gpu (gpu_client.cpp Relaunch, after a lost graphics card) has been sent nothing: all goes again.  (Where no asset is held) */
void Renewed() {
    static u32 life;
    if (xsggpu::Life() == life) return;
    life = xsggpu::Life();
    g_mesh.clear(), g_sets.clear(), g_cam_sent = ~0u, g_normals = false;
}

void Forget(u32 id) {
    std::memset(xsggpu::EngineBegin(16), 0, 16);
    xsggpu::EngineEnd(EG_FORGET, id, 16);
}

/* The id of what lies there, and whether the renderer has yet to be sent it.  All of it is looked at over 30 looks. */
u32 Know(std::map<u64, Asset>& m, const u8* p, u32 n, bool* fresh) {
    const auto [it, made] = m.try_emplace(u64(Address(p)) << 32 | n);
    Asset& a = it->second;
    *fresh = false;
    if (!made && a.used == g_time) return a.id;     /* (looked at in this vblank already) */
    a.used = g_time;
    const u64 some = Some(p, n);
    *fresh = made || some != a.some;
    if (!*fresh) {                              /* a 30th of it on each look, and after the last the sums of all are compared */
        const u32 words = Words(n), each = (words + 29) / 30, from = std::min(words, a.slice * each);
        a.at = Add(a.at, p, n, from, std::min(words, from + each));
        if (++a.slice == 30) *fresh = a.at.a != a.all.a || a.at.b != a.all.b, a.slice = 0, a.at = {};
    }
    if (*fresh) {
        if (!made) Forget(a.id);
        a = {g_next_id++, some, Add({}, p, n, 0, Words(n)), {}, 0, g_time};
    }
    return a.id;
}

u32 Mesh(const u8* block) {
    const u8* const p = block + Get<int>(block, 0x24);
    const u32 n = Get<u32>(block, 0x28) & ~15u;
    bool fresh;
    const u32 id = Know(g_mesh, p, n, &fresh);
    if (xsg_race_on) xsg_race_drawn(p, n, RACE_MESH);
    if (!fresh) return id;
    const u32 len = u32(sizeof(EgMesh)) + n;
    u8* const o = static_cast<u8*>(xsggpu::EngineBegin(len));
    EgMesh h = {};
    h.bytes = n, h.address = Address(p);
    std::memcpy(h.block, block, EG_BLOCK);
    std::memcpy(o, &h, sizeof h);
    std::memcpy(o + sizeof h, p, n);
    xsggpu::EngineEnd(EG_MESH, id, len);
    return id;
}

std::vector<EgUpload> g_up;             /* what Uploads found, */
std::vector<const u8*> g_from;          /* where its data are, */
u32 g_up_bytes, g_up_end;               /* how much that is, and where the last of it ends in the file */
bool Uploads(const u8* set, int own) {
    std::vector<EgUpload>& up = g_up;
    std::vector<const u8*>& from = g_from;
    up.clear();
    from.clear();
    u32 bytes = 0, end = 0;
    const int n = Get<int>(set, own ? 0 : 8);
    if (n <= 0 || n > 64) return false;
    for (int i = 0; i < n; ++i) {
        EgUpload e = {};
        const u8* data;
        if (own) {                                  /* NmlTextureBlock, NmlTextureImage (nml_packet_add.c) */
            const u8* const im = set + Get<int>(set, 0x30 + 4 * std::size_t(i));
            e.w = Get<u32>(im, 0), e.h = Get<u32>(im, 4), e.psm = Get<u32>(im, 8), e.dbw = Get<u32>(im, 12), e.dbp = Get<u32>(im, 16), e.size = Get<u32>(im, 20);
            data = im + 0x40;
        } else {                                    /* XglTexEntry (xgl_packet.c) */
            const u8* const t = set + Get<int>(set, 12) + 20 * i;
            const u32 wd = Get<u32>(t, 0), w = wd & 0xffff;
            e.dbp = Get<u32>(t, 8) >> 6, e.dbw = wd == w ? (w + 63) >> 6 : wd >> 16, e.w = w, e.h = Get<u16>(t, 4), e.size = Get<u32>(t, 12) * 16;
            data = set + Get<int>(t, 16);
        }
        if (e.size < 32 || e.size > (4u << 20)) return false;
        e.size -= 32, data += 32;                   /* its VIF code and GIF tag */
        e.dbp += 0x3800;                            /* the texture area (sRender.vram base) */
        e.at = bytes;
        bytes += (e.size + 15) & ~15u;
        up.push_back(e);
        from.push_back(data);
        /* (a big model's pictures may be in memory of the port's own, mods_game.c rest_open, far from the set: there they
           never change, and the set's table, which says where, is what is looked at) */
        end = std::max(end, Address(data) < PS2_RAM_SIZE ? u32(data + e.size - set) : u32(Get<int>(set, 12) + 20 * (i + 1)));
    }
    g_up_bytes = bytes, g_up_end = end;
    return true;
}
u32 Set(const u8* set, int own) {
    if (!set || !Uploads(set, own)) return 0;
    const std::vector<EgUpload>& up = g_up;
    const std::vector<const u8*>& from = g_from;
    const u32 bytes = g_up_bytes, end = g_up_end;
    bool fresh;
    const u32 id = Know(g_sets, set, end, &fresh);
    if (xsg_race_on) xsg_race_drawn(set, end, RACE_SET);
    if (!fresh) return id;
    const u32 table = u32(up.size() * sizeof(EgUpload)), len = u32(sizeof(EgSet)) + table + bytes;
    u8* o = static_cast<u8*>(xsggpu::EngineBegin(len));
    const EgSet h = {u32(up.size()), bytes, Address(set), 0};
    std::memcpy(o, &h, sizeof h), o += sizeof h;
    std::memcpy(o, up.data(), table), o += table;
    for (std::size_t i = 0; i < up.size(); ++i) std::memcpy(o + up[i].at, from[i], up[i].size);
    xsggpu::EngineEnd(EG_SET, id, len);
    return id;
}

/* The set of microcode (VU1_PROGRAMS.md, section 1) for the library's s_nProgType */
u32 Family(int type) {
    static const u32 set[] = {0, 2, 0, 3, 5, 4, 1, 6};
    return type >= 1 && type <= 7 ? set[type] : 0;
}
}  // namespace

extern "C" int xsg_eg_on(void) {
    static unsigned gen = ~0u;
    static int on;
    const unsigned g = __atomic_load_n(&xsg_cfg_gen, __ATOMIC_ACQUIRE);
    if (g != gen) {
        gen = g;
        const char* v = xsg_cfg("renderer.engine");
        on = !(v && !std::strcmp(v, "ps2"));   // (xsg-gpu's drawn_by.h)
    }
    return on && xsggpu::Active();
}

/* nmlModelEntry: whether the model in slot keeps all its blocks, also those the camera does not see.  An enemy in a fight does,
   for the new renderer alone: its book picture (eg_book.cpp) is drawn from what the game sends, and a fight's camera often has
   half of a large one out of the picture (Din Gareth's waist and gun arm).  What the camera does not see costs a few parts. */
extern "C" int xsg_eg_whole(int slot) {
    extern int xsg_hud_enemy_actor(int actor);
    return EgAlone() && xsg_hud_enemy_actor(xsg_mouse_model_tag(slot) - 1);
}

/* ... and to put in place of its uploads: the VIF code, or 0 (then they are to be sent) */
namespace { struct Lay { const u8* set; int own; } g_lay[1024]; u32 g_lay_head; }
extern "C" unsigned xsg_eg_lay(const void* set, int own) {
    if (!set || !xsg_eg_on()) return 0;
    const int n = Get<int>(set, own ? 0 : 8);
    if (n <= 0 || n > 64) return 0;
    g_lay[g_lay_head & 1023] = {static_cast<const u8*>(set), own};
    return 0x07000000u | 0xF000u | (g_lay_head++ & 1023);
}
void EgLay(std::uint32_t k, void (*gif)(const void* qwords, std::uint32_t n)) {
    const Lay& l = g_lay[k & 1023];
    Renewed();
    if (EgAlone()) {
        if (const u32 id = Set(l.set, l.own)) {
            std::memset(xsggpu::EngineBegin(16), 0, 16);
            xsggpu::EngineEnd(EG_LAY, id, 16);
        }
        return;
    }
    std::vector<EgUpload>& up = g_up;
    std::vector<const u8*>& from = g_from;
    if (!Uploads(l.set, l.own)) return;
    for (std::size_t i = 0; i < up.size(); ++i) {
        const EgUpload& e = up[i];
        const u64 head[10] = {4 | 1ull << 15 | 1ull << 60, 0xe, u64(e.dbp) << 32 | u64(e.dbw) << 48 | u64(e.psm) << 56, 0x50, 0, 0x51, u64(e.w) | u64(e.h) << 32, 0x52, 0, 0x53};
        gif(head, 5);
        gif(from[i] - 16, e.size / 16 + 1);         /* with its GIF tag */
    }
}
/* nmlPacketAddTexture: the set that is in the texture area from here on (none given: the last one stays) */
extern "C" void xsg_eg_set(const void* set, int own) {
    if (set) g_set = static_cast<const u8*>(set), g_set_own = own;
}
/* nmlPacketAddParts: StudioCamera's viewMatrix, screenScale, screenOffset, position */
extern "C" void xsg_eg_camera(const float* vp, const float* scale, const float* offset, const float* pos) {
    EgCamera c = {};
    std::memcpy(c.vp, vp, 64), std::memcpy(c.scale, scale, 16), std::memcpy(c.offset, offset, 16), std::memcpy(c.pos, pos, 16);
    c.free = u32(xsg_freecam_on());
    if (g_cam_have && !std::memcmp(&c, &g_cam_last, sizeof c)) return;
    g_cam_last = c, g_cam_have = true;
    g_cams[++g_camera & 63] = c;
}
/* The shadow a script has given a model: kind | alpha << 8.  An actor's stand in its record (shadow_kind, shadow_alpha); other models have
   only the projected ones (nmlModelSetTexMap) */
static u32 ShadowOf(const void* model, u32 slot) {
    if (slot >= 1 && slot <= 64) return Get<u16>(actor, std::size_t(slot - 1) * 0xa70 + 0x90);
    const u32 status = Get<u32>(model, 0x250);
    const u32 kind = status & 0x4000 ? 5 : status & 0x40000 ? 7 : status & 0x200000 ? 8 : status & 0x400000 ? 9 : 0;
    return kind ? kind | u32(std::clamp(Get<int>(model, 0x270), 0, 128)) << 8 : 0;
}
/* nmlPacketAddTransData: the VIF code to put before the block's geometry, or 0 */
extern "C" unsigned xsg_eg_part(const void* block, const void* model, int type) {
    if (!model || !xsg_eg_on()) return 0;
    Pending& p = g_q[g_head & (kQueue - 1)];
    p.block = static_cast<const u8*>(block), p.set = g_set, p.own = g_set_own, p.camera = g_camera;
    p.slot = u32(xsg_mouse_model_tag(Get<int>(model, 0x25c))), p.family = Family(type);
    p.status = Get<u32>(model, 0x250), p.level = Get<u32>(model, 0x2b0), p.shadow = ShadowOf(model, p.slot);
    std::memcpy(p.place, static_cast<const u8*>(model) + 0x80, 64);
    return 0x07000000u | 0xE000u | (g_head++ & (kQueue - 1));
}

/* The VIF stream is there.  data: VU1 data memory; entry: the program started last */
bool EgMark(std::uint32_t k, const std::uint8_t* data, std::uint32_t entry, const std::uint8_t** geometry, std::uint32_t* qwords) {
    const Pending& p = g_q[k & (kQueue - 1)];
    *geometry = p.block + Get<int>(p.block, 0x24), *qwords = Get<u32>(p.block, 0x28) / 16;
    Renewed();
    if (!g_normals) {
        g_normals = true;
        std::memcpy(xsggpu::EngineBegin(114 * 16), s_aNormalTbl, 114 * 16);
        xsggpu::EngineEnd(EG_NORMALS, 0, 114 * 16);
    }
    const u32 mesh = Mesh(p.block), set = Set(p.set, p.own);
    if (p.camera != g_cam_sent) {
        g_cam_sent = p.camera;
        std::memcpy(xsggpu::EngineBegin(sizeof(EgCamera)), &g_cams[p.camera & 63], sizeof(EgCamera));
        xsggpu::EngineEnd(EG_CAMERA, p.camera & 63, sizeof(EgCamera));
    }
    u32 joints = 0;
    while (joints < 48 && Get<u16>(p.block, 0x30 + 2 * joints)) ++joints;
    const u32 len = u32(sizeof(EgPart)) + joints * 64;
    static EgPart e;
    e.slot = p.slot, e.spare = u32(Get<u16>(GameLoopState, 0x50)) + 1, e.kind = u32(p.slot ? EG_KIND_ACTOR : EG_KIND_MODEL) | u32(xsg_patch_beside(p.block) ? EG_KIND_BESIDE : 0) | u32(xsg_sky_mark(p.block)) << 8 | p.shadow << 16, e.block = Get<u32>(p.block, 0x2c);
    e.mesh = mesh, e.set = set, e.camera = p.camera & 63, e.joints = joints;
    e.family = p.family, e.entry = entry, e.status = p.status, e.level = p.level;
    std::memcpy(e.place, p.place, 64);
    std::memcpy(e.q, data + EG_CONST_QW0 * 16, sizeof e.q);
    u8* const o = static_cast<u8*>(xsggpu::EngineBegin(len));
    std::memcpy(o, &e, sizeof e);
    std::memcpy(o + sizeof e, data + 732 * 16, joints * 64);
    xsggpu::EngineEnd(EG_PART, 0, len);
    eg::Program program;
    return eg::Find(p.family, entry, &program);
}

namespace {
bool g_alone;
struct Unrun { u32 from, last, count, now; };
std::map<u32, Unrun> g_unrun;           /* by program */
/* A line when a program starts being lost, one with its count when it stops (as eg_drops.cpp does on the renderer's side) */
void LogUnrun() {
    for (auto it = g_unrun.begin(); it != g_unrun.end();) {
        Unrun& u = it->second;
        if (u.now) {
            if (!u.count) u.from = g_time, xsg_logf("[engine] left out from vblank %u: program %#x without a part\n", g_time, it->first);
            u.count += u.now, u.now = 0, u.last = g_time;
        } else if (g_time - u.last > 60) {
            xsg_logf("[engine] left out vblank %u to %u: program %#x without a part, %u times\n", u.from, u.last, it->first, u.count);
            it = g_unrun.erase(it);
            continue;
        }
        ++it;
    }
}
}  // namespace
bool EgAlone() { return g_alone; }
void EgUnrun(std::uint32_t entry) {
    static const bool on = xsg_cfg_on("debug.engine_drops");
    if (on) ++g_unrun[entry].now;
}
void EgVsync(bool can) {
    static unsigned gen = ~0u;
    static bool allowed;
    if (const unsigned g = __atomic_load_n(&xsg_cfg_gen, __ATOMIC_ACQUIRE); g != gen) {
        gen = g;
        const char* v = xsg_cfg("debug.engine_alone");
        allowed = !v || std::strcmp(v, "0");
    }
    /* What has not been drawn for ten seconds belongs to another scene */
    if (!g_unrun.empty()) LogUnrun();
    if (++g_time % 60 == 0)
        for (auto* m : {&g_mesh, &g_sets})
            for (auto it = m->begin(); it != m->end();) {
                if (g_time - it->second.used < 600) { ++it; continue; }
                Forget(it->second.id);
                it = m->erase(it);
            }
    const bool on = can && allowed && xsg_eg_on();
    if (on == g_alone) return;
    g_alone = on;
    std::memset(xsggpu::EngineBegin(16), 0, 16);
    xsggpu::EngineEnd(EG_ALONE, on, 16);
}
