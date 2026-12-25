/* pthread.c: threads, mutexes, condition variables, once, ucontext and
 * longjmp for the x32 world (port/docs/X32.md).
 *
 * The objects keep glibc's i386 sizes and their static initializers (all
 * zero, PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP's kind at word 3); the
 * locks are futex words the host waits on. */
#include "x32libc.h"

#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <setjmp.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <ucontext.h>

/* ---- threads ------------------------------------------------------------------------------- */
struct attr { uint32_t stack; int detached; };

int pthread_attr_init(pthread_attr_t *a) { memset(a, 0, sizeof *a); return 0; }
int pthread_attr_destroy(pthread_attr_t *a) { (void)a; return 0; }
int pthread_attr_setstacksize(pthread_attr_t *a, size_t n) { ((struct attr *)a)->stack = n; return 0; }
int pthread_attr_getstacksize(const pthread_attr_t *a, size_t *n) { *n = ((const struct attr *)a)->stack; return 0; }
int pthread_attr_setdetachstate(pthread_attr_t *a, int d) { ((struct attr *)a)->detached = d == PTHREAD_CREATE_DETACHED; return 0; }

int pthread_create(pthread_t *t, const pthread_attr_t *a, void *(*fn)(void *), void *arg)
{
    const struct attr *at = (const void *)a;
    return x32h_thread_create(t, (void *)fn, arg, at ? at->stack : 0, at ? at->detached : 0);
}

int pthread_join(pthread_t t, void **ret) { return x32h_thread_join((uint32_t)t, ret); }
int pthread_detach(pthread_t t) { return x32h_thread_detach((uint32_t)t); }
pthread_t pthread_self(void) { return x32h_thread_self(); }
int pthread_equal(pthread_t a, pthread_t b) { return a == b; }
int pthread_setname_np(pthread_t t, const char *n) { (void)t; (void)n; return 0; }

int sched_yield(void)
{
    x32h_nanosleep(CLOCK_MONOTONIC, 0, 0, 0);
    return 0;
}

/* ---- mutexes: 0 free, 1 held, 2 held with waiters (word 0); for a
 * recursive one the owner at word 2 and the depth at word 1 -------------------------------------- */
struct mtx { uint32_t lock, count, owner, kind; };

