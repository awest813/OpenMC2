#include "doctest/doctest.h"
#include "gameos.hpp"
#include "mclib.h"
#include "csvfile.h"
#include "ffile.h"
#include "inifile.h"
#include "packet.h"
#include "tgainfo.h"
#include "utils/Image.h"

#include "test_utils.h"

#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <random>
#include <string>
#include <vector>

// The readers get files with random damage. Nothing is checked about what they read, only that they come to an end
// and touch no memory which isn't theirs, which the address sanitizer notices. MC2_FUZZ sets the number of rounds.

namespace {

typedef std::vector<uint8_t> Bytes;

Bytes bytes(const std::string& s) { return Bytes(s.begin(), s.end()); }

void write_file(const char* path, const Bytes& data)
{
    std::ofstream f(path, std::ios::binary);
    f.write((const char*)data.data(), data.size());
}

Bytes read_file(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

void damage(Bytes& data, std::mt19937& rng, const std::string& interesting)
{
    static const uint8_t values[] = { 0, 1, 0x7f, 0x80, 0xff, 0xfe };
    for (int changes = 1 + rng() % 6; changes > 0 && !data.empty(); --changes) {
        // mostly near the start, where the headers are
        const size_t at = rng() % 2 ? rng() % data.size() : rng() % std::min<size_t>(data.size(), 64);
        switch (rng() % 7) {
            case 0: data[at] = (uint8_t)rng(); break;
            case 1: data[at] = values[rng() % 6]; break;
            case 2: data[at] ^= 1 << rng() % 8; break;
            case 3: data.resize(at); break;
            case 4: data.erase(data.begin() + at, data.begin() + std::min(data.size(), at + 1 + rng() % 20)); break;
            case 5: data.insert(data.begin() + at, 1 + rng() % (rng() % 8 ? 40 : 5000), data[at]); break;
            case 6: data[at] = interesting[rng() % interesting.size()]; break;
        }
    }
}

void fuzz(const Bytes& sample, const char* path, const char* interesting, const std::function<void()>& read)
{
    const char* env = getenv("MC2_FUZZ");
    const int rounds = env ? atoi(env) : 400;
    const char* seed = getenv("MC2_FUZZ_SEED");
    std::mt19937 rng(seed ? atoi(seed) : 1);
#ifndef _WIN32
    // STOP and gosASSERT enter the debugger in debug builds. In release builds the program goes on, so do it here too
    void (*old_handler)(int) = signal(SIGTRAP, SIG_IGN);
#endif
    for (int i = 0; i < rounds; ++i) {
        Bytes data = sample;
        if (i > 0) // once as it is
            damage(data, rng, interesting);
        write_file(path, data);
        read();
    }
#ifndef _WIN32
    signal(SIGTRAP, old_handler);
#endif
    CHECK(rounds > 0);
}

// 24 or 32 bit, without or with compression. Every row is a run and some single pixels
Bytes tga(int type, int size, int depth)
{
    Bytes b = { 0, 0, (uint8_t)type, 0, 0, 0, 0, 0, 0, 0, 0, 0, (uint8_t)size, 0, (uint8_t)size, 0, (uint8_t)depth, 0 };
    for (int y = 0; y < size; ++y) {
        const int run = type == 10 ? size / 2 : 0;
        if (run) {
            b.push_back((uint8_t)(0x80 | (run - 1)));
            for (int c = 0; c < depth / 8; ++c)
                b.push_back((uint8_t)(y * 10 + c));
            b.push_back((uint8_t)(size - run - 1));
        }
        for (int x = run; x < size; ++x)
            for (int c = 0; c < depth / 8; ++c)
                b.push_back((uint8_t)(x * 20 + y + c));
    }
    return b;
}

} // namespace

TEST_CASE("Damaged files: FitIniFile")
{
    const std::string text = "FITini\r\n[Main]\r\nl Number = 0x1f\r\nf Speed = 1.5 // comment\r\nb Flag = TRUE\r\nst Name = \"some text\"\r\n"
            "st Long = \"first\r\nsecond\"\r\n\r\n[Arrays]\r\nl[3] Longs = 1,2,\r\n3\r\nf[2] Floats = 1.0, 2.0\r\n"
            "uc[2] Bytes = 1,2\r\n[Last]\r\nc Small = 3\r\nul Big = 4000000000\r\nFITend\r\n";
    fuzz(bytes(text), "damaged.fit", "[]=\"\r\n,/x", []() {
        FitIniFile file;
        if (file.open("damaged.fit") != NO_ERR)
            return;
        for (const char* block : { "Main", "Arrays", "Last" }) {
            if (file.seekBlock(block) != NO_ERR)
                continue;
            long l, longs[3]; float f, floats[2]; bool b; char c, s[8], t[100]; DWORD d; unsigned char uc[2]; int i;
            file.readIdLong("Number", l);
            file.readIdInt("Number", i);
            file.readIdFloat("Speed", f);
            file.readIdBoolean("Flag", b);
            file.readIdString("Name", s, sizeof(s));
            file.readIdString("Long", t, sizeof(t));
            file.getIdStringLength("Name");
            file.readIdLongArray("Longs", longs, 3);
            file.readIdFloatArray("Floats", floats, 2);
            file.readIdUCharArray("Bytes", uc, 2);
            file.getIdLongArrayElements("Longs");
            file.readIdChar("Small", c);
            file.readIdULong("Big", d);
        }
    });
}

TEST_CASE("Damaged files: CSVFile")
{
    fuzz(bytes("Name,Type,Value,\r\nLaser,1,2.5,\r\n\r\n/none,,TRUE,\r\nLast,0x10,,\r\n"), "damaged.csv", ",\r\n/\"", []() {
        CSVFile file;
        if (file.open("damaged.csv") != NO_ERR)
            return;
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                long l; float f; bool b; char s[8];
                file.readLong(row, col, l);
                file.readFloat(row, col, f);
                file.readBoolean(row, col, b);
                file.readString(row, col, s, sizeof(s) - 1);
            }
        }
    });
}

