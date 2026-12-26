/* The inspector, game side: inspect_shared.h.  The hooks note what the game opens and which flags it sets while [display] inspector
 * is on (a compare of the settings' change count otherwise); once a vblank, while xsg-gpu shows it, the room is read and published.
 * Nothing here writes to the game's memory. */
#include "inspect_shared.h"
#include "field_use.h"
#include "xsg_settings.h"
extern "C" {
#include "xsg_rt.h"
}

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <mutex>

extern "C" {
extern void* xsg_gpu_shm_base(void);       // gpu_client.cpp
extern void xsg_hud_put(HudHead* dst, const HudHead* src, unsigned size);   // hud.c
extern void* xglStudioGetCamera2(int camera_id);
extern char actor[];                        // ActRecord actor[64] (src/main/act_1.h)
extern unsigned char GameLoopState[];
extern char xsg_room_scene[16];             // rooms.c
extern const char* xsg_room_map;
extern void* jthreadTop;                    // the script threads (src/main/jni.c), first of a list
extern void RES_GetMdlFileName(char* name, int chara_id);   // res_get_path.c: a model's path by its actor's id, no extension
extern int xsg_sound_seq(int id, int* volume, int* rounds); // iop_sound.c: the sequence plays
extern int xsg_mods_find(const char* rel, char* out, size_t size);
void* xsg_vm_thread;                        // jni.c JNI_callMethod: the script thread the VM runs now, else null
}

