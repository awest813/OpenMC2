#ifndef JOBS_H
#define JOBS_H

#include <functional>
#include <memory>

// Work for the other processors. The simulation and the drawing stay on the main thread: they share global
// state everywhere and need about a millisecond per frame. What a job gets must belong to it alone: it must not
// call the game, OpenGL, or anything else that is not known to be thread safe.
namespace jobs {

class Job;
typedef std::shared_ptr<Job> Handle;

// Starts the work on another thread. Without one (a single processor, or MC2_THREADS=0) it is done before this returns
Handle start(std::function<void()> work);

// true if the work is done, also for an empty handle
bool done(const Handle& job);

// Returns when the work is done. If no thread has begun with it yet, the caller does it
void wait(const Handle& job);

// How many threads there are besides the caller's: one less than there are processors, at most 8. MC2_THREADS sets it
int num_threads();

} // namespace jobs

#endif // JOBS_H