TEST_CASE("Damaged files: PacketFile")
{
    {
        PacketFile out;
        REQUIRE(out.create("sample.pak") == NO_ERR);
        out.reserve(4);
        std::vector<uint8_t> data(600);
        for (size_t i = 0; i < data.size(); ++i)
            data[i] = (uint8_t)(i / 7);
        out.writePacket(0, data.data(), 600, STORAGE_TYPE_LZD);
        out.writePacket(1, data.data(), 100, STORAGE_TYPE_RAW);
        out.writePacket(2, data.data(), 300, STORAGE_TYPE_ZLIB);
        out.close();
    }
    fuzz(read_file("sample.pak"), "damaged.pak", "\x01\x02\x04\x08\x20", []() {
        PacketFile file;
        if (file.open("damaged.pak") != NO_ERR)
            return;
        for (long i = 0; i < 5; ++i) {
            if (file.seekPacket(i) != NO_ERR)
                continue;
            const long size = file.getPacketSize();
            if (size <= 0 || size > 1 << 24)
                continue;
            std::vector<uint8_t> packet(size);
            file.readPacket(i, packet.data());

            // a file in the packet, like the terrain and the missions have
            if (file.seekPacket(i) == NO_ERR) {
                FitIniFile inner;
                inner.open(&file, size);
            }
        }
    });
}

TEST_CASE("Damaged files: FastFile")
{
    for (bool compressed : { false, true }) {
        {
            FastFile out;
            REQUIRE(out.create("sample.fst", compressed) == NO_ERR);
            out.reserve(2);
            std::vector<char> data(500, 'x');
            out.writeFast("data/one.txt", data.data(), 500);
            out.writeFast("data/two.txt", data.data(), 20);
            out.close();
        }
        fuzz(read_file("sample.fst"), "damaged.fst", "\x01\x02\x04\x08\x20", []() {
            FastFile file;
            if (file.open("damaged.fst") != NO_ERR)
                return;
            for (const char* name : { "data/one.txt", "data/two.txt" }) {
                const long handle = file.openFast(elfHash(name), name);
                if (handle < 0)
                    continue;
                const long size = file.sizeFast(handle);
                if (size > 0 && size < 1 << 24) {
                    std::vector<char> data(size);
                    file.readFast(handle, data.data(), size);
                }
                file.closeFast(handle);
            }
        });
    }
}

TEST_CASE("Damaged files: TGA")
{
    for (int depth : { 24, 32 }) {
        for (int type : { 2, 10 }) {
            fuzz(tga(type, 8, depth), "damaged.tga", "\x02\x0a\x18\x20\x08\x10", []() {
                Image image;
                image.loadFromFile("damaged.tga");

                File file;
                REQUIRE(file.open("damaged.tga") == NO_ERR);
                std::vector<uint8_t> pixels(8 * 8 * 4);
                loadTGATexture(&file, pixels.data(), 8, 8);
                loadTGAMask(&file, pixels.data(), 8, 8);
            });
        }
    }
}

TEST_CASE("TGA: compressed images are the same as uncompressed ones")
{
    for (int depth : { 24, 32 }) {
        CAPTURE(depth);
        // the same picture in both ways. The compressed one is a single stream, where packets go on in the next row
        const int size = 8, channels = depth / 8;
        Bytes plain = tga(2, size, depth), packed(plain.begin(), plain.begin() + 18);
        packed[2] = 10;
        for (int i = 0; i < size * size; ++i) // 11 equal ones, then 5 different
            for (int c = 0; c < channels; ++c)
                plain[18 + i * channels + c] = (uint8_t)(i % 16 < 11 ? i / 16 * 30 + c : i * 3 + c);
        for (int i = 0; i < size * size; i += 16) {
            const uint8_t* p = &plain[18 + i * channels];
            packed.push_back(0x80 | 10);
            packed.insert(packed.end(), p, p + channels);
            packed.push_back(4);
            packed.insert(packed.end(), p + 11 * channels, p + 16 * channels);
        }

        Image a, b;
        REQUIRE(a.loadTGA(plain.data(), plain.size()));
        REQUIRE(b.loadTGA(packed.data(), packed.size()));
        CHECK(a.getWidth() == b.getWidth());
        CHECK(a.getFormat() == b.getFormat());
        CHECK(memcmp(a.getPixels(), b.getPixels(), size * size * channels) == 0);
        // the first row of the file is the lowest one, and blue comes first
        CHECK(a.getPixels()[(size - 1) * size * channels] == plain[18 + 2]);

        // terrain textures have a reader of their own. With a description in front of the pixels
        std::vector<uint8_t> x(size * size * 4, 1), y(size * size * 4, 2);
        packed[0] = 3;
        packed.insert(packed.begin() + 18, { 'a', 'b', 'c' });
        write_file("plain.tga", plain);
        write_file("packed.tga", packed);
        File f, g;
        REQUIRE(f.open("plain.tga") == NO_ERR);
        REQUIRE(g.open("packed.tga") == NO_ERR);
        loadTGATexture(&f, x.data(), size, size);
        loadTGATexture(&g, y.data(), size, size);
        CHECK(x == y);
    }
}
