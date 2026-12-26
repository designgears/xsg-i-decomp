/*
 * settings.ini, damaged, through both its readers: the renderer's (gpu/menu/cfg.cpp, also the control profiles' [keyboard],
 * [gamepad_actions], [modes] and [control_profiles] sections, reached through Raw()) and the game's (runtime/settings.c, in
 * fuzz_settings_game.c).  A player edits the file by hand, and an older or newer version wrote it.
 *
 *   fuzz_settings SEED SECONDS DIR   (DIR: a run folder; settings.ini and its .old are written there)
 */
#include "../../gpu/menu/cfg.cpp"

#include <ctime>
#include <string>

#include "hurt.h"

extern "C" int fz_game_settings(const char *path);

namespace {

// A file as the menu writes it, with every setting of the table, the bindings and two control profiles
std::string Good()
{
    std::map<std::string, std::string> secs;
    for (int i = 0; const xsgcfg::Meta *m = xsgcfg::At(i); i++) {
        const char *d = std::strchr(m->key, '.');
        std::string v = m->def ? m->def : "";
        if (m->values && rand() % 3 == 0) {   // another of its values, or its range's ends
            const char *bar = std::strchr(m->values, '|'), *dots = std::strstr(m->values, "..");
            v = bar ? std::string(bar + 1, std::strcspn(bar + 1, "|")) : dots ? std::string(dots + 2) : v;
        }
        secs[std::string(m->key, d - m->key)] += std::string(d + 1) + " = " + v + (rand() % 4 ? "" : "  # a note") + "\n";
    }
    secs["keyboard"] += "w = up\ns = down\nshift+e = menu\nf5 = quick_save\n";
    secs["gamepad_actions"] += "a = confirm\nb = cancel\nleft_trigger = run\n";
    secs["modes"] += "field = default\nbattle = profile:fight\n";
    secs["control_profiles"] += "fight = keyboard:j=confirm,k=cancel;gamepad:x=confirm\nmenus = keyboard:enter=confirm\n";
    std::string s = "# written by the in-game menu\n";
    for (auto &[k, v] : secs) s += "\n[" + k + "]\n" + v;
    s += "\n[video]\nwidth = 1920\n[renderer]\nnative = 0\n";   // what older versions wrote: moved on reading
    return s;
}

// Line damage a hand edit makes (bytes damage comes after): a line copied or cut, a very long one, a bracket missing
void Lines(std::string &s)
{
    for (int k = rand() % 4; k--;) {
        size_t a = s.empty() ? 0 : fz_r32() % s.size(), e = s.find('\n', a);
        a = s.rfind('\n', a) == std::string::npos ? 0 : s.rfind('\n', a) + 1;
        if (e == std::string::npos) e = s.size();
        switch (rand() % 6) {
        case 0: s.insert(a, s.substr(a, e - a + 1)); break;
        case 1: s.erase(a, e - a); break;
        case 2: s.insert(a, std::string(1000 + fz_r32() % 5000, "a=[#] \t\r"[rand() % 8])); break;
        case 3: s.insert(a, "["); break;
        case 4: s.insert(a, std::string("\0x = 1\n", 7)); break;
        default: s.insert(a, "  " + std::string(200, 'k') + "." + std::string(200, 'n') + " = " + std::to_string(fz_r32()) + "\n"); break;
        }
    }
}

void Forget()   // what Load() left from the file before
{
    using namespace xsgcfg;
    g_ini.clear(), g_order.clear(), g_cstr.clear(), g_held.clear();
}

}  // namespace

int main(int argc, char **argv)
{
    if (argc != 4) return std::fprintf(stderr, "usage: fuzz_settings SEED SECONDS DIR\n"), 2;
    const unsigned seed = unsigned(std::strtoul(argv[1], nullptr, 10));
    const int secs = std::atoi(argv[2]);
    const std::string path = std::string(argv[3]) + "/settings.ini";
    setenv("XSG_CONFIG", path.c_str(), 1);
    stderr = std::fopen("/dev/null", "w");   // cfg.cpp's log lines, one for each odd value; the sanitizers still write to fd 2
    srand(seed);
    long files = 0, read = 0;
    for (const time_t end = std::time(nullptr) + secs; std::time(nullptr) < end; files++) {
        std::string s = Good();
        Lines(s);
        s.resize(s.size() + 64);
        const size_t n = fz_hurt(reinterpret_cast<unsigned char *>(&s[0]), s.size() - 64, s.size(), s.size());
        s.resize(rand() % 2 ? n : s.size() - 64);
        if (FILE *f = std::fopen(path.c_str(), "wb")) {
            std::fwrite(s.data(), 1, s.size(), f);
            std::fclose(f);
        }
        Forget();
        xsgcfg::Load();
        long sum = 0;
        for (int i = 0; const xsgcfg::Meta *m = xsgcfg::At(i); i++) {
            sum += long(xsgcfg::Get(m->key).size()) + xsgcfg::GetInt(m->key) + xsgcfg::GetBool(m->key);
            if (const char *c = xsgcfg::CStr(m->key)) sum += c[0];
        }
        for (const char *raw : {"keyboard", "gamepad", "gamepad_actions", "modes", "control_profiles"})
            for (auto &[k, v] : xsgcfg::Raw(raw)) sum += long(k.size() + v.size());
        if (rand() % 8 == 0) xsgcfg::SaveNow();   // written back as it was read, then read again by the game below
        read += fz_game_settings(path.c_str()) + (sum == -1);
    }
    std::printf("settings: seed %u, %ld damaged settings.ini read by both programs (%ld settings taken by the game): no fault\n", seed, files,
                read);
    return 0;
}
