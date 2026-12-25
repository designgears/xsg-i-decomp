/* The lists of the steps that went, for the pictures that come.  A step's frame (eg_frame.h) holds a megabyte or two of parts, joints
 * and vertices; made anew for every picture, they grew from nothing each time, through blocks the heap maps and gives back whole
 * (eg_heap.cpp): some 60 000 page faults a second.  Kept, they keep their size. */
#include <mutex>
#include <utility>
#include <vector>

#include "eg_time.h"

namespace eg {
namespace {

std::mutex g_lock;                  /* a step may go on any thread that held it */
std::vector<Frame> g_spare;
constexpr size_t kSpare = 4;        /* a step or two goes for each that comes */

}  // namespace

Frame TakeFrame() {
    std::lock_guard<std::mutex> l(g_lock);
    if (g_spare.empty()) return {};
    Frame f = std::move(g_spare.back());
    g_spare.pop_back();
    return f;
}

Step::~Step() {
    f.Clear();
    std::lock_guard<std::mutex> l(g_lock);
    if (g_spare.size() < kSpare) g_spare.push_back(std::move(f));
}

}  // namespace eg