namespace {

// ActRecord (act_1.h, act_2.h, chr.h Actor; minimap.c, photo.c)
constexpr size_t kActors = 64, kAct = 0xa70, kActPos = 0x10, kActFacing = 0x54, kActLive = 0x86, kActJava = 0x4c0,
                 kActMotion = 0x704, kActParent = 0x8fc, kActTalk = 0x9f4,
                 kActSight = 0xd0;   // EnemyParams.sight_angle, then sight_distance (enemy_1.h: the params at +0xc0)
// a field camera (mouse.cpp Project): its view matrix, the picture's offset and scale
constexpr size_t kCamView = 0x470, kCamOffset = 0x70, kCamScale = 0x80;
// a script thread (chr.h JThread), its frames (init_vm.c VMFrame), a method (init_class_db.h SceneMethod), a name (string_utf_get_hash.h
// ConstString), an object's class (shared.h SceneObjectHeader, SceneObjectClassRef, SceneClass, SceneClassName)
constexpr size_t kThNext = 0x08, kThKind = 0x0c, kThWait = 0x0d, kThObject = 0x10, kThMethod = 0x18, kThFlags = 0x24, kThFrames = 0x2c,
                 kThDepth = 0x3e, kThLimit = 0x40, kFrame = 0x18, kFrPc = 0x00, kFrCallee = 0x04;
constexpr uint32_t kThDone = 8, kThWaits = 5;
constexpr size_t kMeName = 0x00, kMeClass = 0x0c, kMeAccess = 0x10, kMeCode = 0x14, kMethod = 0x20, kClName = 0x04, kClMethods = 0x20, kClCount = 0x2c,
                 kStrLen = 0x06, kStrBytes = 0x08, kScName = 0x04, kScBinary = 0x08;
constexpr uint32_t kActHidden = 8;
constexpr size_t kGlsPlayer = 0x04;

template <class T> T Get(const void* p, size_t off) {
    T v;
    std::memcpy(&v, static_cast<const char*>(p) + off, sizeof v);
    return v;
}
/* A pointer read out of a script's records.  What was noted of a method or an object can be gone by the time it is shown (its room was
   left, its class unloaded), and other data be there: so each step has to lead into the game's memory, all of which can be read. */
const char* Ptr(const void* p, size_t off) {
    const char* v = p ? Get<const char*>(p, off) : nullptr;
    const uintptr_t a = uintptr_t(v);
    return a >= xsg_ram_low && a < PS2_RAM_SIZE - 0x200 ? v : nullptr;
}
const char* Actor(size_t i) { return actor + i * kAct; }
int SlotOf(const void* a) {
    const std::ptrdiff_t off = static_cast<const char*>(a) - actor;
    return a && off >= 0 && off < std::ptrdiff_t(kActors * kAct) && off % std::ptrdiff_t(kAct) == 0 ? int(off / std::ptrdiff_t(kAct)) : -1;
}
void Copy(char* to, size_t n, const char* s) { std::snprintf(to, n, "%s", s ? s : ""); }
bool Starts(const char* s, const char* with) {
    for (; *with; ++s, ++with)
        if (std::tolower(static_cast<unsigned char>(*s)) != *with) return false;
    return true;
}
/* A name the class files hold: its bytes are not ended by a 0, and its length may be one short (init_class_db.c loadConstString),
   so it goes on while the letters are a name's */
void Ident(char* to, size_t n, const char* s, int len) {
    size_t k = 0;
    if (s)
        for (int i = 0; i <= len && k + 1 < n; ++i) {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (!(std::isalnum(c) || c == '_' || c == '$' || c == '/' || c == '<' || c == '>')) break;
            to[k++] = c == '/' ? '.' : char(c);
        }
    to[k] = 0;
}
void ConstName(char* to, size_t n, const char* str) {
    if (!str) { to[0] = 0; return; }
    Ident(to, n, Ptr(str, kStrBytes), Get<uint16_t>(str, kStrLen));
}
/* A method's name; most lose theirs once loaded (the name's record is freed with the class file), and are then "#N", N its place in
   its class (init_class_db.h ClassDescriptor.methods), as in the class file */
void MethodName(char* to, size_t n, const char* m) {
    to[0] = 0;
    if (!m) return;
    ConstName(to, n, Ptr(m, kMeName));
    const char* c = Ptr(m, kMeClass);
    const char* all = Ptr(c, kClMethods);
    if (to[0] || !all || m < all) return;
    const size_t i = size_t(m - all) / kMethod;
    if (i < Get<uint16_t>(c, kClCount) && size_t(m - all) % kMethod == 0) std::snprintf(to, n, "#%u", unsigned(i));
}
/* the class of a script object, "Shion" of "cf2130/Shion" */
void ClassOf(char* to, size_t n, const char* obj) {
    to[0] = 0;
    const char* bin = Ptr(Ptr(Ptr(Ptr(obj, 0), 0), kScName), kScBinary);
    char all[INS_NAME * 2];
    Ident(all, sizeof all, bin, int(sizeof all));
    const char* last = std::strrchr(all, '.');
    Copy(to, n, last ? last + 1 : all);
}

InspectShared* Shared() {
    char* base = static_cast<char*>(xsg_gpu_shm_base());
    return base ? reinterpret_cast<InspectShared*>(base + XSG_GPU_INSPECT_OFF) : nullptr;
}

/* [display] inspector, read again when the settings change */
bool On() {
    static unsigned seen = ~0u;
    static bool on;
    if (seen != xsg_cfg_gen) seen = xsg_cfg_gen, on = xsg_cfg_on("display.inspector");
    return on;
}

/* ------------------------------------------------------------- what was opened, and where it went */
std::mutex g_lock;                          // the disc's reads may come from the reading thread
InsFlag g_flags[INS_FLAGS];
int g_nflags;
InsFile g_files[INS_FILES];
int g_nfiles;
char g_mod_for[INS_PATH], g_mod_file[INS_PATH];   // xsg_mod_open's answer: that file is a mod's (or has a mod's texts)
int g_mod_kind;

/* A file in memory: the newest that covers an address names it (a model, a script, a sequence that was read into it) */
struct Loaded { uintptr_t lo, hi; int mod; char path[INS_PATH]; };
constexpr int kLoaded = 512;
Loaded g_loaded[kLoaded];
int g_loaded_at;

/* The sounds the game has handed the driver: per channel its sequence, per bank its effects (xgl_sound.c) */
struct Sent { int handle = -1; char path[INS_PATH]; int mod; };
Sent g_seq[8], g_banks[32];
/* The streams that are open (xgl_cd.c xglCdStreamOpen): a voice, music in a scene, a film */
struct Stream { const void* at; char path[INS_PATH]; int mod; };
Stream g_streams[4];
/* The method each script thread, and each script object, was last called with from outside (jni.c JNI_callMethod): a thread's own
   (JThread.method) is set for few, an idle thread keeps no frame, and the room's scripts run on one thread for many objects */
struct Call { const void* who; const char* method; };
Call g_calls[256];

void Called(const void* who, const char* method) {
    Call* to = nullptr;
    for (Call& c : g_calls)
        if (c.who == who || (!to && !c.who)) to = &c;
    if (!to) to = &g_calls[reinterpret_cast<uintptr_t>(who) / 8 % 256];   // more than ever seen: one forgets
    to->who = who, to->method = method;
}
/* (g_lock) */
const char* TopOf(const char* t) {
    for (const void* who : {static_cast<const void*>(t), static_cast<const void*>(Ptr(t, kThObject))})
        for (const Call& c : g_calls)
            if (who && c.who == who) return c.method;
    return Ptr(t, kThMethod);
}
/* The script method a thread is in: the innermost frame's, which the frame before it called; the outer one's for the first
   (init_vm.c virtualMachine: frame_depth is the running frame, a call to native code takes one too) (g_lock) */
const char* MethodOf(const char* t, int depth) {
    const char* frames = Ptr(t, kThFrames);
    const int limit = Get<short>(t, kThLimit);
    if (depth <= 1 || !frames || (limit > 0 && depth > limit)) return TopOf(t);
    return Ptr(frames + size_t(depth - 2) * kFrame, kFrCallee);
}

/* The game's name of a file as a mod's files/ has it: no "\data\", no ";1", '/' between parts */
void Name(char* out, size_t n, const char* path) {
    if (Starts(path, "\\data\\")) path += 6;
    else if (Starts(path, "data\\")) path += 5;
    else if (path[0] == '\\') path += 1;
    size_t k = 0;
    for (; *path && k + 1 < n; ++path) {
        if (path[0] == ';' && path[1] == '1' && !path[2]) break;
        out[k++] = *path == '\\' ? '/' : char(std::tolower(static_cast<unsigned char>(*path)));
    }
    out[k] = 0;
}

/* "<mod>: files/<rel>" out of a mod's whole path (mods.c: <dir>/<id>/files/<rel>) */
void ModName(char* out, size_t n, const char* file) {
    const char* f = std::strstr(file, "/files/");
    if (!f) { Copy(out, n, file); return; }
    const char* id = f;
    while (id > file && id[-1] != '/') --id;
    std::snprintf(out, n, "%.*s: %s", int(f - id), id, f + 1);
}

/* (g_lock) */
const Loaded* Find(uintptr_t at) {
    if (!at) return nullptr;
    for (int k = 0; k < kLoaded; ++k) {
        const Loaded& l = g_loaded[(g_loaded_at - 1 - k + kLoaded) % kLoaded];
        if (at >= l.lo && at < l.hi) return &l;
    }
    return nullptr;
}

/* A file is opened: into the list, newest first; 1 when it is a mod's (g_lock) */
int Opened(const char* name, int kind) {
    InsFile f = {};
    f.frame = xsg_frame;
    f.kind = kind;
    Copy(f.path, sizeof f.path, name);
    if (g_mod_kind && !std::strcmp(g_mod_for, name)) f.kind |= g_mod_kind, Copy(f.from, sizeof f.from, g_mod_file);
    g_mod_kind = 0;
    std::memmove(g_files + 1, g_files, sizeof g_files - sizeof g_files[0]);
    g_files[0] = f;
    if (g_nfiles < INS_FILES) ++g_nfiles;
    return (f.kind & INS_FILE_MOD) != 0;
}

}  // namespace

