#include <initializer_list>

#include "doctest/doctest.h"
#include "utils/fixed_step.h"

TEST_CASE("FixedStep: steps keep up with the clock at any frame rate")
{
    for (double fps : { 20.0, 29.0, 60.0, 144.0 }) {
        CAPTURE(fps);
        const double step = 1.0 / 30;
        FixedStep s;
        s.reset(100.0);
        double now = 100.0;
        int steps = 0;
        while (now < 110.0) {
            now += s.time_to_wait(now); // the loop sleeps until a step is due
            const int n = s.take(now, step, true);
            CHECK(n >= 1);
            CHECK(n <= 2);
            steps += n;
            now += 1.0 / fps; // drawing
        }
        CHECK(steps >= 299);
        CHECK(steps <= 303);
    }
}

TEST_CASE("FixedStep: a long pause is not caught up")
{
    const double step = 1.0 / 30;
    FixedStep s;
    s.reset(0.0);
    CHECK(s.take(0.0, step, true) == 1);
    CHECK(s.take(20.0, step, true) == FixedStep::max_steps(step));
    CHECK(FixedStep::max_steps(step) == 8);
    CHECK(s.time_to_wait(20.0) == doctest::Approx(step));
}

TEST_CASE("FixedStep: one step per frame when every step has to be drawn")
{
    const double step = 1.0 / 30;
    FixedStep s;
    s.reset(0.0);
    for (int i = 0; i < 10; ++i)
        CHECK(s.take(i * 0.1, step, false) == 1);
    CHECK(s.take(0.9 + step, step, true) == 1); // nothing left to catch up with
}
