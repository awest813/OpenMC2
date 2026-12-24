#ifndef MIPMAP_H
#define MIPMAP_H

#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace mipmap {

// Number of levels of a full mipmap chain, the image itself included
int num_levels(int w, int h);

// Halves a 4 channel, 8 bit image (alpha last) in both directions. Colours are weighted by their alpha, so
// that the (invisible) colour of transparent texels does not bleed into the edges of what is visible.
// With opaque set alpha is ignored and written as 255.
std::vector<uint8_t> downsample(const uint8_t* src, int w, int h, bool opaque);

} // namespace mipmap

#endif // MIPMAP_H
