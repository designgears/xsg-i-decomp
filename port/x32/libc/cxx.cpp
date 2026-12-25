// cxx.cpp: the parts of the C++ runtime (libstdc++'s compiled members) the
// port's C++ code calls, for the x32 world (port/docs/X32.md).  The
// declarations are libstdc++'s headers'; the definitions here are our own.
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <thread>

extern "C" int x32h_hardware_concurrency(void);

// ---- std::string: the members libstdc++ keeps out of line -----------------------------------
template class std::__cxx11::basic_string<char>;

// ---- errors: no exceptions in the x32 world, so they end the program -------------------------
[[noreturn]] static void fail(const char *what, const char *msg)
{
    fprintf(stderr, "xsg (x32): %s: %s\n", what, msg ? msg : "");
    fflush(stderr);
    abort();
}

namespace std {
void __throw_logic_error(const char *m) { fail("logic_error", m); }
void __throw_length_error(const char *m) { fail("length_error", m); }
void __throw_out_of_range(const char *m) { fail("out_of_range", m); }
void __throw_out_of_range_fmt(const char *m, ...) { fail("out_of_range", m); }
void __throw_invalid_argument(const char *m) { fail("invalid_argument", m); }
void __throw_runtime_error(const char *m) { fail("runtime_error", m); }
void __throw_bad_alloc() { fail("bad_alloc", nullptr); }
void __throw_bad_array_new_length() { fail("bad_array_new_length", nullptr); }
void __throw_bad_function_call() { fail("bad_function_call", nullptr); }
void __throw_system_error(int e)
{
    char b[32];
    snprintf(b, sizeof b, "error %d", e);
    fail("system_error", b);
}
void terminate() noexcept { fail("terminate", nullptr); }
}  // namespace std

extern "C" void __cxa_pure_virtual() { fail("pure virtual call", nullptr); }

// ---- new and delete -----------------------------------------------------------------------------
void *operator new(std::size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) std::__throw_bad_alloc();
    return p;
}
void *operator new[](std::size_t n) { return operator new(n); }
void *operator new(std::size_t n, const std::nothrow_t &) noexcept { return malloc(n ? n : 1); }
void *operator new[](std::size_t n, const std::nothrow_t &) noexcept { return malloc(n ? n : 1); }
void *operator new(std::size_t n, std::align_val_t a)
{
    void *p = aligned_alloc((std::size_t)a, n ? n : 1);
    if (!p) std::__throw_bad_alloc();
    return p;
}
void *operator new[](std::size_t n, std::align_val_t a) { return operator new(n, a); }
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, std::size_t) noexcept { free(p); }
void operator delete[](void *p, std::size_t) noexcept { free(p); }
void operator delete(void *p, std::align_val_t) noexcept { free(p); }
void operator delete[](void *p, std::align_val_t) noexcept { free(p); }
void operator delete(void *p, std::size_t, std::align_val_t) noexcept { free(p); }
void operator delete[](void *p, std::size_t, std::align_val_t) noexcept { free(p); }

// ---- shared_ptr's make_shared tag (without RTTI: compared by address) --------------------------
bool std::_Sp_make_shared_tag::_S_eq(const std::type_info &ti) noexcept { return &ti == &_S_ti(); }

// ---- clocks -------------------------------------------------------------------------------------
std::chrono::steady_clock::time_point std::chrono::steady_clock::now() noexcept
{
    timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return time_point(duration(std::chrono::seconds(t.tv_sec) + std::chrono::nanoseconds(t.tv_nsec)));
}

std::chrono::system_clock::time_point std::chrono::system_clock::now() noexcept
{
    timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    return time_point(duration(std::chrono::seconds(t.tv_sec) + std::chrono::nanoseconds(t.tv_nsec)));
}

// ---- threads ------------------------------------------------------------------------------------
std::thread::_State::~_State() = default;

void std::thread::_M_start_thread(_State_ptr st, void (*)())
{
    void *(*entry)(void *) = [](void *p) -> void * {   // a lambda here may name the private _State
        _State *s = static_cast<_State *>(p);
        s->_M_run();
        delete s;
        return nullptr;
    };
    pthread_t t;
    int e = pthread_create(&t, nullptr, entry, st.get());
    if (e) std::__throw_system_error(e);
    st.release();
    _M_id = id(t);
}

void std::thread::join()
{
    int e = joinable() ? pthread_join(_M_id._M_thread, nullptr) : 22;
    if (e) std::__throw_system_error(e);
    _M_id = id();
}

