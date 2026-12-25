/*
 * macOS port (port/docs/X32.md): the cross-process wait/wake that the Linux
 * build does with shared futexes on the GpuShm words (gpu_ipc.h).
 *
 * macOS 14.4 and later wait on a word of shared memory across processes:
 * os_sync_wait_on_address with the SHARED flags, the same protocol as the
 * futex (sleep while the word holds the value, up to a timeout; wake one or
 * all).  Both processes must use them with the SHARED flags.
 *
 * The shared memory is the game's memfd, which the x32 host makes as a POSIX
 * shm object unlinked at once (port/x32/host/host_core.c x32h_memfd_create).
 *
 * Header-only, C and C++; included by gpu/xsg_gpu.cpp under __APPLE__ only
 * (the game side is the x32 host).
 */
#ifndef XSG_MAC_IPC_H
#define XSG_MAC_IPC_H
#ifdef __APPLE__

#include <errno.h>
#include <fcntl.h>
#include <os/os_sync_wait_on_address.h>
#include <stdint.h>
#include <stdio.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#ifndef FUTEX_WAIT
#define FUTEX_WAIT 0
#endif
#ifndef FUTEX_WAKE
#define FUTEX_WAKE 1
#endif

/* futex(2) as xsg_gpu.cpp calls it: FUTEX_WAIT sleeps while
 * *addr == val (up to ts, or forever; 0, or -1 with errno), FUTEX_WAKE wakes
 * one waiter (val 1) or all. */
static inline long xsg_mac_futex(volatile uint32_t *addr, int op, uint32_t val, const struct timespec *ts)
{
    void *a = (void *)(uintptr_t)addr;
    if (op == FUTEX_WAKE) {
        const int r = val == 1 ? os_sync_wake_by_address_any(a, 4, OS_SYNC_WAKE_BY_ADDRESS_SHARED)
                               : os_sync_wake_by_address_all(a, 4, OS_SYNC_WAKE_BY_ADDRESS_SHARED);
        return r == 0 || errno == ENOENT ? 0 : -1;   /* ENOENT: nobody was waiting */
    }
    if (!ts)
        return os_sync_wait_on_address(a, val, 4, OS_SYNC_WAIT_ON_ADDRESS_SHARED) < 0 ? -1 : 0;
    const uint64_t ns = (uint64_t)ts->tv_sec * 1000000000u + (uint64_t)ts->tv_nsec;
    if (!ns) {
        errno = ETIMEDOUT;
        return -1;
    }
    return os_sync_wait_on_address_with_timeout(a, val, 4, OS_SYNC_WAIT_ON_ADDRESS_SHARED, OS_CLOCK_MACH_ABSOLUTE_TIME, ns) < 0
               ? -1 : 0;
}

#endif /* __APPLE__ */
#endif /* XSG_MAC_IPC_H */
