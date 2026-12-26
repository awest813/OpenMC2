#include "doctest/doctest.h"
#include "utils/jobs.h"

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

TEST_CASE("Jobs: every one is done exactly once")
{
    std::vector<int> results(1000, 0);
    std::atomic<int> count(0);
    std::vector<jobs::Handle> handles;
    for (int i = 0; i < (int)results.size(); ++i) {
        handles.push_back(jobs::start([&results, &count, i]() {
            results[i] += i + 1;
            ++count;
        }));
    }
    // in another order than they were started
    for (int i = (int)results.size() - 1; i >= 0; --i) {
        jobs::wait(handles[i]);
        CHECK(jobs::done(handles[i]));
        CHECK(results[i] == i + 1);
    }
    CHECK(count == (int)results.size());
    jobs::wait(handles[0]); // again
    CHECK(count == (int)results.size());
}

TEST_CASE("Jobs: several threads wait for the same one")
{
    std::atomic<int> value(0);
    const jobs::Handle job = jobs::start([&]() {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        value = 42;
    });
    std::atomic<int> right(0);
    std::vector<std::thread> threads;
    for (int i = 0; i < 4; ++i)
        threads.emplace_back([&]() { jobs::wait(job); right += value == 42; });
    for (std::thread& t : threads)
        t.join();
    CHECK(right == 4);
}

TEST_CASE("Jobs: a waiting job is done by who needs it while all threads are busy")
{
    std::atomic<bool> go(false);
    std::vector<jobs::Handle> blockers;
    for (int i = 0; i < jobs::num_threads(); ++i)
        blockers.push_back(jobs::start([&]() { while (!go) std::this_thread::yield(); }));
    bool ran = false;
    jobs::wait(jobs::start([&]() { ran = true; })); // would never return otherwise
    CHECK(ran);
    go = true;
    for (const jobs::Handle& job : blockers)
        jobs::wait(job);
}

TEST_CASE("Jobs: what the work holds is released with it, empty handles")
{
    const std::shared_ptr<int> data = std::make_shared<int>(1);
    const jobs::Handle job = jobs::start([data]() {});
    jobs::wait(job);
    CHECK(data.use_count() == 1);
    CHECK(jobs::done(jobs::Handle()));
    jobs::wait(jobs::Handle());
}