extern "C" {

/* mods_game.c xsg_mod_open: `path` is read from a mod's `file`, or (file null) the disc's with a mod's texts or tables in it */
void xsg_inspect_mod(const char* path, const char* file) {
    if (!On() || !path) return;
    std::lock_guard<std::mutex> l(g_lock);
    Name(g_mod_for, sizeof g_mod_for, path);
    g_mod_kind = file ? INS_FILE_MOD : INS_FILE_TEXT;
    if (file) ModName(g_mod_file, sizeof g_mod_file, file);
    else g_mod_file[0] = 0;
}

/* xgl_cd.c xglCdReadFilePart: a file is read whole into memory at `at`, `size` bytes as unpacked */
void xsg_inspect_read(const char* path, const void* at, int size) {
    if (!On() || !path) return;
    std::lock_guard<std::mutex> l(g_lock);
    char name[INS_PATH];
    Name(name, sizeof name, path);
    const int mod = Opened(name, INS_FILE_READ);
    g_files[0].size = uint32_t(size > 0 ? size : 0);
    if (size <= 0) return;
    Loaded& d = g_loaded[g_loaded_at];
    g_loaded_at = (g_loaded_at + 1) % kLoaded;
    d.lo = uintptr_t(at), d.hi = d.lo + uint32_t(size), d.mod = mod;
    Copy(d.path, sizeof d.path, name);
}

/* xgl_cd.c xglCdStreamOpen, xglCdStreamClose (path null) */
void xsg_inspect_stream(const void* stream, const char* path) {
    if (!On()) return;
    std::lock_guard<std::mutex> l(g_lock);
    for (Stream& s : g_streams)
        if (s.at == stream) s.at = nullptr;
    if (!path) return;
    char name[INS_PATH];
    Name(name, sizeof name, path);
    const int mod = Opened(name, INS_FILE_STREAM);
    for (Stream& s : g_streams)
        if (!s.at) { s.at = stream, s.mod = mod; Copy(s.path, sizeof s.path, name); break; }
}

/* xgl_sound.c: data handed to the sound driver, a sequence on channel `bank` (music 0) or effects in a bank (music -1); handle: the
   driver's for it, 0xffff none */
void xsg_inspect_sound(int music, int bank, const void* data, int handle) {
    if (!On()) return;
    std::lock_guard<std::mutex> l(g_lock);
    Sent* s = music ? (bank >= 0 && bank < 8 ? &g_seq[bank] : nullptr) : (bank >= 0 && bank < 32 ? &g_banks[bank] : nullptr);
    if (!s) return;
    // much of it comes out of an archive read earlier (res_get_path.c next_arc_size): what was read there last is then another
    // file, so a name is kept only when it is a sequence's or effects' file
    const Loaded* f = Find(uintptr_t(data));
    const size_t len = f ? std::strlen(f->path) : 0;
    if (f && (len < 4 || std::strcmp(f->path + len - 4, music ? ".smd" : ".sed"))) f = nullptr;
    s->handle = data && handle >= 0 && handle != 0xffff ? handle : -1;
    Copy(s->path, sizeof s->path, f ? f->path : "");
    s->mod = f && f->mod;
}

/* jni.c JNI_callMethod: a script thread is called from outside its scripts, with `method` and its arguments (the object first,
   unless the method is static: init_vm.c VM_ACC_STATIC) */
void xsg_inspect_call(void* thread, void* method, void* arguments) {
    if (!On() || !method) return;
    std::lock_guard<std::mutex> l(g_lock);
    const char* m = static_cast<const char*>(method);
    Called(thread, m);
    if (arguments && !(Get<uint16_t>(m, kMeAccess) & 8))
        if (const char* obj = Get<const char*>(arguments, 0)) Called(obj, m);
}

/* xgl_flags.c xglFlagsSet: a flag that changes */
void xsg_inspect_flag(int bit, int count, int was, int now) {
    if (!On() || was == now) return;
    char by[INS_NAME] = "";
    std::lock_guard<std::mutex> l(g_lock);
    if (const char* t = static_cast<const char*>(xsg_vm_thread)) {
        // the flag is set by native code the script called: that call is the running frame
        const char* m = MethodOf(t, Get<uint16_t>(t, kThDepth));
        char cls[INS_NAME], me[INS_NAME];
        ClassOf(cls, sizeof cls, Ptr(t, kThObject));
        MethodName(me, sizeof me, m);
        std::snprintf(by, sizeof by, "%s%s%s", cls, *cls && *me ? "." : "", me);
    }
    std::memmove(g_flags + 1, g_flags, sizeof g_flags - sizeof g_flags[0]);
    InsFlag& f = g_flags[0];
    f = {};
    f.bit = bit, f.count = count, f.was = was, f.now = now, f.frame = xsg_frame;
    Copy(f.by, sizeof f.by, by);
    if (g_nflags < INS_FLAGS) ++g_nflags;
}

}  // extern "C"

