/* host_thread.c: threads, futexes, coroutines (ucontext) and setjmp for the
 * x32 world (port/docs/X32.md).
 *
 * Every x32 thread runs on a native thread with two stacks: the native one,
 * which the lowered code uses for its registers and the locals whose address
 * is never taken, and a shadow stack in the window (x32_sp) for the rest.  A
 * coroutine has both too; switching saves and restores x32_sp with the
 * native registers. */
#include "host.h"

#include <errno.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <os/os_sync_wait_on_address.h>
#define XSYM(n) "_" n
#else
#include <linux/futex.h>
#include <sys/syscall.h>
#define XSYM(n) n
#endif

#define L_EAGAIN 11
#define L_EINTR 4
#define L_EINVAL 22
#define L_ESRCH 3
#define L_ENOMEM 12
#define L_ETIMEDOUT 110

#define MAIN_STACK (32u << 20)
#define THREAD_STACK (8u << 20)
#define STACK_GUARD 0x10000u

/* ---- shadow stacks ------------------------------------------------------------------ */
/* a range of the window with an unmapped guard below; 0 when none is free */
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
static pthread_mutex_t threads_mu = PTHREAD_MUTEX_INITIALIZER;
static struct host_thread **threads;   /* by tid; tid 0 is never used */
static uint32_t nthreads, cap_threads;

static uint32_t thread_add(struct host_thread *t)
{
    pthread_mutex_lock(&threads_mu);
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
    pthread_mutex_unlock(&threads_mu);
    return id;
}

static struct host_thread *thread_get(uint32_t tid)
{
    pthread_mutex_lock(&threads_mu);
    struct host_thread *t = tid < nthreads ? threads[tid] : NULL;
    pthread_mutex_unlock(&threads_mu);
    return t;
}

static void thread_release(struct host_thread *t)
{
    pthread_mutex_lock(&threads_mu);
    threads[t->tid] = NULL;
    pthread_mutex_unlock(&threads_mu);
    stack_free(t->stack_off, t->stack_len);
    x32h_free(t->errno_off);
    free(t);
}