void std::thread::detach()
{
    int e = joinable() ? pthread_detach(_M_id._M_thread) : 22;
    if (e) std::__throw_system_error(e);
    _M_id = id();
}

unsigned std::thread::hardware_concurrency() noexcept { return (unsigned)x32h_hardware_concurrency(); }

// ---- condition_variable -------------------------------------------------------------------------
std::condition_variable::condition_variable() noexcept = default;
std::condition_variable::~condition_variable() noexcept = default;
void std::condition_variable::notify_one() noexcept { _M_cond.notify_one(); }
void std::condition_variable::notify_all() noexcept { _M_cond.notify_all(); }
void std::condition_variable::wait(std::unique_lock<std::mutex> &l) { _M_cond.wait(*l.mutex()); }

// ---- the red-black tree under std::map and std::set ---------------------------------------------
// The tree's header node: parent = the root, left = the leftmost node,
// right = the rightmost; the root's parent is the header, which is red.
namespace {
using B = std::_Rb_tree_node_base;
constexpr std::_Rb_tree_color red = std::_S_red, black = std::_S_black;

void rot_left(B *x, B *&root)
{
    B *y = x->_M_right;
    x->_M_right = y->_M_left;
    if (y->_M_left) y->_M_left->_M_parent = x;
    y->_M_parent = x->_M_parent;
    if (x == root) root = y;
    else if (x == x->_M_parent->_M_left) x->_M_parent->_M_left = y;
    else x->_M_parent->_M_right = y;
    y->_M_left = x;
    x->_M_parent = y;
}

void rot_right(B *x, B *&root)
{
    B *y = x->_M_left;
    x->_M_left = y->_M_right;
    if (y->_M_right) y->_M_right->_M_parent = x;
    y->_M_parent = x->_M_parent;
    if (x == root) root = y;
    else if (x == x->_M_parent->_M_right) x->_M_parent->_M_right = y;
    else x->_M_parent->_M_left = y;
    y->_M_right = x;
    x->_M_parent = y;
}

bool is_black(const B *x) { return !x || x->_M_color == black; }
}  // namespace

