#pragma once

#include <GL/glew.h>
#include <stdint.h>

// MC2_STATS=1: writes every few seconds where the time of a frame goes, e.g.
//   STATS: 60.0 fps | logic 2.1 (max 9.8) | drawing 4.0 (max 6.2) | GPU 3.1 (max 3.3) | swap 7.2 (max 16.0) ms | 812 draw calls in 240 batches
class FrameStats {
    public:
        enum Part { LOGIC, DRAWING, SWAP, GPU, NUM_PARTS };

        FrameStats();
        bool enabled() const { return enabled_; }

        void beginFrame();          // everything up to endPart belongs to that part
        void endPart(Part part);
        void beginGpu();            // around the OpenGL calls of a frame
        void endGpu();
        void endFrame(uint32_t draw_calls, uint32_t batches);

    private:
        void add(Part part, double ms);

        // results are read some frames later, so that nobody has to wait for them
        static const int NUM_QUERIES = 4;

        bool enabled_;
        uint64_t last_tick_;
        uint64_t report_tick_;
        double sum_[NUM_PARTS];
        double max_[NUM_PARTS];
        int gpu_frames_;
        int frames_;
        uint64_t draw_calls_;
        uint64_t batches_;
        GLuint queries_[NUM_QUERIES];
        bool pending_[NUM_QUERIES];
        int query_;
};