static struct host_thread *thread_new(uint32_t stack)
{
    struct host_thread *t = calloc(1, sizeof *t);
    if (!t) return NULL;
    t->errno_off = x32h_calloc(1, 16);
    uint32_t top;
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

void host_threads_init(void)
{
    struct host_thread *t = thread_new(MAIN_STACK);
    if (!t) host_fatal("no memory for the main thread's stack");
    x32_sp = t->ret;
    t->ret = 0;
    t->native = pthread_self();
    host_self = t;
    thread_add(t);
}

static void *thread_main(void *p)
{
    struct host_thread *t = p;
    host_self = t;
    x32_sp = t->ret;
    uint32_t (*fn)(uint32_t) = (uint32_t (*)(uint32_t))x32_fn(t->start);
    uint32_t r = fn(t->arg);
    pthread_mutex_lock(&threads_mu);
    t->ret = r;
    t->done = 1;
    int detached = t->detached;
    pthread_mutex_unlock(&threads_mu);
    if (detached) thread_release(t);
    return NULL;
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
    pthread_attr_t a;
    pthread_attr_init(&a);
    size_t native = stack < (1u << 20) ? (1u << 20) : stack;   /* the lowered code's own frames */
    pthread_attr_setstacksize(&a, native);
    if (detached) pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (tid) *(uint32_t *)P(tid) = id;   /* before it runs, as glibc does */
    int e = pthread_create(&t->native, &a, thread_main, t);
    pthread_attr_destroy(&a);
    if (e) {
        thread_release(t);
        return L_EAGAIN;
    }
    return 0;
}

int x32h_thread_join(uint32_t tid, x32p ret)
{
    struct host_thread *t = thread_get(tid);
    if (!t || t->detached) return t ? L_EINVAL : L_ESRCH;
    pthread_join(t->native, NULL);
    if (ret) *(uint32_t *)P(ret) = t->ret;
    thread_release(t);
    return 0;
}

int x32h_thread_detach(uint32_t tid)
{
    struct host_thread *t = thread_get(tid);
    if (!t) return L_ESRCH;
    pthread_mutex_lock(&threads_mu);
    int done = t->done;
    t->detached = 1;
    pthread_mutex_unlock(&threads_mu);
    pthread_detach(t->native);
    if (done) thread_release(t);
    return 0;
}

uint32_t x32h_thread_self(void) { return host_self->tid; }

/* ---- futexes ------------------------------------------------------------------------- */
int x32h_futex_wait(x32p addr, uint32_t val, int64_t timeout_ns, int shared)
{
    void *a = P(addr);
#ifdef __APPLE__
    uint32_t fl = shared ? OS_SYNC_WAIT_ON_ADDRESS_SHARED : OS_SYNC_WAIT_ON_ADDRESS_NONE;
    int r = timeout_ns < 0
        ? os_sync_wait_on_address(a, val, 4, fl)
        : os_sync_wait_on_address_with_timeout(a, val, 4, fl, OS_CLOCK_MACH_ABSOLUTE_TIME,
                                               timeout_ns ? (uint64_t)timeout_ns : 1);
    if (r >= 0) return 0;
    return errno == ETIMEDOUT ? L_ETIMEDOUT : errno == EINTR ? L_EINTR : errno == EFAULT ? L_EINVAL : L_EAGAIN;
#else
    struct timespec ts, *tp = NULL;
    if (timeout_ns >= 0) {
        ts.tv_sec = timeout_ns / 1000000000;
        ts.tv_nsec = timeout_ns % 1000000000;
        tp = &ts;
    }
    long r = syscall(SYS_futex, a, shared ? FUTEX_WAIT : FUTEX_WAIT_PRIVATE, val, tp, NULL, 0);
    return r < 0 ? host_errno_from_native(errno) : 0;
#endif
}

int x32h_futex_wake(x32p addr, int n, int shared)
{
    void *a = P(addr);
#ifdef __APPLE__
    uint32_t fl = shared ? OS_SYNC_WAKE_BY_ADDRESS_SHARED : OS_SYNC_WAKE_BY_ADDRESS_NONE;
    if (n == 1) return os_sync_wake_by_address_any(a, 4, fl) < 0 ? 0 : 1;
    return os_sync_wake_by_address_all(a, 4, fl) < 0 ? 0 : n;
#else
    long r = syscall(SYS_futex, a, shared ? FUTEX_WAKE : FUTEX_WAKE_PRIVATE, n, NULL, NULL, 0);
    return r < 0 ? 0 : (int)r;
#endif
}

/* ---- coroutines ---------------------------------------------------------------------- */
/* host_ctx_switch(&save, to): saves the callee-saved registers and the
 * floating-point control word on this stack, stores the stack pointer in
 * save, and resumes the stack pointer to.  A new context's stack is laid out
 * as if it had switched away just before host_ctx_tramp, which calls
 * host_ctx_start with the context (kept in a callee-saved register). */
void host_ctx_switch(void **save, void *to);
void host_ctx_tramp(void);
#if defined(__x86_64__)
__asm__(".text\n.p2align 4\n"
        ".globl " XSYM("host_ctx_switch") "\n" XSYM("host_ctx_switch") ":\n"
        "  pushq %rbp\n  pushq %rbx\n  pushq %r12\n  pushq %r13\n  pushq %r14\n  pushq %r15\n"
        "  subq $8, %rsp\n  stmxcsr (%rsp)\n  fnstcw 4(%rsp)\n"
        "  movq %rsp, (%rdi)\n  movq %rsi, %rsp\n"
        "  ldmxcsr (%rsp)\n  fldcw 4(%rsp)\n  addq $8, %rsp\n"
        "  popq %r15\n  popq %r14\n  popq %r13\n  popq %r12\n  popq %rbx\n  popq %rbp\n  ret\n"
        ".globl " XSYM("host_ctx_tramp") "\n" XSYM("host_ctx_tramp") ":\n"
        "  movq %r12, %rdi\n  call " XSYM("host_ctx_start") "\n  ud2\n");
#define CTX_FRAME 64      /* mxcsr/cw, r15 r14 r13 r12 rbx rbp, return address */
#elif defined(__aarch64__)
__asm__(".text\n.p2align 4\n"
        ".globl " XSYM("host_ctx_switch") "\n" XSYM("host_ctx_switch") ":\n"
        "  sub sp, sp, #176\n"
        "  stp x19, x20, [sp, #0]\n  stp x21, x22, [sp, #16]\n  stp x23, x24, [sp, #32]\n"
        "  stp x25, x26, [sp, #48]\n  stp x27, x28, [sp, #64]\n  stp x29, x30, [sp, #80]\n"
        "  stp d8, d9, [sp, #96]\n  stp d10, d11, [sp, #112]\n  stp d12, d13, [sp, #128]\n"
        "  stp d14, d15, [sp, #144]\n  mrs x9, fpcr\n  str x9, [sp, #160]\n"
        "  mov x9, sp\n  str x9, [x0]\n  mov sp, x1\n"
        "  ldp x19, x20, [sp, #0]\n  ldp x21, x22, [sp, #16]\n  ldp x23, x24, [sp, #32]\n"
        "  ldp x25, x26, [sp, #48]\n  ldp x27, x28, [sp, #64]\n  ldp x29, x30, [sp, #80]\n"
        "  ldp d8, d9, [sp, #96]\n  ldp d10, d11, [sp, #112]\n  ldp d12, d13, [sp, #128]\n"
        "  ldp d14, d15, [sp, #144]\n  ldr x9, [sp, #160]\n  msr fpcr, x9\n"
        "  add sp, sp, #176\n  ret\n"
        ".globl " XSYM("host_ctx_tramp") "\n" XSYM("host_ctx_tramp") ":\n"
        "  mov x0, x19\n  bl " XSYM("host_ctx_start") "\n  brk #0\n");
#define CTX_FRAME 176     /* x19..x30, d8..d15, fpcr */
#else
#error "host_ctx_switch: no code for this CPU"
#endif

#define CTX_MAGIC 0x43323358u   /* "X32C", at ucp+20 (uc_mcontext), the index after it */
#define CTX_MAX_ARGS 4

struct ctx {
    uint32_t ucp;
    void *nsp;                  /* the saved native stack pointer */
    uint32_t xsp;               /* the saved shadow stack pointer */
    char *nstack;               /* its own native stack, if it has one */
    size_t nstack_len;
    uint32_t fn, argc, args[CTX_MAX_ARGS], top, link;
};

static pthread_mutex_t ctx_mu = PTHREAD_MUTEX_INITIALIZER;
static struct ctx **ctxs;
static uint32_t nctxs;

static struct ctx *ctx_get(uint32_t ucp, int make)
{
    uint32_t *u = P(ucp + 20);
    pthread_mutex_lock(&ctx_mu);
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
    pthread_mutex_unlock(&ctx_mu);
    return c;
}

__attribute__((noreturn, used)) void host_ctx_start(struct ctx *c)
{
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
    if (!l) host_fatal("a coroutine returned and has no uc_link");
    void *dead;
    host_ctx_switch(&dead, l->nsp);
    __builtin_unreachable();
}

#ifdef __APPLE__
/* the native stack holding sp, [*lo, *hi): a coroutine's own or the thread's (host_core.c's crash report walks it;
   read without the lock, from a fault handler) */
int host_stack_of(uintptr_t sp, uintptr_t *lo, uintptr_t *hi)
{
    for (uint32_t i = 0; i < nctxs; i++) {
        const struct ctx *c = ctxs[i];
        if (c && c->nstack && sp >= (uintptr_t)c->nstack + 0x4000 && sp < (uintptr_t)c->nstack + c->nstack_len) {
            *lo = (uintptr_t)c->nstack + 0x4000;
            *hi = (uintptr_t)c->nstack + c->nstack_len;
            return 1;
        }
    }
    *hi = (uintptr_t)pthread_get_stackaddr_np(pthread_self());
    *lo = *hi - pthread_get_stacksize_np(pthread_self());
    return sp >= *lo && sp < *hi;
}
#endif

int x32h_ctx_make(x32p ucp, x32p fn, int argc, x32p args, x32p stack, uint32_t size, x32p link)
{
    if (argc < 0 || argc > CTX_MAX_ARGS) host_fatal("makecontext with %d arguments", argc);
    struct ctx *c = ctx_get(ucp, 1);
    size_t need = size < (256u << 10) ? (256u << 10) : ((size_t)size + 0xffff) & ~(size_t)0xffff;
    if (c->nstack_len < need) {
        if (c->nstack) munmap(c->nstack, c->nstack_len);
        int fl = MAP_PRIVATE | MAP_ANON;
#ifdef MAP_NORESERVE
        fl |= MAP_NORESERVE;
#endif
        c->nstack = mmap(NULL, need, PROT_READ | PROT_WRITE, fl, -1, 0);
        if (c->nstack == MAP_FAILED) host_fatal("no memory for a coroutine's stack");
        mprotect(c->nstack, 0x4000, PROT_NONE);   /* a guard */
        c->nstack_len = need;
    }
    c->fn = fn;
    c->argc = argc;
    for (int i = 0; i < argc; i++) c->args[i] = ((uint32_t *)P(args))[i];
    c->top = (stack + size) & ~15u;
    c->link = link;
    uintptr_t t = ((uintptr_t)c->nstack + c->nstack_len) & ~(uintptr_t)15;
    uint64_t *f = (uint64_t *)(t - CTX_FRAME);
    memset(f, 0, CTX_FRAME);
#if defined(__x86_64__)
    uint32_t mxcsr; uint16_t cw;
    __asm__ volatile("stmxcsr %0\n fnstcw %1" : "=m"(mxcsr), "=m"(cw));
    ((uint32_t *)f)[0] = mxcsr;
    ((uint16_t *)f)[2] = cw;
    f[4] = (uintptr_t)c;                 /* r12 */
    f[7] = (uintptr_t)host_ctx_tramp;    /* the return address */
#else
    uint64_t fpcr;
    __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
    f[0] = (uintptr_t)c;                 /* x19 */
    f[11] = (uintptr_t)host_ctx_tramp;   /* x30 */
    f[20] = fpcr;
#endif
    c->nsp = f;
    return 0;
}

int x32h_ctx_swap(x32p from, x32p to)
{
    struct ctx *f = ctx_get(from, 1), *t = ctx_get(to, 0);
    if (!t || !t->nsp) host_fatal("swapcontext to a context that was never made or saved");
    f->xsp = x32_sp;
    host_ctx_switch(&f->nsp, t->nsp);
    x32_sp = f->xsp;   /* back here: f is ours again */
    return 0;
}

/* ---- setjmp / longjmp ---------------------------------------------------------------- */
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
    _longjmp(nb, v ? v : 1);
}

