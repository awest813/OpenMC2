#ifdef PLATFORM_WINDOWS
#include <windows.h>
#endif
#include <GL/glew.h>
#include <cassert>
#include <cstdio>
#include "utils/gl_utils.h"
#include "utils/texture_lock.h"

uint32_t* TextureLock::lock(const Texture& tex, bool read_only)
{
    assert(tex.fmt_ == TF_R8 || tex.fmt_ == TF_RGB8 || tex.fmt_ == TF_RGBA8);

    read_only_ = read_only;
    if(num_locks_ < 2)
        ++num_locks_;

    if(!copy_valid_) {
        pixels_.resize((size_t)tex.w * tex.h);
        glBindTexture(GL_TEXTURE_2D, tex.id);
        glGetTexImage(GL_TEXTURE_2D, 0, GL_BGRA, GL_UNSIGNED_BYTE, pixels_.data());
        CHECK_GL_ERROR
        glBindTexture(GL_TEXTURE_2D, 0);
    }
    return pixels_.data();
}

void TextureLock::unlock(const Texture& tex)
{
    if(!read_only_) {
        glBindTexture(GL_TEXTURE_2D, tex.id);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, tex.w, tex.h, GL_BGRA, GL_UNSIGNED_BYTE, pixels_.data());
        CHECK_GL_ERROR
        glBindTexture(GL_TEXTURE_2D, 0);
    }

    // Keep the pixels only if they are exactly what reading the texture back would give: nothing stops
    // the caller from writing to a read only lock, and other formats don't store all channels
    const bool keep = !read_only_ && num_locks_ > 1 && (tex.fmt_ == TF_RGBA8 || tex.fmt_ == TF_RGB8);
    if(!keep) {
        invalidate();
        return;
    }
    if(tex.fmt_ == TF_RGB8) {
        for(uint32_t& p : pixels_)
            p |= 0xff000000u;
    }
    copy_valid_ = true;
}

void TextureLock::invalidate()
{
    copy_valid_ = false;
    std::vector<uint32_t>().swap(pixels_);
}
