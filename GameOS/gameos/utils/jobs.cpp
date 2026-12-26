#include "utils/jobs.h"

#include <SDL2/SDL.h>

#include <stdlib.h>
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <system_error>
#include <thread>
#include <vector>

namespace jobs {

class Job {
    public:
        explicit Job(std::function<void()> work): work_(std::move(work)), state_(WAITING) {}

        // does the work unless somebody else has begun with it
        void run() {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if(state_ != WAITING)
                    return;
                state_ = RUNNING;
            }
            work_();
            work_ = nullptr; // and what it holds
            {
                std::lock_guard<std::mutex> lock(mutex_);
                state_ = DONE;
            }
            finished_.notify_all();
        }

        void wait() {
            run();
            std::unique_lock<std::mutex> lock(mutex_);
            finished_.wait(lock, [this]() { return state_ == DONE; });
        }

        bool done() {
            std::lock_guard<std::mutex> lock(mutex_);
            return state_ == DONE;
        }

    private:
        enum State { WAITING, RUNNING, DONE };

        std::function<void()> work_;
        std::mutex mutex_;
        std::condition_variable finished_;
        State state_;
};

namespace {

int wanted_threads()
{
    int count = (int)std::thread::hardware_concurrency() - 1;
    if(const char* env = getenv("MC2_THREADS"))
        count = atoi(env);
    return std::max(0, std::min(count, 8));
}

class Pool {
    public:
        Pool(): stop_(false) {
            const int count = wanted_threads();
            for(int i = 0; i < count; ++i) {
                try {
                    threads_.emplace_back([this]() { loop(); });
                } catch(const std::system_error&) {
                    break; // as many as the system allows
                }
            }
        }

        // What is still waiting is left to those who wait for it
        ~Pool() {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                stop_ = true;
            }
            wake_.notify_all();
            for(std::thread& t : threads_)
                t.join();
        }

        int size() const { return (int)threads_.size(); }

        void add(const Handle& job) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                queue_.push_back(job);
            }
            wake_.notify_one();
        }

    private:
        void loop() {
            for(;;) {
                Handle job;
                {
                    std::unique_lock<std::mutex> lock(mutex_);
                    wake_.wait(lock, [this]() { return stop_ || !queue_.empty(); });
                    if(stop_)
                        return;
                    job = std::move(queue_.front());
                    queue_.pop_front();
                }
                job->run();
#if SDL_VERSION_ATLEAST(2, 0, 16)
                // what SDL keeps for each thread (its last error). It only does this itself for threads it created
                SDL_TLSCleanup();
#endif
            }
        }

        std::mutex mutex_;
        std::condition_variable wake_;
        std::deque<Handle> queue_;
        bool stop_;
        std::vector<std::thread> threads_;
};

Pool& pool()
{
    static Pool p;
    return p;
}

} // namespace

Handle start(std::function<void()> work)
{
    Handle job = std::make_shared<Job>(std::move(work));
    if(pool().size() == 0)
        job->run();
    else
        pool().add(job);
    return job;
}

bool done(const Handle& job)
{
    return !job || job->done();
}

void wait(const Handle& job)
{
    if(job)
        job->wait();
}

int num_threads()
{
    return pool().size();
}

} // namespace jobs
