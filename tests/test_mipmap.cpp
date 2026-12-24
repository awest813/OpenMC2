#include "doctest/doctest.h"
#include "utils/mipmap.h"

typedef std::vector<uint8_t> Bytes;

TEST_CASE("Mipmaps: number of levels")
{
    CHECK(mipmap::num_levels(1, 1) == 1);
    CHECK(mipmap::num_levels(256, 256) == 9);
    CHECK(mipmap::num_levels(256, 16) == 9);
    CHECK(mipmap::num_levels(5, 3) == 3);
}

TEST_CASE("Mipmaps: transparent texels don't change the colour")
{
    const Bytes src = { 200, 100, 50, 255,  0, 0, 0, 0,  200, 100, 50, 255,  0, 0, 0, 0 };
    CHECK(mipmap::downsample(src.data(), 2, 2, false) == Bytes{ 200, 100, 50, 128 });
    // alpha is not used
    CHECK(mipmap::downsample(src.data(), 2, 2, true) == Bytes{ 100, 50, 25, 255 });
    // all of it transparent
    const Bytes clear = { 10, 20, 30, 0,  30, 40, 50, 0 };
    CHECK(mipmap::downsample(clear.data(), 2, 1, false) == Bytes{ 20, 30, 40, 0 });
}

TEST_CASE("Mipmaps: a plain colour stays the same at any size")
{
    for (int w = 1; w < 8; ++w) {
        for (int h = 1; h < 8; ++h) {
            Bytes level;
            for (int i = 0; i < w * h; ++i)
                level.insert(level.end(), { 12, 34, 56, 78 });
            const Bytes next = mipmap::downsample(level.data(), w, h, false);
            REQUIRE(next.size() == (size_t)((w > 1 ? w / 2 : 1) * (h > 1 ? h / 2 : 1) * 4));
            for (size_t i = 0; i < next.size(); i += 4)
                CHECK(Bytes(next.begin() + i, next.begin() + i + 4) == Bytes{ 12, 34, 56, 78 });
        }
    }
}
