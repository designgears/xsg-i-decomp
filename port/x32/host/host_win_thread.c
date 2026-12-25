/* host_win_thread.c: threads, futexes, coroutines and setjmp for the x32 world on Windows
 * (port/docs/X32.md, host_win.h).
 *
 * As on Linux (host_thread.c) every x32 thread has a native stack and a shadow stack in the
 * window.  Futexes are WaitOnAddress, except on the words of the renderer's shared mapping,
 * which xsg-gpu.exe in another process wakes: those go through runtime/xsg_win32_ipc.h's named
 * events, as in the 32-bit build.  Coroutines are fibers: Windows keeps a thread's stack
 * bounds, exception chain and fiber-local storage in its TEB, which only SwitchToFiber changes
 * with the stack. */
#include "host_win.h"

#include <process.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

#include "../../runtime/xsg_win32_ipc.h"

#define L_EAGAIN 11
#define L_EINTR 4
#define L_EINVAL 22
#define L_ESRCH 3
#define L_ETIMEDOUT 110

#define MAIN_STACK (32u << 20)
#define THREAD_STACK (8u << 20)
#define STACK_GUARD 0x10000u
#define ADOPT_STACK (1u << 20)

/* ---- shadow stacks ------------------------------------------------------------------ */
static uint32_t stack_alloc(uint32_t len, uint32_t *top)
{
    len = (len + 0xffff) & ~0xffffu;
    uint32_t r = host_region_alloc(len + STACK_GUARD);
    if (!r || host_commit(r + STACK_GUARD, len)) {
        if (r) host_region_free(r, len + STACK_GUARD);
        return 0;
    }
    *top = r + STACK_GUARD + len;
    return r;
}

static void stack_free(uint32_t off, uint32_t len)
{
    if (off) host_region_free(off, ((len + 0xffff) & ~0xffffu) + STACK_GUARD);
}

/* ---- threads ------------------------------------------------------------------------- */
static SRWLOCK threads_mu = SRWLOCK_INIT;
static struct host_thread **threads;   /* by tid; tid 0 is never used */
static uint32_t nthreads, cap_threads;

static uint32_t thread_add(struct host_thread *t)
{
    AcquireSRWLockExclusive(&threads_mu);
    uint32_t id = 0;
    for (uint32_t i = 1; i < nthreads; i++)
        if (!threads[i]) { id = i; break; }
    if (!id) {
        if (nthreads + 1 >= cap_threads) {
            cap_threads = cap_threads ? 2 * cap_threads : 64;
            threads = realloc(threads, cap_threads * sizeof *threads);
        }
        if (!nthreads) threads[nthreads++] = NULL;
        id = nthreads++;
    }
    threads[id] = t;
    t->tid = id;
    ReleaseSRWLockExclusive(&threads_mu);
    return id;
}

static struct host_thread *thread_get(uint32_t tid)
{
    AcquireSRWLockShared(&threads_mu);
    struct host_thread *t = tid < nthreads ? threads[tid] : NULL;
    ReleaseSRWLockShared(&threads_mu);
    return t;
}

void hw_threads_pause(int pause)
{
    AcquireSRWLockShared(&threads_mu);
    for (uint32_t i = 1; i < nthreads; i++)
        if (threads[i] && threads[i] != host_self && threads[i]->native && !threads[i]->done)
            pause ? SuspendThread(threads[i]->native) : ResumeThread(threads[i]->native);
    ReleaseSRWLockShared(&threads_mu);
}

static void thread_release(struct host_thread *t)
{
    AcquireSRWLockExclusive(&threads_mu);
    threads[t->tid] = NULL;
    ReleaseSRWLockExclusive(&threads_mu);
    stack_free(t->stack_off, t->stack_len);
    x32h_free(t->errno_off);
    free(t);
}

static struct host_thread *thread_new(uint32_t stack)
{
    struct host_thread *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->errno_off = x32h_calloc(1, 16);
    uint32_t top = 0;
    t->stack_len = stack;
    t->stack_off = stack_alloc(stack, &top);
    if (!t->errno_off || !t->stack_off) {
        x32h_free(t->errno_off);
        free(t);
        return NULL;
    }
    t->ret = top;   /* until it runs: its first x32_sp */
    return t;
}

