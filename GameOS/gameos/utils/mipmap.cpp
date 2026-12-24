#include "utils/mipmap.h"

namespace mipmap {

int num_levels(int w, int h)
{
    int n = 1;
    for (int s = w > h ? w : h; s > 1; s >>= 1)
        ++n;
    return n;
}

std::vector<uint8_t> downsample(const uint8_t* src, int w, int h, bool opaque)
{
    const int dw = w > 1 ? w / 2 : 1;
    const int dh = h > 1 ? h / 2 : 1;
    std::vector<uint8_t> dst((size_t)dw * dh * 4);

    for (int y = 0; y < dh; ++y) {
        for (int x = 0; x < dw; ++x) {
            // odd sizes: the last destination texel also covers the leftover row or column
            const int x0 = w > 1 ? x * 2 : 0, x1 = (x == dw - 1) ? w : x0 + 2;
            const int y0 = h > 1 ? y * 2 : 0, y1 = (y == dh - 1) ? h : y0 + 2;

            uint32_t plain[3] = { 0, 0, 0 }, weighted[3] = { 0, 0, 0 };
            uint32_t alpha = 0, n = 0;
            for (int sy = y0; sy < y1; ++sy) {
                for (int sx = x0; sx < x1; ++sx) {
                    const uint8_t* p = src + ((size_t)sy * w + sx) * 4;
                    const uint32_t a = opaque ? 255 : p[3];
                    for (int c = 0; c < 3; ++c) {
                        plain[c] += p[c];
                        weighted[c] += p[c] * a;
                    }
                    alpha += a;
                    ++n;
                }
            }

            uint8_t* d = &dst[((size_t)y * dw + x) * 4];
            for (int c = 0; c < 3; ++c)
                d[c] = (uint8_t)(alpha ? (weighted[c] + alpha / 2) / alpha : (plain[c] + n / 2) / n);
            d[3] = (uint8_t)((alpha + n / 2) / n);
        }
    }
    return dst;
}

} // namespace mipmap
