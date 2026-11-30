/*
 * [debug] agent = PATH: a lockstep controller on a Unix socket, for automated play
 * (port/tools/agent/).  The game listens on PATH; once a controller connects, every pad read
 * of port 0 (once a game frame) sends a header and waits for the controller's commands:
 *
 *   game -> "F <vblank> <scene> <map>\n"
 *   controller commands, one per line, answered in order:
 *     p ADDR N         read N bytes (N <= 65536) of this process at ADDR (hex) -> "d HEX\n" or "e\n"
 *     w ADDR HEX       write the bytes HEX at ADDR                            -> "k\n" or "e\n"
 *     g MASK LX LY RX RY N   the pad for the next N pad reads (MASK: SCE_PAD bits, hex;
 *                      sticks 0..255, 128 centre); the game runs on (no reply)
 *     q                disconnect (the game runs on with the live pad)
 *
 * Addresses are this process's: the game is a non-PIE 32-bit executable whose PS2 memory is
 * mapped at the PS2 addresses, so nm on the binary (and the PS2 pointers in game memory) give
 * them directly.  Reads and writes go through process_vm_readv/writev, so a bad address
 * answers "e" instead of faulting.  While a controller is connected it replaces the live pad
 * and the scripted one.
 */
#ifdef _WIN32
int xsg_agent_pad(unsigned *mask, unsigned char st[4]) { (void)mask; (void)st; return 0; }
#else
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <unistd.h>

#include "xsg_rt.h"
#include "xsg_settings.h"

extern char xsg_room_scene[16];
extern const char *xsg_room_map;

static int lfd = -1, cfd = -1, tried;
static unsigned hold, hold_mask;
static unsigned char hold_st[4] = {128, 128, 128, 128}; /* LX LY RX RY */
static char rbuf[1 << 17];
static int rlen;

static void agent_drop(void)
{
    if (cfd >= 0) {
        close(cfd);
        xsg_logf("[agent] controller gone\n");
    }
    cfd = -1;
    hold = 0;
}

static int send_all(const char *s, size_t n)
{
    while (n) {
        ssize_t k = send(cfd, s, n, MSG_NOSIGNAL);
        if (k <= 0) {
            if (k < 0 && errno == EINTR)
                continue;
            agent_drop();
            return -1;
        }
        s += k;
        n -= (size_t)k;
    }
    return 0;
}