/* room on the native stack that a stack overflow leaves the fault handler (host_win_proc.c), so
 * its report line gets written */
void hw_thread_guarantee(void)
{
    ULONG g = 64u << 10;
    SetThreadStackGuarantee(&g);
}

void host_threads_init(void)
{
    struct host_thread *t = thread_new(MAIN_STACK);
    if (!t) host_fatal("no memory for the main thread's stack");
    x32_sp = t->ret;
    t->ret = 0;
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &t->native, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    host_self = t;
    thread_add(t);
    hw_thread_guarantee();
}

void hw_unadopt_thread(void)
{
    struct host_thread *t = host_self;
    if (!t) return;
    host_self = NULL;
    x32_sp = 0;
    thread_release(t);
}

int hw_adopt_thread(void)
{
    if (host_self) return 0;
    struct host_thread *t = thread_new(ADOPT_STACK);
    if (!t) host_fatal("no memory for a Windows thread's shadow stack");
    x32_sp = t->ret;
    t->ret = 0;
    t->detached = 1;
    host_self = t;
    thread_add(t);
    return 1;
}

static unsigned __stdcall thread_main(void *p)
{
    struct host_thread *t = p;
    host_self = t;
    x32_sp = t->ret;
    hw_thread_guarantee();
    uint32_t (*fn)(uint32_t) = (uint32_t (*)(uint32_t))x32_fn(t->start);
    uint32_t r = fn(t->arg);
    AcquireSRWLockExclusive(&threads_mu);
    t->ret = r;
    t->done = 1;
    int detached = t->detached;
    ReleaseSRWLockExclusive(&threads_mu);
    host_self = NULL;
    if (detached) thread_release(t);
    return 0;
}

int x32h_thread_create(x32p tid, x32p start, x32p arg, uint32_t stack, int detached)
{
    if (!stack) stack = THREAD_STACK;
    if (stack < (64u << 10)) stack = 64u << 10;
    struct host_thread *t = thread_new(stack);
    if (!t) return L_EAGAIN;
    t->start = start;
    t->arg = arg;
    t->detached = detached;
    uint32_t id = thread_add(t);
    unsigned native = stack < (1u << 20) ? (1u << 20) : stack;   /* the lowered code's own frames */
    if (tid) *(uint32_t *)P(tid) = id;   /* before it runs, as glibc does */
    /* suspended, so that t->native is set before the thread can finish and free t */
    HANDLE h = (HANDLE)_beginthreadex(NULL, native, thread_main, t, CREATE_SUSPENDED | STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!h) {
        thread_release(t);
        return L_EAGAIN;
    }
    if (detached) {
        t->native = NULL;
        ResumeThread(h);
        CloseHandle(h);
    } else {
        t->native = h;
        ResumeThread(h);
    }
    return 0;
}

int x32h_thread_join(uint32_t tid, x32p ret)
{
    struct host_thread *t = thread_get(tid);
    if (!t || t->detached) return t ? L_EINVAL : L_ESRCH;
    WaitForSingleObject(t->native, INFINITE);
    CloseHandle(t->native);
    if (ret) *(uint32_t *)P(ret) = t->ret;
    thread_release(t);
    return 0;
}

int x32h_thread_detach(uint32_t tid)
{
    struct host_thread *t = thread_get(tid);
    if (!t) return L_ESRCH;
    AcquireSRWLockExclusive(&threads_mu);
    int done = t->done;
    t->detached = 1;
    HANDLE h = t->native;
    t->native = NULL;
    ReleaseSRWLockExclusive(&threads_mu);
    if (h) CloseHandle(h);
    if (done) thread_release(t);
    return 0;
}

uint32_t x32h_thread_self(void) { return host_self->tid; }

/* ---- futexes ------------------------------------------------------------------------- */
static uint32_t ipc_off, ipc_len;

