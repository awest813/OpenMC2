#include<inttypes.h>
#include <stdio.h>
// errno + strerror
#include <errno.h>
#include <string.h>

#include "gameos.hpp"
#include "gos_font.h"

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


