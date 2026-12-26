#include "eg_ahead.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

#include "eg_upload.h"
#include "../menu/cfg.h"
#include "thread_id.hpp"
#include "thread_name.hpp"

namespace eg::ahead {

struct Job {
    uint64_t set;
    std::function<void()> fn;
    int state = 0;              /* 0: waits, 1: being done, 2: done */
};

namespace {

std::mutex& g_lock = *new std::mutex;           /* (the threads may still wait on them when the program ends) */
std::condition_variable& g_more = *new std::condition_variable;
std::condition_variable& g_done = *new std::condition_variable;
std::deque<Handle>& g_queue = *new std::deque<Handle>;
std::vector<Handle>& g_open = *new std::vector<Handle>;     /* not done yet */
thread_local bool t_here;

/* With the lock: begun by the caller, who does it without the lock and then calls End */
void End(const Handle& job) {
    job->state = 2, job->fn = nullptr;
    g_open.erase(std::find(g_open.begin(), g_open.end(), job));
    g_done.notify_all();
}

void Work(unsigned index) {
    Util::register_thread_index(index);
    Util::set_current_thread_name("ahead");
    t_here = true;
    for (;;) {
        Handle job;
        {
            std::unique_lock<std::mutex> l(g_lock);
            g_more.wait(l, [] { return !g_queue.empty(); });
            job = std::move(g_queue.front());
            g_queue.pop_front();
            if (job->state) continue;           /* (Finish took it) */
            job->state = 1;
        }
        Nap();
        job->fn();
        bool last;
        {
            std::lock_guard<std::mutex> l(g_lock);
            End(job);
            last = g_queue.empty();
        }
        Nap();
        if (last || upload::Due()) upload::Flush();     /* (whoever waits for the job flushes at once) */
    }
}

}  // namespace

Handle Run(uint64_t set, std::function<void()> fn) {
    static std::once_flag started;
    std::call_once(started, [] {
        for (int i = 0; i < kThreads; ++i) std::thread(Work, kFirstIndex + unsigned(i)).detach();
    });
    auto job = std::make_shared<Job>(Job{set, std::move(fn)});
    std::lock_guard<std::mutex> l(g_lock);
    g_queue.push_back(job), g_open.push_back(job);
    g_more.notify_one();
    return job;
}

void Finish(const Handle& job) {
    if (!job) return;
    std::unique_lock<std::mutex> l(g_lock);
    if (job->state == 0) {
        job->state = 1;
        l.unlock();
        job->fn();
        l.lock();
        End(job);
        return;
    }
    g_done.wait(l, [&] { return job->state == 2; });
    l.unlock();
    upload::Flush();
}

bool Done(const Handle& job) {
    {
        std::lock_guard<std::mutex> l(g_lock);
        if (job->state != 2) return false;
    }
    upload::Flush();
    return true;
}

bool Here() { return t_here; }

void Nap() {
    static const int most = [] { const char* v = xsgcfg::CStr("debug.engine_nap"); return v && *v ? std::max(0, std::atoi(v)) : 0; }();
    if (!most) return;
    thread_local std::minstd_rand r{std::random_device{}()};
    std::this_thread::sleep_for(std::chrono::microseconds(r() % (unsigned(most) * 1000 + 1)));
}

void Settle(uint64_t set) {
    std::vector<Handle> of;
    {
        std::lock_guard<std::mutex> l(g_lock);
        for (const Handle& j : g_open)
            if (j->set == set) of.push_back(j);
    }
    for (const Handle& j : of) Finish(j);
}

}  // namespace eg::ahead
