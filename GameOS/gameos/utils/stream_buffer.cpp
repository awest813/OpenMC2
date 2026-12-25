#ifdef PLATFORM_WINDOWS
#include <windows.h>
#endif
#include "utils/stream_buffer.h"
#include "utils/gl_utils.h"

#include <cassert>
#include <cstdio>
#include <cstring>

// Not one of the targets used for drawing: binding there would change the vertex array object
static const GLenum TARGET = GL_COPY_WRITE_BUFFER;

StreamBuffer::StreamBuffer(): id_(0), mapped_(NULL), size_(0), pos_(0), section_(0)
{
    for(int i = 0; i < NUM_SECTIONS; ++i) {
        left_[i] = false;
        fences_[i] = 0;
    }
}

bool StreamBuffer::create(size_t size, bool allow_persistent)
{
    assert(!id_);
    size_ = size - size % NUM_SECTIONS;
    pos_ = 0;
    section_ = 0;

    glGenBuffers(1, &id_);
    if(!id_)
        return false;
    glBindBuffer(TARGET, id_);
    if(allow_persistent && (GLEW_VERSION_4_4 || GLEW_ARB_buffer_storage)) {
        const GLbitfield flags = GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT;
        glBufferStorage(TARGET, size_, NULL, flags);
        mapped_ = (unsigned char*)glMapBufferRange(TARGET, 0, size_, flags);
        if(!mapped_) {
            // its storage can't be replaced any more, start again
            glBindBuffer(TARGET, 0);
            glDeleteBuffers(1, &id_);
            while(glGetError() != GL_NO_ERROR) {}
            glGenBuffers(1, &id_);
        }
    }
    glBindBuffer(TARGET, 0);
    CHECK_GL_ERROR
    return id_ != 0;
}

void StreamBuffer::destroy()
{
    for(int i = 0; i < NUM_SECTIONS; ++i) {
        if(fences_[i])
            glDeleteSync(fences_[i]);
        fences_[i] = 0;
        left_[i] = false;
    }
    if(id_)
        glDeleteBuffers(1, &id_); // unmaps it as well
    id_ = 0;
    mapped_ = NULL;
}

void StreamBuffer::waitFor(int section)
{
    if(!fences_[section])
        return;
    // the GPU is normally far ahead of this, waiting means it is several frames behind
    GLenum result;
    do {
        result = glClientWaitSync(fences_[section], GL_SYNC_FLUSH_COMMANDS_BIT, 1000000000);
    } while(result == GL_TIMEOUT_EXPIRED);
    glDeleteSync(fences_[section]);
    fences_[section] = 0;
}

void StreamBuffer::enterSection(int section)
{
    if(section == section_)
        return;
    left_[section_] = true;
    section_ = section;
    waitFor(section);
}

size_t StreamBuffer::push(const void* data, size_t bytes, size_t alignment)
{
    if(!mapped_) {
        glBindBuffer(TARGET, id_);
        glBufferData(TARGET, bytes, data, GL_STREAM_DRAW);
        glBindBuffer(TARGET, 0);
        CHECK_GL_ERROR
        return 0;
    }

    const size_t section_size = size_ / NUM_SECTIONS;
    assert(bytes > 0 && bytes <= section_size);

    // what the last push left has been drawn from by now
    for(int i = 0; i < NUM_SECTIONS; ++i) {
        if(left_[i]) {
            fences_[i] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
            left_[i] = false;
        }
    }

    size_t start = (pos_ + alignment - 1) / alignment * alignment;
    if(start + bytes > size_)
        start = 0;
    enterSection((int)(start / section_size));
    enterSection((int)((start + bytes - 1) / section_size));

    memcpy(mapped_ + start, data, bytes);
    pos_ = start + bytes;
    return start;
}