void hw_ipc_init(uint32_t off, uint32_t len)
{
    xsg_w32_ipc_init(P(off), GetCurrentProcessId());
    ipc_len = 0;
    MemoryBarrier();
    ipc_off = off;
    ipc_len = len;
    hw_log("renderer's shared words at 0x%08x+0x%x wake by named event", off, len);
}

static int in_ipc(x32p a) { return ipc_len && a - ipc_off < ipc_len; }

static DWORD wait_ms(int64_t ns)   /* rounded up: a futex wait never ends early */
{
    if (ns < 0) return INFINITE;
    int64_t ms = (ns + 999999) / 1000000;
    return ms >= INFINITE ? INFINITE - 1 : (DWORD)ms;
}

int x32h_futex_wait(x32p addr, uint32_t val, int64_t timeout_ns, int shared)
{
    volatile uint32_t *a = P(addr);
    if (*a != val) return L_EAGAIN;
    if (shared && in_ipc(addr)) {
        struct timespec ts, *tp = NULL;
        if (timeout_ns >= 0) {
            ts.tv_sec = timeout_ns / 1000000000;
            ts.tv_nsec = (long)(timeout_ns % 1000000000);
            tp = &ts;
        }
        if (xsg_w32_futex(a, FUTEX_WAIT, val, tp) == 0) return 0;
        return *a != val ? L_EAGAIN : L_ETIMEDOUT;
    }
    /* WaitOnAddress counts its timeout in ticks of the system timer and can give up up to a tick early (19.2 ms of
     * 20 on an Intel Core Ultra 7 155U); Linux's futex never does, and a guest's timed wait takes ETIMEDOUT for "the
     * time has come", so wait again for what is left. */
    LARGE_INTEGER freq, t0, t;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    for (int64_t left = timeout_ns;;) {
        if (WaitOnAddress(a, &val, 4, wait_ms(left))) return 0;
        if (GetLastError() != ERROR_TIMEOUT) return L_EAGAIN;
        QueryPerformanceCounter(&t);
        left = timeout_ns - (int64_t)((double)(t.QuadPart - t0.QuadPart) * 1e9 / (double)freq.QuadPart);
        if (left <= 0) return L_ETIMEDOUT;
    }
}

int x32h_futex_wake(x32p addr, int n, int shared)
{
    void *a = P(addr);
    if (shared && in_ipc(addr)) {
        xsg_w32_futex(a, FUTEX_WAKE, 0, NULL);
        WakeByAddressAll(a);   /* a thread of this process that waited before the mapping was known */
        return n;
    }
    if (n == 1) WakeByAddressSingle(a);
    else WakeByAddressAll(a);
    return n;
}

/* ---- coroutines ---------------------------------------------------------------------- */
#define CTX_MAGIC 0x43323358u   /* "X32C", at ucp+20 (uc_mcontext), the index after it */
#define CTX_MAX_ARGS 4

struct ctx {
    uint32_t ucp;
    void *fiber;
    int own;                    /* made by x32h_ctx_make, so ours to delete */
    uint32_t xsp;               /* the saved shadow stack pointer */
    uint32_t fn, argc, args[CTX_MAX_ARGS], top, link;
};

static SRWLOCK ctx_mu = SRWLOCK_INIT;
static struct ctx **ctxs;
static uint32_t nctxs;

static struct ctx *ctx_get(uint32_t ucp, int make)
{
    uint32_t *u = P(ucp + 20);
    AcquireSRWLockExclusive(&ctx_mu);
    struct ctx *c = NULL;
    if (u[0] == CTX_MAGIC && u[1] < nctxs && ctxs[u[1]] && ctxs[u[1]]->ucp == ucp) c = ctxs[u[1]];
    if (!c && make) {
        c = calloc(1, sizeof *c);
        c->ucp = ucp;
        ctxs = realloc(ctxs, (nctxs + 1) * sizeof *ctxs);
        ctxs[nctxs] = c;
        u[0] = CTX_MAGIC;
        u[1] = nctxs++;
    }
    ReleaseSRWLockExclusive(&ctx_mu);
    return c;
}

