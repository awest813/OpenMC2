#include<inttypes.h>
#include <stdio.h>
// errno + strerror
#include <errno.h>
#include <string.h>

#include "gameos.hpp"
#include "gos_font.h"
#include "utils/program_files.h"

bool gos_load_glyphs(const char* glyphFile, gosGlyphInfo& gi)
{
    FILE* glyph_info = fopen(glyphFile, "rb");
    if(!glyph_info) {
        int last_err = errno;
        SPEW(("fopen: %s\n", strerror(last_err)));
        return false;
    }

    bool ok = fread(&gi.num_glyphs_, sizeof(gi.num_glyphs_), 1, glyph_info) == 1
        && fread(&gi.start_glyph_, sizeof(gi.start_glyph_), 1, glyph_info) == 1
        && fread(&gi.max_advance_, sizeof(gi.max_advance_), 1, glyph_info) == 1
        && fread(&gi.font_ascent_, sizeof(gi.font_ascent_), 1, glyph_info) == 1
        && fread(&gi.font_line_skip_, sizeof(gi.font_line_skip_), 1, glyph_info) == 1;

    // the glyphs have to be in the file, check before trusting the count
    if(ok) {
        const long pos = ftell(glyph_info);
        fseek(glyph_info, 0, SEEK_END);
        const long left = ftell(glyph_info) - pos;
        fseek(glyph_info, pos, SEEK_SET);
        ok = left >= 0 && (size_t)gi.num_glyphs_ <= (size_t)left / sizeof(gosGlyphMetrics);
    }

    if(ok) {
        gi.glyphs_ = new gosGlyphMetrics[gi.num_glyphs_];
        ok = fread(gi.glyphs_, sizeof(gosGlyphMetrics), gi.num_glyphs_, glyph_info) == (size_t)gi.num_glyphs_;
        if(!ok) {
            delete[] gi.glyphs_;
            gi.glyphs_ = NULL;
        }
    }

    fclose(glyph_info);

    return ok;
}

namespace {

// Reads little endian values, the structs in font3d.hpp have Windows' sizes
class D3FReader {
public:
    D3FReader(const uint8_t* data, size_t size):data_(data), left_(size), ok_(true) {}