#ifdef __aarch64__
/* ---- MXCSR ------------------------------------------------------------------------- */
/* x32 lower turns the source's ldmxcsr / stmxcsr into these (VU1 runs its programs toward zero with
 * flush-to-zero).  arm64 has the same controls in FPCR (rounding, FZ for both FTZ and DAZ) and the
 * same sticky flags in FPSR; the masks have no counterpart and are kept as they were set. */
static _Thread_local uint32_t mxcsr_masks = 0x1f80;

void x32h_ldmxcsr(uint32_t v)
{
    static const uint64_t rmode[4] = {0, 2, 1, 3};   /* MXCSR RC nearest, down, up, zero -> FPCR RN, RM, RP, RZ */
    uint64_t cr = __builtin_arm_rsr64("fpcr") & ~((3ull << 22) | (1ull << 24));
    cr |= rmode[(v >> 13) & 3] << 22;
    if (v & 0x8040)
        cr |= 1ull << 24;
    __builtin_arm_wsr64("fpcr", cr);
    uint64_t sr = __builtin_arm_rsr64("fpsr") & ~0x9full;
    sr |= (v & 1) | (v >> 2 & 1) << 1 | (v >> 3 & 1) << 2 | (v >> 4 & 1) << 3 | (v >> 5 & 1) << 4 | (v >> 1 & 1) << 7;
    __builtin_arm_wsr64("fpsr", sr);
    mxcsr_masks = v & ~0x3fu;
}

uint32_t x32h_stmxcsr(void)
{
    uint64_t sr = __builtin_arm_rsr64("fpsr");
    return mxcsr_masks | (uint32_t)((sr & 1) | (sr >> 7 & 1) << 1 | (sr >> 1 & 1) << 2 | (sr >> 2 & 1) << 3 |
                                    (sr >> 3 & 1) << 4 | (sr >> 4 & 1) << 5);
}
#endif