/* ------------------------------------------------------------- once a vblank */
namespace {

InsNow g_now;

/* A model's files from a mod: any of the three a model is (dev/notes/files.txt) */
bool ModModel(const char* name) {
    char rel[INS_PATH + 16], out[8];
    for (const char* ext : {".lex", ".xtx", ".jnt"}) {
        std::snprintf(rel, sizeof rel, "files/%s%s", name, ext);
        if (xsg_mods_find(rel, out, sizeof out)) return true;
    }
    return false;
}

void Actors(InsNow& n, const char* leader, const uint8_t* cam) {
    n.actors = 0;
    for (size_t i = 0; i < kActors; ++i) {
        const char* a = Actor(i);
        const short id = Get<short>(a, kActLive);
        if (id <= 0) continue;
        InsActor& o = n.actor[n.actors++];
        o = {};
        o.slot = int(i);
        o.parent = SlotOf(Get<const char*>(a, kActParent));
        o.flags = INS_ACT_PERSON * (o.parent < 0) | INS_ACT_LEADER * (a == leader) | INS_ACT_HIDDEN * ((Get<uint32_t>(a, 0) & kActHidden) != 0) |
                  INS_ACT_HELD * (o.parent >= 0);
        o.motion = Get<uint16_t>(a, kActMotion);
        o.x = Get<float>(a, kActPos), o.y = Get<float>(a, kActPos + 4), o.z = Get<float>(a, kActPos + 8);
        o.facing = Get<float>(a, kActFacing);
        float sx, sy;
        // its middle: half a person's height over its feet (field_use.cpp: a person is 1.7 high)
        if (cam && FieldProject(cam, o.x, o.y + 0.9f, o.z, &sx, &sy))
            o.flags |= INS_ACT_SEEN, o.sx = int32_t(std::lround(sx * 16)), o.sy = int32_t(std::lround(sy * 16));
        // a field enemy (enemy_1.c: its number, as the game tells them) sees in a fan from its facing, turned round when the angle is
        // below 0; a sight of 0 sees nothing
        if (uint16_t(uint16_t(id) - 0x4000) < 0xf23) {
            const float wide = Get<float>(a, kActSight), far = Get<float>(a, kActSight + 4);
            if (far > 0 && far < 1000 && std::isfinite(wide))
                o.sight = far, o.sight_width = std::fabs(wide), o.sight_dir = o.facing + (wide < 0 ? 3.1415927f : 0);
        }
        ClassOf(o.name, sizeof o.name, Ptr(a, kActJava));
        if (!o.name[0])
            if (const char* talk = Get<const char*>(a, kActTalk)) Copy(o.name, sizeof o.name, talk);
        char path[256] = "";
        RES_GetMdlFileName(path, id);    // (the developers' actor viewer names every slot by it, script.c SCRIPT_debugMenu)
        Name(o.model, sizeof o.model, path);
        if (o.model[0] && ModModel(o.model)) o.flags |= INS_ACT_MOD;
    }
}

int ActorOf(const char* obj) {
    for (size_t i = 0; obj && i < kActors; ++i)
        if (Get<short>(Actor(i), kActLive) > 0 && Get<const char*>(Actor(i), kActJava) == obj) return int(i);
    return -1;
}

/* Every script thread that has not ended, where it stands (g_lock: the files) */
void Threads(InsNow& n) {
    n.threads = 0;
    int guard = 0;
    for (const char* t = static_cast<const char*>(jthreadTop); t && n.threads < INS_THREADS && guard < 1024; t = Ptr(t, kThNext), ++guard) {
        const uint32_t flags = Get<uint32_t>(t, kThFlags);
        if (flags & kThDone) continue;
        InsThread& o = n.thread[n.threads];
        o = {};
        o.kind = Get<uint8_t>(t, kThKind);
        o.waiting = (flags & kThWaits) ? Get<uint8_t>(t, kThWait) | 0x100 : 0;
        const char* obj = Ptr(t, kThObject);
        o.actor = ActorOf(obj);
        ClassOf(o.cls, sizeof o.cls, obj);
        // a thread that waits stands in a call to native code (its running frame); the frame under it is its script's, whose pc
        // is one past the call.  Depth 0: it is idle until it is called again
        const int depth = Get<uint16_t>(t, kThDepth), limit = Get<short>(t, kThLimit);
        const char* frames = Ptr(t, kThFrames);
        o.depth = depth, o.pc = -1;
        const char* m = MethodOf(t, depth);
        if (depth >= 1 && frames && (limit <= 0 || depth <= limit)) o.pc = int(Get<uint16_t>(frames + size_t(depth - 1) * kFrame, kFrPc)) - 1;
        if (m) {
            MethodName(o.method, sizeof o.method, m);
            if (!o.cls[0])
                if (const char* c = Ptr(m, kMeClass)) {
                    char all[INS_NAME * 2];
                    ConstName(all, sizeof all, Ptr(c, kClName));
                    const char* last = std::strrchr(all, '.');
                    Copy(o.cls, sizeof o.cls, last ? last + 1 : all);
                }
            if (const Loaded* l = Find(uintptr_t(Get<const char*>(m, kMeCode)))) Copy(o.file, sizeof o.file, l->path);
        }
        if (o.cls[0] || o.method[0]) ++n.threads;
    }
}

/* What the driver has, and whether its sequences play (g_lock) */
void Sounds(InsNow& n) {
    n.sounds = 0;
    auto add = [&](int kind, int ch, const Sent& s) {
        if (s.handle < 0 || n.sounds >= INS_SOUNDS) return;
        InsSound& o = n.sound[n.sounds++];
        o = {};
        o.kind = kind, o.channel = ch, o.id = s.handle, o.mod = s.mod;
        Copy(o.file, sizeof o.file, s.path);
    };
    for (int c = 0; c < 8; ++c) {
        int volume, rounds;
        if (g_seq[c].handle >= 0 && xsg_sound_seq(g_seq[c].handle, &volume, &rounds)) add(INS_SND_MUSIC, c, g_seq[c]);
    }
    for (int b = 0; b < 32; ++b) add(INS_SND_EFFECTS, b, g_banks[b]);
    for (const Stream& s : g_streams)
        if (s.at && n.sounds < INS_SOUNDS) {
            InsSound& o = n.sound[n.sounds++];
            o = {};
            o.kind = INS_SND_STREAM, o.channel = -1, o.id = -1, o.mod = s.mod;
            Copy(o.file, sizeof o.file, s.path);
        }
}

void Publish(InspectShared* sh) {
    InsNow& n = g_now;
    Copy(n.scene, sizeof n.scene, xsg_room_scene);
    Copy(n.map, sizeof n.map, xsg_room_map);
    const char* leader = Get<const char*>(GameLoopState, kGlsPlayer);
    n.field = SlotOf(leader) >= 0;
    if (n.field)
        n.x = Get<float>(leader, kActPos), n.y = Get<float>(leader, kActPos + 4), n.z = Get<float>(leader, kActPos + 8),
        n.facing = Get<float>(leader, kActFacing);
    const uint8_t* cam = static_cast<const uint8_t*>(xglStudioGetCamera2(0));
    Actors(n, n.field ? leader : nullptr, cam);
    n.cam = n.field && cam;
    if (n.cam) {
        std::memcpy(n.view, cam + kCamView, sizeof n.view);
        std::memcpy(n.offset, cam + kCamOffset, sizeof n.offset);
        std::memcpy(n.scale, cam + kCamScale, sizeof n.scale);
    }
    {
        std::lock_guard<std::mutex> l(g_lock);
        Threads(n);
        Sounds(n);
        n.flags = g_nflags, n.files = g_nfiles;
        std::memcpy(n.flag, g_flags, sizeof n.flag);
        std::memcpy(n.file, g_files, sizeof n.file);
    }
    xsg_hud_put(&sh->now.h, &n.h, sizeof n);
}

}  // namespace

extern "C" void xsg_inspect_vblank(void) {
    if (!On()) return;
    InspectShared* sh = Shared();
    if (!sh) return;
    static uint32_t gen;
    if (const uint32_t g = __atomic_load_n(&sh->gen, __ATOMIC_ACQUIRE); g != gen) {
        gen = g;
        std::lock_guard<std::mutex> l(g_lock);
        g_nflags = g_nfiles = 0;
    }
    if (__atomic_load_n(&sh->want, __ATOMIC_ACQUIRE) || __atomic_load_n(&sh->lines, __ATOMIC_ACQUIRE)) Publish(sh);
}
