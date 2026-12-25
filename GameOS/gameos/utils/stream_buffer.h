#pragma once

#include <cstddef>
#include <GL/glew.h>

// Data that is drawn once and then replaced: the vertices and indices the game makes every frame.
//
// With OpenGL 4.4 or ARB_buffer_storage it is a ring that stays mapped: adding data is a memcpy, the
// driver is not involved. Fences keep us from overwriting what the GPU has not drawn yet. Elsewhere
// each push replaces the whole buffer with glBufferData.
class StreamBuffer {
    public:
        StreamBuffer();

        // the most that can be pushed at once is size / NUM_SECTIONS
        bool create(size_t size, bool allow_persistent);
        void destroy();

        // returns where the data starts in the buffer, a multiple of alignment. Everything pushed before
        // has to be drawn already (glDraw* was called)
        size_t push(const void* data, size_t bytes, size_t alignment);

        GLuint id() const { return id_; }
        bool isPersistent() const { return mapped_ != NULL; }

        static const int NUM_SECTIONS = 4;

    private:
        void enterSection(int section);
        void waitFor(int section);

        GLuint id_;
        unsigned char* mapped_;
        size_t size_;
        size_t pos_;
        int section_;                   // the one with the last byte pushed
        bool left_[NUM_SECTIONS];       // written and done with, its fence comes with the next push
        GLsync fences_[NUM_SECTIONS];
};