static void as_fiber(void)
{
    if (!IsThreadAFiber() && !ConvertThreadToFiberEx(NULL, FIBER_FLAG_FLOAT_SWITCH))
        host_fatal("ConvertThreadToFiberEx failed (error %lu)", GetLastError());
}

static void WINAPI fiber_main(void *p)
{
    struct ctx *c = p;
    hw_thread_guarantee();   /* the guarantee is the fiber's own, not its thread's */
    x32_sp = c->top;
    uint32_t *a = c->args;
    void *f = x32_fn(c->fn);
    switch (c->argc) {
    case 0: ((void (*)(void))f)(); break;
    case 1: ((void (*)(uint32_t))f)(a[0]); break;
    case 2: ((void (*)(uint32_t, uint32_t))f)(a[0], a[1]); break;
    case 3: ((void (*)(uint32_t, uint32_t, uint32_t))f)(a[0], a[1], a[2]); break;
    default: ((void (*)(uint32_t, uint32_t, uint32_t, uint32_t))f)(a[0], a[1], a[2], a[3]); break;
    }
    struct ctx *l = c->link ? ctx_get(c->link, 0) : NULL;
    if (!l || !l->fiber) host_fatal("a coroutine returned and has no uc_link");
    SwitchToFiber(l->fiber);
    host_fatal("a coroutine that had returned was resumed");
}

static void ctx_drop_fiber(struct ctx *c)   /* never the running one: makecontext on it is undefined */
{
    if (c->fiber && c->own && c->fiber != GetCurrentFiber()) DeleteFiber(c->fiber);
    c->fiber = NULL;
    c->own = 0;
}

int x32h_ctx_make(x32p ucp, x32p fn, int argc, x32p args, x32p stack, uint32_t size, x32p link)
{
    if (argc < 0 || argc > CTX_MAX_ARGS) host_fatal("makecontext with %d arguments", argc);
    as_fiber();
    struct ctx *c = ctx_get(ucp, 1);
    ctx_drop_fiber(c);
    /* the lowered code's own frames: reserved as on Linux (at least 1 MB), committed as used */
    SIZE_T reserve = size < (512u << 10) ? (1u << 20) : ((SIZE_T)size * 2 + 0xffff) & ~(SIZE_T)0xffff;
    c->fiber = CreateFiberEx(64u << 10, reserve, FIBER_FLAG_FLOAT_SWITCH, fiber_main, c);
    if (!c->fiber) host_fatal("no memory for a coroutine's stack (error %lu)", GetLastError());
    c->own = 1;
    c->fn = fn;
    c->argc = (uint32_t)argc;
    for (int i = 0; i < argc; i++) c->args[i] = ((uint32_t *)P(args))[i];
    c->top = (stack + size) & ~15u;
    c->link = link;
    return 0;
}

int x32h_ctx_swap(x32p from, x32p to)
{
    as_fiber();
    struct ctx *f = ctx_get(from, 1), *t = ctx_get(to, 0);
    if (!t || !t->fiber) host_fatal("swapcontext to a context that was never made or saved");
    void *me = GetCurrentFiber();
    if (f->fiber != me) {   /* from now names where this code runs */
        ctx_drop_fiber(f);
        f->fiber = me;
    }
    f->xsp = x32_sp;
    SwitchToFiber(t->fiber);
    x32_sp = f->xsp;   /* back here: f is ours again */
    return 0;
}

/* ---- setjmp / longjmp ---------------------------------------------------------------- */
/* x32 lower calls the C runtime's _setjmp(native, NULL): with no frame to unwind to, longjmp restores
 * the registers directly, as _longjmp does on Linux */
void x32h_jmpbuf_set(x32p env, void *native)
{
    uint32_t *e = P(env);
    memcpy(e, &native, sizeof native);
    e[2] = x32_sp;
}

void x32h_longjmp(x32p env, int v)
{
    uint32_t *e = P(env);
    void *nb;
    memcpy(&nb, e, sizeof nb);
    x32_sp = e[2];
    longjmp(*(jmp_buf *)nb, v ? v : 1);
}