namespace std {
_Rb_tree_node_base *_Rb_tree_increment(_Rb_tree_node_base *x) throw()
{
    if (x->_M_right) {
        x = x->_M_right;
        while (x->_M_left) x = x->_M_left;
        return x;
    }
    B *y = x->_M_parent;
    while (x == y->_M_right) {
        x = y;
        y = y->_M_parent;
    }
    return x->_M_right != y ? y : x;   // from the rightmost node: the header
}

const _Rb_tree_node_base *_Rb_tree_increment(const _Rb_tree_node_base *x) throw()
{
    return _Rb_tree_increment(const_cast<B *>(x));
}

_Rb_tree_node_base *_Rb_tree_decrement(_Rb_tree_node_base *x) throw()
{
    if (x->_M_color == red && x->_M_parent->_M_parent == x) return x->_M_right;   // the header: the last node
    if (x->_M_left) {
        B *y = x->_M_left;
        while (y->_M_right) y = y->_M_right;
        return y;
    }
    B *y = x->_M_parent;
    while (x == y->_M_left) {
        x = y;
        y = y->_M_parent;
    }
    return y;
}

const _Rb_tree_node_base *_Rb_tree_decrement(const _Rb_tree_node_base *x) throw()
{
    return _Rb_tree_decrement(const_cast<B *>(x));
}

void _Rb_tree_insert_and_rebalance(const bool left, _Rb_tree_node_base *x, _Rb_tree_node_base *p,
                                   _Rb_tree_node_base &header) throw()
{
    B *&root = header._M_parent;
    x->_M_parent = p;
    x->_M_left = x->_M_right = nullptr;
    x->_M_color = red;
    if (left) {
        p->_M_left = x;
        if (p == &header) {
            header._M_parent = x;
            header._M_right = x;
        } else if (p == header._M_left)
            header._M_left = x;
    } else {
        p->_M_right = x;
        if (p == header._M_right) header._M_right = x;
    }
    while (x != root && x->_M_parent->_M_color == red) {
        B *g = x->_M_parent->_M_parent;
        if (x->_M_parent == g->_M_left) {
            B *u = g->_M_right;
            if (u && u->_M_color == red) {
                x->_M_parent->_M_color = black;
                u->_M_color = black;
                g->_M_color = red;
                x = g;
            } else {
                if (x == x->_M_parent->_M_right) {
                    x = x->_M_parent;
                    rot_left(x, root);
                }
                x->_M_parent->_M_color = black;
                g->_M_color = red;
                rot_right(g, root);
            }
        } else {
            B *u = g->_M_left;
            if (u && u->_M_color == red) {
                x->_M_parent->_M_color = black;
                u->_M_color = black;
                g->_M_color = red;
                x = g;
            } else {
                if (x == x->_M_parent->_M_left) {
                    x = x->_M_parent;
                    rot_right(x, root);
                }
                x->_M_parent->_M_color = black;
                g->_M_color = red;
                rot_left(g, root);
            }
        }
    }
    root->_M_color = black;
}

// unlinks z (moving its successor into its place when it has two
// children), restores the colours, and returns z for the caller to free
_Rb_tree_node_base *_Rb_tree_rebalance_for_erase(_Rb_tree_node_base *const z, _Rb_tree_node_base &header) throw()
{
    B *&root = header._M_parent, *&leftmost = header._M_left, *&rightmost = header._M_right;
    B *y = z, *x, *xp;
    if (!y->_M_left) x = y->_M_right;
    else if (!y->_M_right) x = y->_M_left;
    else {
        y = y->_M_right;
        while (y->_M_left) y = y->_M_left;
        x = y->_M_right;
    }
    if (y != z) {   // the successor y takes z's place
        z->_M_left->_M_parent = y;
        y->_M_left = z->_M_left;
        if (y != z->_M_right) {
            xp = y->_M_parent;
            if (x) x->_M_parent = y->_M_parent;
            y->_M_parent->_M_left = x;
            y->_M_right = z->_M_right;
            z->_M_right->_M_parent = y;
        } else
            xp = y;
        if (root == z) root = y;
        else if (z->_M_parent->_M_left == z) z->_M_parent->_M_left = y;
        else z->_M_parent->_M_right = y;
        y->_M_parent = z->_M_parent;
        std::swap(y->_M_color, z->_M_color);
        y = z;
    } else {   // z has at most one child, x
        xp = y->_M_parent;
        if (x) x->_M_parent = y->_M_parent;
        if (root == z) root = x;
        else if (z->_M_parent->_M_left == z) z->_M_parent->_M_left = x;
        else z->_M_parent->_M_right = x;
        if (leftmost == z) {
            if (!z->_M_right) leftmost = z->_M_parent;
            else {
                B *m = x;
                while (m->_M_left) m = m->_M_left;
                leftmost = m;
            }
        }
        if (rightmost == z) {
            if (!z->_M_left) rightmost = z->_M_parent;
            else {
                B *m = x;
                while (m->_M_right) m = m->_M_right;
                rightmost = m;
            }
        }
    }
    if (y->_M_color != red) {
        while (x != root && is_black(x)) {
            if (x == xp->_M_left) {
                B *w = xp->_M_right;
                if (w->_M_color == red) {
                    w->_M_color = black;
                    xp->_M_color = red;
                    rot_left(xp, root);
                    w = xp->_M_right;
                }
                if (is_black(w->_M_left) && is_black(w->_M_right)) {
                    w->_M_color = red;
                    x = xp;
                    xp = xp->_M_parent;
                } else {
                    if (is_black(w->_M_right)) {
                        w->_M_left->_M_color = black;
                        w->_M_color = red;
                        rot_right(w, root);
                        w = xp->_M_right;
                    }
                    w->_M_color = xp->_M_color;
                    xp->_M_color = black;
                    if (w->_M_right) w->_M_right->_M_color = black;
                    rot_left(xp, root);
                    break;
                }
            } else {
                B *w = xp->_M_left;
                if (w->_M_color == red) {
                    w->_M_color = black;
                    xp->_M_color = red;
                    rot_right(xp, root);
                    w = xp->_M_left;
                }
                if (is_black(w->_M_right) && is_black(w->_M_left)) {
                    w->_M_color = red;
                    x = xp;
                    xp = xp->_M_parent;
                } else {
                    if (is_black(w->_M_left)) {
                        w->_M_right->_M_color = black;
                        w->_M_color = red;
                        rot_left(w, root);
                        w = xp->_M_left;
                    }
                    w->_M_color = xp->_M_color;
                    xp->_M_color = black;
                    if (w->_M_left) w->_M_left->_M_color = black;
                    rot_right(xp, root);
                    break;
                }
            }
        }
        if (x) x->_M_color = black;
    }
    return y;
}
}  // namespace std
