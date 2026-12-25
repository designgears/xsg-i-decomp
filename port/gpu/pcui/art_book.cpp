/* The native PC UI's pictures: the enemy book's model sheets (eg_book.cpp writes them), read off the cache folder by a worker.
 * A sheet is large (book::kSides pictures of about book::kArea pixels), so only the enemy looked at is held. */
#include "art.h"

#include "../engine/eg_book.h"
#include "../menu/menu_render.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <thread>
#include <vector>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#pragma GCC diagnostic pop

namespace pcui {
namespace {

struct Read { int id = -1; int w = 0, h = 0; std::vector<uint32_t> px; };

std::mutex g_mu;                // g_want, g_worker, g_read
int g_want = -1;                // the worker's next
bool g_worker = false;
Read g_read;                    // what it has finished: the last only
bool g_fresh = false;

int g_id = -1;                  // the one asked for, on the UI's side
Picture g_pic;
bool g_missing = false;

Read Load(int id) {
    Read r;
    r.id = id;
    std::ifstream f(std::filesystem::u8path(eg::book::Path(uint32_t(id))), std::ios::binary);
    const std::vector<unsigned char> file((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    int n = 0;
    if (stbi_uc* const px = file.empty() ? nullptr : stbi_load_from_memory(file.data(), int(file.size()), &r.w, &r.h, &n, 4)) {
        if (r.w >= eg::book::kRow * 8 && r.w % eg::book::kRow == 0 && r.h >= eg::book::kRows * 8 && r.h % eg::book::kRows == 0) {      // one of another shape is not ours
            r.px.resize(size_t(r.w) * size_t(r.h));
            std::memcpy(r.px.data(), px, r.px.size() * 4);
        }
        stbi_image_free(px);
    }
    return r;
}

void Work() {
    for (;;) {
        int id;
        {
            std::lock_guard<std::mutex> l(g_mu);
            if (g_want < 0) { g_worker = false; return; }
            id = g_want, g_want = -1;
        }
        Read r = Load(id);
        std::lock_guard<std::mutex> l(g_mu);
        g_read = std::move(r), g_fresh = true;
    }
}

void Drop() {
    if (g_pic.tex) xsgmenu::RenderTextureFree(g_pic.tex);
    g_pic = {};
    g_missing = false;
}

}  // namespace

Picture BookModel(int id, bool* missing) {
    if (id != g_id) {
        Drop();
        g_id = id;
        std::lock_guard<std::mutex> l(g_mu);
        g_want = id;
        if (!g_worker) g_worker = true, std::thread(Work).detach();
    }
    *missing = g_missing;
    return g_pic;
}

void BookPump() {
    Read r;
    {
        std::lock_guard<std::mutex> l(g_mu);
        if (!g_fresh) return;
        r = std::move(g_read), g_fresh = false;
    }
    if (r.id != g_id) return;           // looked past already
    if (r.px.empty()) { g_missing = true; return; }
    g_pic = {xsgmenu::RenderTexture(0, r.px.data(), uint32_t(r.w), uint32_t(r.h)), float(r.w), float(r.h)};
}

void BookClosed() {
    Drop();
    g_id = -1;                          // one taken in the next fight is read when the menu opens again
    std::lock_guard<std::mutex> l(g_mu);
    g_want = -1;
}

}  // namespace pcui