static uint32_t cas(uint32_t *p, uint32_t old, uint32_t new)
{
    __atomic_compare_exchange_n(p, &old, new, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
    return old;
}

static void lock_word(uint32_t *w)
{
    uint32_t c = cas(w, 0, 1);
    if (!c) return;
    do {
        if (c == 2 || cas(w, 1, 2) != 0) x32h_futex_wait(w, 2, -1, 0);
    } while ((c = cas(w, 0, 2)) != 0);
}

static void unlock_word(uint32_t *w)
{
    if (__atomic_exchange_n(w, 0, __ATOMIC_RELEASE) == 2) x32h_futex_wake(w, 1, 0);
}

int pthread_mutex_init(pthread_mutex_t *m, const pthread_mutexattr_t *a)
{
    memset(m, 0, sizeof *m);
    if (a) ((struct mtx *)m)->kind = *(const uint32_t *)a & 3;
    return 0;
}

int pthread_mutex_destroy(pthread_mutex_t *m) { (void)m; return 0; }

int pthread_mutex_lock(pthread_mutex_t *pm)
{
    struct mtx *m = (struct mtx *)pm;
    if ((m->kind & 3) == PTHREAD_MUTEX_RECURSIVE) {
        uint32_t me = x32h_thread_self();
        if (__atomic_load_n(&m->owner, __ATOMIC_RELAXED) == me) {
            m->count++;
            return 0;
        }
        lock_word(&m->lock);
        m->owner = me;
        m->count = 1;
        return 0;
    }
    lock_word(&m->lock);
    return 0;
}

int pthread_mutex_trylock(pthread_mutex_t *pm)
{
    struct mtx *m = (struct mtx *)pm;
    if ((m->kind & 3) == PTHREAD_MUTEX_RECURSIVE) {
        uint32_t me = x32h_thread_self();
        if (__atomic_load_n(&m->owner, __ATOMIC_RELAXED) == me) {
            m->count++;
            return 0;
        }
        if (cas(&m->lock, 0, 1)) return EBUSY;
        m->owner = me;
        m->count = 1;
        return 0;
    }
    return cas(&m->lock, 0, 1) ? EBUSY : 0;
}

int pthread_mutex_unlock(pthread_mutex_t *pm)
{
    struct mtx *m = (struct mtx *)pm;
    if ((m->kind & 3) == PTHREAD_MUTEX_RECURSIVE) {
        if (--m->count) return 0;
        __atomic_store_n(&m->owner, 0, __ATOMIC_RELAXED);
    }
    unlock_word(&m->lock);
    return 0;
}

int pthread_mutexattr_init(pthread_mutexattr_t *a) { memset(a, 0, sizeof *a); return 0; }
int pthread_mutexattr_destroy(pthread_mutexattr_t *a) { (void)a; return 0; }
int pthread_mutexattr_settype(pthread_mutexattr_t *a, int k) { *(uint32_t *)a = (uint32_t)k; return 0; }

/* ---- condition variables: a sequence number (word 0) waiters sleep on;
 * the clock for timed waits at word 1 ----------------------------------------------------------- */
struct cnd { uint32_t seq, clock; };

int pthread_cond_init(pthread_cond_t *c, const pthread_condattr_t *a)
{
    memset(c, 0, sizeof *c);
    if (a) ((struct cnd *)c)->clock = *(const uint32_t *)a;
    return 0;
}

int pthread_cond_destroy(pthread_cond_t *c) { (void)c; return 0; }
int pthread_condattr_init(pthread_condattr_t *a) { memset(a, 0, sizeof *a); return 0; }
int pthread_condattr_destroy(pthread_condattr_t *a) { (void)a; return 0; }
int pthread_condattr_setclock(pthread_condattr_t *a, clockid_t k) { *(uint32_t *)a = (uint32_t)k; return 0; }

static int cwait(pthread_cond_t *pc, pthread_mutex_t *pm, int64_t rel_ns)
{
    struct cnd *c = (struct cnd *)pc;
    struct mtx *m = (struct mtx *)pm;
    uint32_t seq = __atomic_load_n(&c->seq, __ATOMIC_ACQUIRE);
    uint32_t depth = m->count;   /* a recursive mutex comes back at its depth */
    if ((m->kind & 3) == PTHREAD_MUTEX_RECURSIVE) m->count = 1;
    pthread_mutex_unlock(pm);
    int e = x32h_futex_wait(&c->seq, seq, rel_ns, 0);
    pthread_mutex_lock(pm);
    if ((m->kind & 3) == PTHREAD_MUTEX_RECURSIVE) m->count = depth;
    return e == ETIMEDOUT ? ETIMEDOUT : 0;
}

int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m) { return cwait(c, m, -1); }

static int64_t until(clockid_t clock, const struct timespec *t)
{
    struct timespec now;
    clock_gettime(clock, &now);
    int64_t d = ((int64_t)t->tv_sec - now.tv_sec) * 1000000000 + (t->tv_nsec - now.tv_nsec);
    return d < 0 ? 0 : d;
}

int pthread_cond_clockwait(pthread_cond_t *c, pthread_mutex_t *m, clockid_t clock, const struct timespec *t)
{
    int64_t d = until(clock, t);
    if (!d) return ETIMEDOUT;
    int e = cwait(c, m, d);
    return e ? e : until(clock, t) ? 0 : ETIMEDOUT;
}

int pthread_cond_timedwait(pthread_cond_t *c, pthread_mutex_t *m, const struct timespec *t)
{
    return pthread_cond_clockwait(c, m, (clockid_t)((struct cnd *)c)->clock, t);
}

