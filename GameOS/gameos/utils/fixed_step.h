#ifndef FIXED_STEP_H
#define FIXED_STEP_H

// Decides how many game logic steps of a constant length are due (options.cfg: FixedTimestep).
// Times are in seconds on any monotonic clock. Kept free of SDL so it can be unit tested.

class FixedStep {
    public:
        // the most steps to run before drawing again; when the machine can't keep up beyond that the game
        // slows down, like the original does when a frame takes longer than 0.25 s
        static int max_steps(double step) {
            const int n = (int)(0.25 / step + 0.5);
            return n < 1 ? 1 : n;
        }

        void reset(double now) { next_ = now; }

        // seconds until the next step is due, 0 when it already is
        double time_to_wait(double now) const { return next_ > now ? next_ - now : 0.0; }

        // Call when a step is due. Returns how many to run now (at least one). Without can_catch_up it is
        // always one, so every step gets drawn, and the time lost is dropped
        int take(double now, double step, bool can_catch_up) {
            const double behind = now - next_;
            int steps = 1;
            if(behind >= step) {
                const double due = behind / step + 1.0;
                const int limit = can_catch_up ? max_steps(step) : 1;
                if(due < (double)(limit + 1)) {
                    steps = (int)due;
                } else {
                    steps = limit;
                    next_ = now; // too far behind: forget the rest
                    next_ += step;
                    return steps;
                }
            }
            next_ += steps * step;
            return steps;
        }

    private:
        double next_ = 0.0;
};

#endif // FIXED_STEP_H
