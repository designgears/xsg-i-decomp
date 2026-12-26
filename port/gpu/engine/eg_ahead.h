#pragma once
/* Work done ahead of the picture that needs it (port/docs/ENGINE.md, "Textures ahead"): textures decoded and skies made on threads of their
 * own as soon as a part names them, so that the picture only takes what is ready, or waits for that one thing. */
#include <cstdint>
#include <functional>
#include <memory>

namespace eg::ahead {

constexpr int kThreads = 4;
constexpr unsigned kFirstIndex = 3;     /* Granite's thread indices of the threads: after the renderer's, the ownership GS's and frame_rate's */

struct Job;
using Handle = std::shared_ptr<Job>;

/* fn on a thread, tagged with the set it reads (Settle).  The threads may make images on the device. */
Handle Run(uint64_t set, std::function<void()> fn);
/* Done when it returns: done here if no thread has begun it yet.  Done, the images it made are on their way to the card (eg_upload.h). */
void Finish(const Handle& job);
bool Done(const Handle& job);
/* None of the jobs of a set is left: before the set changes or goes. */
void Settle(uint64_t set);
/* On one of the threads */
bool Here();
/* [debug] engine_nap: a wait of up to so many milliseconds before a job, on the threads that work ahead of the picture (tests: work late) */
void Nap();

}  // namespace eg::ahead