    const uint8_t* bytes(size_t n) {
        if(!ok_ || n > left_) {
            ok_ = false;
            return NULL;
        }
        const uint8_t* p = data_;
        data_ += n;
        left_ -= n;
        return p;
    }
    uint32_t u32() {
        const uint8_t* p = bytes(4);
        return p ? p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24 : 0;
    }
    bool ok() const { return ok_; }

private:
    const uint8_t* data_;
    size_t left_;
    bool ok_;
};

struct D3FChar {
    uint32_t x, y, w;
    int32_t before, after; // space, may be negative
};

const uint32_t D3F_MAX_SIZE = 4096;
const uint32_t D3F_CHARS = 256;

// Characters which are not in the picture are left blank, the others can still be used
void makeD3FGlyphs(const D3FChar* chars, uint32_t font_height, const gosFontImage& image, gosGlyphInfo& gi)
{
    gi.num_glyphs_ = D3F_CHARS;
    gi.start_glyph_ = 0;
    gi.font_ascent_ = font_height;
    gi.font_line_skip_ = font_height;
    gi.max_advance_ = 0;
    gi.glyphs_ = new gosGlyphMetrics[D3F_CHARS];
    for(uint32_t c = 0; c < D3F_CHARS; ++c) {
        const D3FChar& ch = chars[c];
        gosGlyphMetrics& g = gi.glyphs_[c];
        memset(&g, 0, sizeof(g));
        g.valid = 1;
        g.maxy = g.miny = (int32_t)font_height;
        if(ch.w > image.width_ || ch.x > image.width_ - ch.w || ch.y >= image.height_
            || ch.before < -1024 || ch.before > 1024 || ch.after < -1024 || ch.after > 1024)
            continue;
        const uint32_t rows = image.height_ - ch.y < font_height ? image.height_ - ch.y : font_height;
        g.minx = ch.before;
        g.maxx = ch.before + (int32_t)ch.w;
        g.miny = (int32_t)(font_height - rows);
        g.advance = ch.before + (int32_t)ch.w + ch.after;
        g.u = ch.x - (uint32_t)ch.before; // the text drawing adds minx, wrapping around is fine
        g.v = ch.y;
        if(g.advance > (int32_t)gi.max_advance_)
            gi.max_advance_ = g.advance;
    }
}

// D3DFontData, the signature is read already
bool parseD3FOld(D3FReader& in, gosGlyphInfo& gi, gosFontImage& image)
{
    image.width_ = in.u32();
    const uint32_t font_height = in.u32();
    image.height_ = in.u32();

    D3FChar chars[D3F_CHARS];
    for(D3FChar& c : chars) c.x = in.u32();
    for(D3FChar& c : chars) c.y = in.u32();
    for(D3FChar& c : chars) c.w = in.u32();
    for(D3FChar& c : chars) c.before = (int32_t)in.u32();
    for(D3FChar& c : chars) c.after = (int32_t)in.u32();
    if(!in.ok() || image.width_ > D3F_MAX_SIZE || image.height_ > D3F_MAX_SIZE)
        return false;

    const size_t count = (size_t)image.width_ * image.height_;
    const uint8_t* pixels = in.bytes(count);
    if(!pixels || !count || !font_height || font_height > D3F_MAX_SIZE)
        return false;
    image.pixels_.assign(pixels, pixels + count);
    makeD3FGlyphs(chars, font_height, image, gi);
    return true;
}

// D3DFontData1 and its D3DFontTextures, which are put below each other
bool parseD3FNew(D3FReader& in, gosGlyphInfo& gi, gosFontImage& image)
{
    in.bytes(64 + 4 + 1 + 4); // name, size, italic, weight
    const uint32_t num_textures = in.u32();
    const uint32_t font_height = in.u32();
    const uint8_t* texture = in.bytes(D3F_CHARS);
    const uint8_t* x = in.bytes(D3F_CHARS);
    const uint8_t* y = in.bytes(D3F_CHARS);
    const uint8_t* w = in.bytes(D3F_CHARS);
    const uint8_t* before = in.bytes(D3F_CHARS);
    const uint8_t* after = in.bytes(D3F_CHARS);
    if(!in.ok() || num_textures < 1 || num_textures > 8 || !font_height || font_height > D3F_MAX_SIZE)
        return false;

    uint32_t top[8], size[8];
    const uint8_t* pixels[8];
    image.width_ = image.height_ = 0;
    for(uint32_t t = 0; t < num_textures; ++t) {
        size[t] = in.u32();
        if(!in.ok() || !size[t] || size[t] > D3F_MAX_SIZE)
            return false;
        pixels[t] = in.bytes((size_t)size[t] * size[t]);
        if(!pixels[t])
            return false;
        top[t] = image.height_;
        image.height_ += size[t];
        if(size[t] > image.width_)
            image.width_ = size[t];
    }
    image.pixels_.assign((size_t)image.width_ * image.height_, 0);
    for(uint32_t t = 0; t < num_textures; ++t)
        for(uint32_t row = 0; row < size[t]; ++row)
            memcpy(&image.pixels_[(size_t)(top[t] + row) * image.width_], pixels[t] + (size_t)row * size[t], size[t]);

    D3FChar chars[D3F_CHARS];
    for(uint32_t c = 0; c < D3F_CHARS; ++c) {
        const uint32_t t = texture[c];
        const bool usable = t < num_textures && x[c] + w[c] <= (int)size[t] && y[c] < size[t];
        chars[c].x = x[c];
        chars[c].y = usable ? top[t] + y[c] : D3F_MAX_SIZE * 8;
        chars[c].w = w[c];
        chars[c].before = (int8_t)before[c];
        chars[c].after = (int8_t)after[c];
    }
    makeD3FGlyphs(chars, font_height, image, gi);
    return true;
}

} // namespace

bool gos_parse_d3f(const uint8_t* data, size_t size, gosGlyphInfo& gi, gosFontImage& image)
{
    D3FReader in(data, size);
    switch(in.u32()) {
        case 0x46443344: return parseD3FOld(in, gi, image); // "D3DF"
        case 0x34463344: return parseD3FNew(in, gi, image); // "D3F4"
    }
    return false;
}

bool gos_load_d3f(const char* fileName, gosGlyphInfo& gi, gosFontImage& image)
{
    // the retail game's files are called AgencyFB11.d3f and the like
    FILE* f = fopen(program_files::find_ignoring_case(fileName).c_str(), "rb");
    if(!f)
        return false;
    std::vector<uint8_t> data;
    uint8_t buffer[16384];
    size_t n;
    while((n = fread(buffer, 1, sizeof(buffer), f)) > 0 && data.size() < 256u * 1024 * 1024)
        data.insert(data.end(), buffer, buffer + n);
    fclose(f);
    return gos_parse_d3f(data.data(), data.size(), gi, image);
}


