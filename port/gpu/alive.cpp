/* See alive.h. */
#include "alive.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace xsgalive {

#if defined(_WIN32) || defined(__APPLE__)
namespace {
volatile uint32_t* g_count;
void Beat() { __atomic_fetch_add(g_count, 1u, __ATOMIC_RELAXED); }
}  // namespace
#endif

void Start(volatile uint32_t* count) {
#ifdef _WIN32
    g_count = count;
    SetTimer(nullptr, 0, 1000, [](HWND, UINT, UINT_PTR, DWORD) { Beat(); });
#elif defined(__APPLE__)
    g_count = count;
    const CFRunLoopTimerRef t = CFRunLoopTimerCreate(nullptr, CFAbsoluteTimeGetCurrent() + 1, 1, 0, 0,
                                                     [](CFRunLoopTimerRef, void*) { Beat(); }, nullptr);
    CFRunLoopAddTimer(CFRunLoopGetCurrent(), t, kCFRunLoopCommonModes);   // (the common modes: the ones of an open menu and a held edge too)
    CFRelease(t);
#else
    (void)count;
#endif
}

}  // namespace xsgalive
