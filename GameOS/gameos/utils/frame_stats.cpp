#ifdef PLATFORM_WINDOWS
#include <windows.h>
#endif
#include "utils/frame_stats.h"
#include "utils/timing.h"

#include <cstdio>
#include <cstdlib>

static const double REPORT_SECONDS = 5.0;

FrameStats::FrameStats(): last_tick_(0), report_tick_(0), gpu_frames_(0), frames_(0), draw_calls_(0), batches_(0), query_(0)
{
    const char* env = getenv("MC2_STATS");
    enabled_ = env && env[0] == '1';
    for(int i = 0; i < NUM_PARTS; ++i)
        sum_[i] = max_[i] = 0.0;
    for(int i = 0; i < NUM_QUERIES; ++i) {
        queries_[i] = 0;
        pending_[i] = false;
    }
}

void FrameStats::add(Part part, double ms)
{
    sum_[part] += ms;
    if(ms > max_[part])
        max_[part] = ms;
}

void FrameStats::beginFrame()
{
    if(!enabled_)
        return;
    last_tick_ = timing::gettickcount();
    if(!report_tick_)
        report_tick_ = last_tick_;
}

void FrameStats::endPart(Part part)
{
    if(!enabled_)
        return;
    const uint64_t now = timing::gettickcount();
    add(part, timing::ticks2ms(now - last_tick_));
    last_tick_ = now;
}

void FrameStats::beginGpu()
{
    if(!enabled_)
        return;
    if(!queries_[0])
        glGenQueries(NUM_QUERIES, queries_);
    if(pending_[query_]) {
        GLuint64 ns = 0;
        glGetQueryObjectui64v(queries_[query_], GL_QUERY_RESULT, &ns);
        // Mesa's software driver gives the time since the computer was started now and then
        if(ns < 10000000000ull) {
            add(GPU, ns / 1e6);
            gpu_frames_++;
        }
    }
    glBeginQuery(GL_TIME_ELAPSED, queries_[query_]);
}

void FrameStats::endGpu()
{
    if(!enabled_)
        return;
    glEndQuery(GL_TIME_ELAPSED);
    pending_[query_] = true;
    query_ = (query_ + 1) % NUM_QUERIES;
}

void FrameStats::endFrame(uint32_t draw_calls, uint32_t batches)
{
    if(!enabled_)
        return;
    frames_++;
    draw_calls_ += draw_calls;
    batches_ += batches;

    const uint64_t now = timing::gettickcount();
    const double seconds = timing::ticks2sec(now - report_tick_);
    if(seconds < REPORT_SECONDS)
        return;

    const int g = gpu_frames_ ? gpu_frames_ : 1;
    fprintf(stderr, "STATS: %.1f fps | logic %.1f (max %.1f) | drawing %.1f (max %.1f) | GPU %.1f (max %.1f) | swap %.1f (max %.1f) ms | "
        "%u draw calls in %u batches\n",
        frames_ / seconds, sum_[LOGIC] / frames_, max_[LOGIC], sum_[DRAWING] / frames_, max_[DRAWING],
        sum_[GPU] / g, max_[GPU], sum_[SWAP] / frames_, max_[SWAP],
        (unsigned)(draw_calls_ / frames_), (unsigned)(batches_ / frames_));

    for(int i = 0; i < NUM_PARTS; ++i)
        sum_[i] = max_[i] = 0.0;
    gpu_frames_ = frames_ = 0;
    draw_calls_ = batches_ = 0;
    report_tick_ = now;
}
