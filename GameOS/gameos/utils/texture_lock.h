#pragma once

#include <stdint.h>
#include <vector>
#include "utils/gl_utils.h"

// CPU access to the pixels of a 2D texture as BGRA8, whatever its own format is.
//
// Reading a texture back makes the CPU wait for the GPU. The game locks some textures over and over
// (e.g. the mech icons when damage changes), so from the second lock on a copy of the pixels is kept
// and only the first two locks read back. Textures that are locked once don't pay for a copy.
class TextureLock {
    public:
        // width * height pixels, valid until unlock()
        uint32_t* lock(const Texture& tex, bool read_only);
        // uploads the pixels, unless the lock was read only
        void unlock(const Texture& tex);
        // must be called when the texture is changed in any other way
        void invalidate();

        bool has_copy() const { return copy_valid_; }

    private:
        std::vector<uint32_t> pixels_;
        bool copy_valid_ = false;
        bool read_only_ = false;
        int num_locks_ = 0;
};
