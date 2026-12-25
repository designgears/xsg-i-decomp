/* The renderer's heap (glibc).  Large blocks (decoded textures, skies, the pictures' buffers) are mapped and given back whole when freed, at
 * one size from the start: glibc otherwise raises that size to a freed block's, and from then on keeps blocks of a few megabytes in the
 * heaps of the threads that made them (eg_ahead.h), where what is freed stays in the process.  Over rooms that grew the renderer by
 * 60 to 150 MB, a little less each round (port/docs/ENGINE.md, Measured). */
#include <cstdlib>  /* defines __GLIBC__ */
#if defined(__GLIBC__)
#include <malloc.h>

namespace {
const bool g_heap = [] { return mallopt(M_MMAP_THRESHOLD, 256 << 10) == 1; }();
}  // namespace
#endif
