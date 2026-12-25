/*
 * macOS port (port/docs/MACOS.md): the cross-process wait/wake that the Linux
 * build does with shared futexes on the GpuShm words (gpu_ipc.h), and the
 * shared memory that Linux makes with memfd_create.
 *
 * macOS 14.4 and later wait on a word of shared memory across processes:
 * os_sync_wait_on_address with the SHARED flags, the same protocol as the
 * futex (sleep while the word holds the value, up to a timeout; wake one or
 * all).  Both processes must use them with the SHARED flags.
 *
 * The shared memory: a POSIX shm object, unlinked as soon as it is open, so
 * only the file descriptor names it (like a memfd).  The game passes it to
 * xsg-gpu as fd XSG_GPU_FD, as on Linux.
 *
 * Header-only, C and C++; included by runtime/gpu_client.cpp and
 * gpu/xsg_gpu.cpp under __APPLE__ only.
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

/* futex(2) as gpu_client.cpp / xsg_gpu.cpp call it: FUTEX_WAIT sleeps while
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

/* Anonymous shared memory of `size` bytes (memfd_create's stand-in): the fd,
 * or -1.  close-on-exec, as gpu_client.cpp makes its memfd. */
static inline int xsg_mac_shm_create(size_t size)
{
    char name[48];
    for (int tries = 0; tries < 16; tries++) {
        snprintf(name, sizeof name, "/xsg-gpu-%d-%d", (int)getpid(), tries);
        const int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd < 0) {
            if (errno == EEXIST)
                continue;
            return -1;
        }
        shm_unlink(name);
        if (ftruncate(fd, (off_t)size) != 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) != 0) {
            close(fd);
            return -1;
        }
        return fd;
    }
    return -1;
}

#endif /* __APPLE__ */
#endif /* XSG_MAC_IPC_H */