/* one line from the controller (blocking), without the newline; NULL when it went away */
static char *read_line(void)
{
    static char line[1 << 17];
    for (;;) {
        for (int i = 0; i < rlen; i++)
            if (rbuf[i] == '\n') {
                int n = i < (int)sizeof line - 1 ? i : (int)sizeof line - 1;
                memcpy(line, rbuf, (size_t)n);
                line[n] = 0;
                memmove(rbuf, rbuf + i + 1, (size_t)(rlen - i - 1));
                rlen -= i + 1;
                return line;
            }
        if (rlen == (int)sizeof rbuf) {
            agent_drop();
            return NULL;
        }
        ssize_t k = recv(cfd, rbuf + rlen, sizeof rbuf - (size_t)rlen, 0);
        if (k <= 0) {
            if (k < 0 && errno == EINTR)
                continue;
            agent_drop();
            return NULL;
        }
        rlen += (int)k;
    }
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void do_peek(const char *s)
{
    char *e;
    unsigned long addr = strtoul(s, &e, 16);
    unsigned long n = strtoul(e, &e, 0);
    static unsigned char buf[65536];
    static char out[2 * 65536 + 4];
    if (n == 0 || n > sizeof buf) {
        send_all("e\n", 2);
        return;
    }
    struct iovec l = {buf, n}, r = {(void *)(uintptr_t)addr, n};
    if (process_vm_readv(getpid(), &l, 1, &r, 1, 0) != (ssize_t)n) {
        send_all("e\n", 2);
        return;
    }
    static const char hx[] = "0123456789abcdef";
    out[0] = 'd';
    out[1] = ' ';
    for (unsigned long i = 0; i < n; i++) {
        out[2 + 2 * i] = hx[buf[i] >> 4];
        out[3 + 2 * i] = hx[buf[i] & 15];
    }
    out[2 + 2 * n] = '\n';
    send_all(out, 3 + 2 * n);
}

static void do_poke(const char *s)
{
    char *e;
    unsigned long addr = strtoul(s, &e, 16);
    static unsigned char buf[65536];
    size_t n = 0;
    while (*e == ' ')
        e++;
    while (n < sizeof buf && hexval(e[0]) >= 0 && hexval(e[1]) >= 0) {
        buf[n++] = (unsigned char)(hexval(e[0]) << 4 | hexval(e[1]));
        e += 2;
    }
    struct iovec l = {buf, n}, r = {(void *)(uintptr_t)addr, n};
    if (!n || process_vm_writev(getpid(), &l, 1, &r, 1, 0) != (ssize_t)n)
        send_all("e\n", 2);
    else
        send_all("k\n", 2);
}

static void agent_listen(void)
{
    tried = 1;
    const char *path = xsg_cfg("debug.agent");
    if (!path || !*path)
        return;
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof a.sun_path, "%s", path);
    unlink(path);
    lfd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (lfd < 0 || bind(lfd, (struct sockaddr *)&a, sizeof a) < 0 || listen(lfd, 1) < 0) {
        xsg_logf("[agent] cannot listen on %s (%d)\n", path, errno);
        if (lfd >= 0)
            close(lfd);
        lfd = -1;
        return;
    }
    xsg_logf("[agent] listening on %s\n", path);
}

/* Called by scePadRead for port 0.  Returns 1 and fills the mask and sticks (LX LY RX RY)
   while a controller is connected. */
int xsg_agent_pad(unsigned *mask, unsigned char st[4])
{
    if (!tried)
        agent_listen();
    if (lfd < 0)
        return 0;
    if (cfd < 0) {
        cfd = accept4(lfd, NULL, NULL, SOCK_CLOEXEC);
        if (cfd < 0)
            return 0;
        int fl = fcntl(cfd, F_GETFL);
        fcntl(cfd, F_SETFL, fl & ~O_NONBLOCK);
        rlen = 0;
        hold = 0;
        xsg_logf("[agent] controller connected at vblank %u\n", xsg_frame);
    }
    if (hold == 0) {
        char hdr[160];
        int n = snprintf(hdr, sizeof hdr, "F %u %s %s\n", xsg_frame, xsg_room_scene[0] ? xsg_room_scene : "-",
                         xsg_room_map ? xsg_room_map : "-");
        if (send_all(hdr, (size_t)n) < 0)
            return 0;
        for (;;) {
            char *l = read_line();
            if (!l)
                return 0;
            if (l[0] == 'p' && l[1] == ' ')
                do_peek(l + 2);
            else if (l[0] == 'w' && l[1] == ' ')
                do_poke(l + 2);
            else if (l[0] == 'g' && l[1] == ' ') {
                char *e;
                unsigned v[6];
                const char *s = l + 2;
                v[0] = (unsigned)strtoul(s, &e, 16);
                for (int i = 1; i < 6; i++) {
                    s = e;
                    v[i] = (unsigned)strtoul(s, &e, 0);
                }
                hold_mask = v[0] & 0xffff;
                for (int i = 0; i < 4; i++)
                    hold_st[i] = (unsigned char)(v[1 + i] > 255 ? 255 : v[1 + i]);
                hold = v[5] ? v[5] : 1;
                break;
            } else if (l[0] == 'q') {
                agent_drop();
                return 0;
            } else {
                send_all("e\n", 2);
            }
            if (cfd < 0)
                return 0;
        }
    }
    hold--;
    *mask = hold_mask;
    memcpy(st, hold_st, 4);
    return 1;
}
#endif /* !_WIN32 */
