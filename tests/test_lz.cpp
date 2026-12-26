#include "doctest/doctest.h"

#include "lz.h"

#include "test_utils.h"

#include <vector>

namespace {

std::vector<unsigned char> roundtrip(std::vector<unsigned char> src)
{
    // zlib's worst case expansion is tiny, leave plenty of room
    std::vector<unsigned char> compressed(src.size() * 2 + 1024);
    const size_t compressed_size = LZCompress(compressed.data(), src.data(), src.size());
    REQUIRE(compressed_size > 0);
    REQUIRE(compressed_size <= compressed.size());

    std::vector<unsigned char> decompressed(src.size() + 1024);
    const size_t decompressed_size = LZDecomp(decompressed.data(), compressed.data(), compressed_size);
    decompressed.resize(decompressed_size);
    return decompressed;
}

} // namespace

TEST_CASE("LZ: random data round-trips")
{
    // sizes around the 16 KiB internal chunk size are the interesting ones
    const size_t sizes[] = { 1, 7, 1000, 16383, 16384, 16385, 32768, 100000 };
    for (size_t size : sizes) {
        CAPTURE(size);
        const std::vector<unsigned char> src = test_utils::random_bytes(size, (uint32_t)size);
        CHECK(roundtrip(src) == src);
    }
}

TEST_CASE("LZ: compressible data shrinks and round-trips")
{
    std::vector<unsigned char> src(200000);
    for (size_t i = 0; i < src.size(); ++i)
        src[i] = (unsigned char)("MechCommander"[i % 13]);

    std::vector<unsigned char> compressed(src.size() * 2 + 1024);
    const size_t compressed_size = LZCompress(compressed.data(), src.data(), src.size());
    CHECK(compressed_size > 0);
    CHECK(compressed_size < src.size() / 10);

    CHECK(roundtrip(src) == src);
}

TEST_CASE("LZ: decompression stops at the end of the destination")
{
    std::vector<unsigned char> src(50000, 'x');
    std::vector<unsigned char> compressed(src.size() * 2);
    const size_t compressed_size = LZCompress(compressed.data(), src.data(), src.size());

    std::vector<unsigned char> dest(src.size() + 1, 0xee);
    CHECK(LZDecomp(dest.data(), compressed.data(), compressed_size, src.size()) == src.size());
    CHECK(dest.back() == 0xee);

    dest.assign(src.size(), 0xee);
    CHECK(LZDecomp(dest.data(), compressed.data(), compressed_size, src.size() - 1) == 0);
    CHECK(dest.back() == 0xee);
}

TEST_CASE("LZ: cut off or damaged data is not taken for the whole")
{
    std::vector<uint8_t> src(5000);
    for (size_t i = 0; i < src.size(); ++i)
        src[i] = (uint8_t)(i * i / 7);
    std::vector<uint8_t> compressed(20000), dest(src.size());
    const size_t size = LZCompress(compressed.data(), src.data(), src.size());
    REQUIRE(size > 100);
    CHECK(LZDecomp(dest.data(), compressed.data(), size, dest.size()) == src.size());
    CHECK(LZDecomp(dest.data(), compressed.data(), size / 2, dest.size()) == 0);
    CHECK(LZDecomp(dest.data(), compressed.data(), 0, dest.size()) == 0);
    compressed[size / 2] ^= 0x55;
    CHECK(LZDecomp(dest.data(), compressed.data(), size, dest.size()) == 0);
}
