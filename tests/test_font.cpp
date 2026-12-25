#include "doctest/doctest.h"
#include "gos_font.h"
#include "utils/program_files.h"

#include <stdio.h>
#include <string>

typedef std::vector<uint8_t> Bytes;

namespace {

void put32(Bytes& b, uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        b.push_back((uint8_t)(v >> (8 * i)));
}

struct Char { uint32_t texture, x, y, w; int before, after; };

// both versions of the format; only 'A' and the space are in the font
Bytes make_v1(uint32_t width, uint32_t height, uint32_t font_height, const Char& a, const Char& space)
{
    Bytes b;
    put32(b, 0x46443344);
    put32(b, width);
    put32(b, font_height);
    put32(b, height);
    for (int field = 0; field < 5; ++field) {
        for (int c = 0; c < 256; ++c) {
            const Char ch = c == 'A' ? a : c == ' ' ? space : Char();
            const uint32_t v[] = { ch.x, ch.y, ch.w, (uint32_t)ch.before, (uint32_t)ch.after };
            put32(b, v[field]);
        }
    }
    for (uint32_t i = 0; i < width * height; ++i)
        b.push_back((uint8_t)i);
    return b;
}

Bytes make_v4(const std::vector<uint32_t>& sizes, uint32_t font_height, const Char& a, const Char& space)
{
    Bytes b;
    put32(b, 0x34463344);
    b.insert(b.end(), 64, 'x');
    put32(b, 11);
    b.push_back(1);
    put32(b, 400);
    put32(b, (uint32_t)sizes.size());
    put32(b, font_height);
    for (int field = 0; field < 6; ++field) {
        for (int c = 0; c < 256; ++c) {
            const Char ch = c == 'A' ? a : c == ' ' ? space : Char();
            const uint32_t v[] = { ch.texture, ch.x, ch.y, ch.w, (uint32_t)ch.before, (uint32_t)ch.after };
            b.push_back((uint8_t)v[field]);
        }
    }
    for (size_t t = 0; t < sizes.size(); ++t) {
        put32(b, sizes[t]);
        b.insert(b.end(), (size_t)sizes[t] * sizes[t], (uint8_t)(t + 1));
    }
    return b;
}

struct Font {
    gosGlyphInfo gi;
    gosFontImage image;
    bool ok;
    explicit Font(const Bytes& b) { ok = gos_parse_d3f(b.data(), b.size(), gi, image); }
    ~Font() { delete[] gi.glyphs_; }
};

const Char A = { 1, 20, 4, 6, -1, 2 };
const Char SPACE = { 0, 0, 0, 0, 3, 1 };

} // namespace

TEST_CASE("Fonts: .d3f, old version")
{
    Font f(make_v1(64, 32, 12, A, SPACE));
    REQUIRE(f.ok);
    CHECK(f.image.width_ == 64);
    CHECK(f.image.height_ == 32);
    CHECK(f.image.pixels_[70] == 70);
    CHECK(f.gi.num_glyphs_ == 256);
    CHECK(f.gi.font_line_skip_ == 12);
    CHECK(f.gi.max_advance_ == 7);
    const gosGlyphMetrics& g = f.gi.glyphs_['A'];
    CHECK(g.advance == 7);
    CHECK(g.minx == -1);
    CHECK(g.maxx == 5);
    CHECK(g.maxy - g.miny == 12);
    CHECK((uint32_t)(g.u + g.minx) == 20); // that is how the text drawing reads it
    CHECK(g.v == 4);
    CHECK(f.gi.glyphs_[' '].advance == 4);
    CHECK(f.gi.glyphs_['B'].advance == 0);
}

TEST_CASE("Fonts: .d3f, new version with several textures")
{
    Font f(make_v4({ 64, 32 }, 12, A, SPACE));
    REQUIRE(f.ok);
    CHECK(f.image.width_ == 64);
    CHECK(f.image.height_ == 96);
    const gosGlyphMetrics& g = f.gi.glyphs_['A'];
    CHECK(g.advance == 7);
    CHECK(g.v == 64 + 4);
    CHECK(f.image.pixels_[0] == 1);
    CHECK(f.image.pixels_[64 * 64 + 31] == 2);
    CHECK(f.image.pixels_[64 * 64 + 32] == 0); // the second one is smaller
    CHECK(f.gi.glyphs_[' '].advance == 4);
}

TEST_CASE("Fonts: damaged .d3f files")
{
    for (const Bytes& whole : { make_v1(16, 16, 12, SPACE, SPACE), make_v4({ 16, 16 }, 12, SPACE, SPACE) }) {
        CHECK(Font(whole).ok);
        for (size_t size = 0; size < whole.size(); size += size < 300 ? 1 : 97)
            CHECK(!Font(Bytes(whole.begin(), whole.begin() + size)).ok);
        Bytes other = whole;
        other[0] = 'x';
        CHECK(!Font(other).ok);
    }
    // sizes that overflow, or no picture at all
    Bytes huge = make_v1(16, 16, 12, A, SPACE);
    for (int i = 4; i < 8; ++i) huge[i] = huge[i + 8] = 0xff;
    CHECK(!Font(huge).ok);
    CHECK(!Font(make_v1(0, 16, 12, A, SPACE)).ok);
    CHECK(!Font(make_v1(16, 16, 0, A, SPACE)).ok);
    CHECK(!Font(make_v4({}, 12, A, SPACE)).ok);

    // single characters outside of the picture are blank
    for (const Char& bad : { Char{ 0, 60, 0, 6, 0, 0 }, Char{ 0, 0, 200, 6, 0, 0 }, Char{ 7, 0, 0, 6, 0, 0 } }) {
        Font f(make_v4({ 64 }, 12, bad, SPACE));
        REQUIRE(f.ok);
        CHECK(f.gi.glyphs_['A'].maxx == 0);
        CHECK(f.gi.glyphs_['A'].advance == 0);
        CHECK(f.gi.glyphs_[' '].advance == 4);
    }
    Font low(make_v1(64, 32, 12, Char{ 0, 0, 25, 6, 0, 0 }, SPACE));
    REQUIRE(low.ok);
    CHECK(low.gi.glyphs_['A'].maxy - low.gi.glyphs_['A'].miny == 7);
}

TEST_CASE("Fonts: found whatever the case of the file name")
{
    const Bytes b = make_v1(64, 32, 12, A, SPACE);
    FILE* file = fopen("MC2_TestFont.D3F", "wb");
    REQUIRE(file);
    fwrite(b.data(), 1, b.size(), file);
    fclose(file);
    gosGlyphInfo gi;
    gosFontImage image;
    CHECK(gos_load_d3f("mc2_testfont.d3f", gi, image));
    delete[] gi.glyphs_;
#ifndef PLATFORM_WINDOWS
    CHECK(program_files::find_ignoring_case("./mc2_testfont.d3f") == "./MC2_TestFont.D3F");
#endif
    remove("MC2_TestFont.D3F");
    gosGlyphInfo none;
    CHECK(!gos_load_d3f("mc2_testfont.d3f", none, image));
    CHECK(program_files::find_ignoring_case("no/such/file") == "no/such/file");
}