int pthread_cond_signal(pthread_cond_t *pc)
{
    struct cnd *c = (struct cnd *)pc;
    __atomic_add_fetch(&c->seq, 1, __ATOMIC_RELEASE);
    x32h_futex_wake(&c->seq, 1, 0);
    return 0;
}

int pthread_cond_broadcast(pthread_cond_t *pc)
{
    struct cnd *c = (struct cnd *)pc;
    __atomic_add_fetch(&c->seq, 1, __ATOMIC_RELEASE);
    x32h_futex_wake(&c->seq, INT_MAX, 0);
    return 0;
}

/* ---- once: 0 not yet, 1 running, 2 done --------------------------------------------------------- */
int pthread_once(pthread_once_t *o, void (*fn)(void))
{
    uint32_t *w = (uint32_t *)o;
    for (;;) {
        uint32_t v = __atomic_load_n(w, __ATOMIC_ACQUIRE);
        if (v == 2) return 0;
        if (v == 0 && cas(w, 0, 1) == 0) {
            fn();
            __atomic_store_n(w, 2, __ATOMIC_RELEASE);
            x32h_futex_wake(w, INT_MAX, 0);
            return 0;
        }
        x32h_futex_wait(w, 1, -1, 0);
    }
}

/* ---- thread-specific data: a small table per thread, found by thread id -------------------------- */
#define KEYS 64
#define TSD_THREADS 256
static void (*key_dtor[KEYS])(void *);
static uint32_t nkeys;
static struct { uint32_t tid; void *v[KEYS]; } tsd[TSD_THREADS];

int pthread_key_create(pthread_key_t *k, void (*dtor)(void *))
{
    uint32_t i = __atomic_fetch_add(&nkeys, 1, __ATOMIC_RELAXED);
    if (i >= KEYS) return EAGAIN;
    key_dtor[i] = dtor;
    *k = i;
    return 0;
}

int pthread_key_delete(pthread_key_t k) { (void)k; return 0; }

static void **slot(pthread_key_t k, int make)
{
    uint32_t me = x32h_thread_self();
    for (int i = 0; i < TSD_THREADS; i++)
        if (tsd[i].tid == me) return &tsd[i].v[k];
    if (!make) return NULL;
    for (int i = 0; i < TSD_THREADS; i++)
        if (cas(&tsd[i].tid, 0, me) == 0) return &tsd[i].v[k];
    return NULL;
}

void *pthread_getspecific(pthread_key_t k)
{
    void **s = k < KEYS ? slot(k, 0) : NULL;
    return s ? *s : NULL;
}

int pthread_setspecific(pthread_key_t k, const void *v)
{
    void **s = k < KEYS ? slot(k, 1) : NULL;
    if (!s) return ENOMEM;
    *s = (void *)v;
    return 0;
}

/* ---- ucontext (kernel.c's EE threads) -------------------------------------------------------------- */
int getcontext(ucontext_t *u) { (void)u; return 0; }   /* only ever followed by makecontext here */

void makecontext(ucontext_t *u, void (*fn)(void), int argc, ...)
{
    uint32_t args[4] = {0};
    va_list ap;
    va_start(ap, argc);
    for (int i = 0; i < argc && i < 4; i++) args[i] = va_arg(ap, uint32_t);
    va_end(ap);
    x32h_ctx_make(u, (void *)fn, argc, args, u->uc_stack.ss_sp, u->uc_stack.ss_size, u->uc_link);
}

int swapcontext(ucontext_t *restrict from, const ucontext_t *restrict to) { return x32h_ctx_swap(from, (void *)to); }

/* ---- longjmp (setjmp is x32 lower's) -------------------------------------------------------------- */
void longjmp(struct __jmp_buf_tag env[1], int v) { x32h_longjmp(env, v); }
void _longjmp(struct __jmp_buf_tag env[1], int v) { x32h_longjmp(env, v); }
void siglongjmp(struct __jmp_buf_tag env[1], int v) { x32h_longjmp(env, v); }
void __longjmp_chk(struct __jmp_buf_tag env[1], int v) { x32h_longjmp(env, v); }
