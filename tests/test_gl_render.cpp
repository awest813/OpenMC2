// Draws with the game's renderer and looks at the pixels. Needs a display, OpenGL 3.3 and the shaders
// directory, exits with 77 ("skipped" for CTest) when there is no such OpenGL.
#ifdef _WIN32
#define NOMINMAX // doctest uses std::min and std::max
#include <windows.h>
#endif
#include <GL/glew.h>
#include <SDL2/SDL.h>

#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include "gameos.hpp"
#include "gos_font.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <random>
#include <vector>

#undef main

extern void gos_DestroyRenderer();
extern void gos_RendererBeginFrame();
extern void gos_RendererEndFrame();
extern void gos_RendererHandleEvents();
extern bool g_disable_quads; // the main loop turns it off

namespace {

const int W = 320, H = 240;

std::vector<uint32_t> render(const std::function<void()>& draw)
{
    glViewport(0, 0, Environment.drawableWidth, Environment.drawableHeight);
    glDepthMask(GL_TRUE);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gos_RendererBeginFrame();
    draw();
    gos_RendererEndFrame();

    std::vector<uint32_t> pixels((size_t)W * H);
    glReadPixels(0, 0, W, H, GL_BGRA, GL_UNSIGNED_BYTE, pixels.data());
    CHECK(glGetError() == GL_NO_ERROR);
    return pixels;
}

gos_VERTEX vertex(float x, float y, float z, float u, float v, DWORD color)
{
    gos_VERTEX r;
    memset(&r, 0, sizeof(r));
    r.x = x; r.y = y; r.z = z; r.rhw = 1.0f; r.u = u; r.v = v;
    r.argb = color;
    r.frgb = 0xff000000;
    return r;
}

DWORD make_texture(int size, DWORD hints, const std::function<DWORD(int, int)>& pixel)
{
    const DWORD t = gos_NewEmptyTexture(gos_Texture_Alpha, "test", size, hints);
    TEXTUREPTR p;
    gos_LockTexture(t, 0, 0, &p);
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            p.pTexture[y * p.Pitch + x] = pixel(x, y);
    gos_UnLockTexture(t);
    return t;
}

void default_states()
{
    gos_SetRenderState(gos_State_Texture, 0);
    gos_SetRenderState(gos_State_AlphaMode, gos_Alpha_OneZero);
    gos_SetRenderState(gos_State_AlphaTest, 0);
    gos_SetRenderState(gos_State_ZCompare, 0);
    gos_SetRenderState(gos_State_ZWrite, 0);
    gos_SetRenderState(gos_State_Culling, gos_Cull_None);
    gos_SetRenderState(gos_State_Filter, gos_FilterNone);
}

// overlapping primitives of all kinds; states change now and then
void random_scene(unsigned seed, const std::vector<DWORD>& textures)
{
    std::mt19937 rnd(seed);
    auto below = [&](unsigned n) { return (int)(rnd() % n); };
    auto v = [&]() { return vertex((float)below(W), (float)below(H), below(100) / 100.0f, below(300) / 100.0f, below(300) / 100.0f, (DWORD)rnd()); };

    default_states();
    for (int i = 0; i < 600; ++i) {
        if (below(8) == 0) {
            const DWORD alpha_modes[] = { gos_Alpha_OneZero, gos_Alpha_OneOne, gos_Alpha_AlphaInvAlpha, gos_Alpha_OneInvAlpha, gos_Alpha_AlphaOne };
            switch (below(6)) {
                case 0: gos_SetRenderState(gos_State_Texture, textures[below((unsigned)textures.size())]); break;
                case 1: gos_SetRenderState(gos_State_AlphaMode, alpha_modes[below(5)]); break;
                case 2: gos_SetRenderState(gos_State_AlphaTest, below(2)); break;
                case 3: gos_SetRenderState(gos_State_ZCompare, below(3)); break;
                case 4: gos_SetRenderState(gos_State_ZWrite, below(2)); break;
                case 5: gos_SetRenderState(gos_State_Filter, below(2) ? gos_FilterNone : gos_FilterBiLinear); break;
            }
        }
        // a texture that was already used in this frame changes
        if (below(50) == 0 && textures.back()) {
            TEXTUREPTR p;
            gos_LockTexture(textures.back(), 0, 0, &p);
            p.pTexture[below(16) * p.Pitch + below(16)] = (DWORD)rnd();
            gos_UnLockTexture(textures.back());
        }
        gos_VERTEX vs[8];
        for (gos_VERTEX& x : vs)
            x = v();
        WORD indices[] = { 0, 1, 2, 2, 1, 3, 4, 5, 6 };
        switch (below(5)) {
            case 0: gos_DrawQuads(vs, 4 * (1 + below(2))); break;
            case 1: gos_DrawTriangles(vs, 3 * (1 + below(2))); break;
            case 2: gos_RenderIndexedArray(vs, 7, indices, 9); break;
            case 3: gos_DrawLines(vs, 2 * (1 + below(4))); break;
            case 4: gos_DrawPoints(vs, 1 + below(8)); break;
        }
    }
}

} // namespace

TEST_CASE("Batching: the picture is the same")
{
    for (unsigned seed = 1; seed <= 10; ++seed) {
        CAPTURE(seed);
        std::vector<uint32_t> pixels[2];
        uint32_t calls[2], batches[2];
        for (int batching = 0; batching < 2; ++batching) {
            // new ones for each run, the scene changes them
            std::vector<DWORD> textures = { 0,
                make_texture(16, 0, [](int x, int y) { return (DWORD)((x ^ y) & 1 ? 0xffff8040 : 0x000000ff); }),
                make_texture(16, 0, [](int x, int y) { return (DWORD)(x * 0x0f0000 + y * 0x0f00 + ((x + y) * 8u << 24)); }) };
            gos_RendererSetBatching(batching == 1);
            pixels[batching] = render([&]() { random_scene(seed, textures); });
            gos_RendererGetDrawCallStats(&calls[batching], &batches[batching]);
            gos_DestroyTexture(textures[1]);
            gos_DestroyTexture(textures[2]);
        }
        size_t different = 0;
        for (size_t i = 0; i < pixels[0].size(); ++i)
            different += pixels[0][i] != pixels[1][i];
        CHECK(different == 0);
        CHECK(calls[0] == calls[1]);
        CHECK(batches[1] < batches[0]);
        size_t drawn = 0;
        for (uint32_t p : pixels[1])
            drawn += (p & 0xffffff) != 0;
        CHECK(drawn > (size_t)W * H / 4);
    }
}

TEST_CASE("Colours: the same with and without a texture")
{
    const DWORD white = make_texture(16, 0, [](int, int) { return (DWORD)0xffffffff; });
    for (DWORD color : { 0xffff0000u, 0xff00ff00u, 0xff0000ffu, 0xff123456u }) {
        for (DWORD texture : { (DWORD)0, white }) {
            CAPTURE(color);
            CAPTURE(texture);
            const std::vector<uint32_t> pixels = render([&]() {
                default_states();
                gos_SetRenderState(gos_State_Texture, texture);
                gos_VERTEX q[] = { vertex(0, 0, 0, 0, 0, color), vertex(20, 0, 0, 1, 0, color),
                                   vertex(20, 20, 0, 1, 1, color), vertex(0, 20, 0, 0, 1, color) };
                gos_DrawQuads(q, 4);
                gos_SetRenderState(gos_State_Texture, 0);
                gos_VERTEX l[] = { vertex(40, 30.5f, 0, 0, 0, color), vertex(80, 30.5f, 0, 0, 0, color) };
                gos_DrawLines(l, 2);
                gos_VERTEX p = vertex(100.5f, 50.5f, 0, 0, 0, color);
                gos_DrawPoints(&p, 1);
            });
            auto at = [&](int x, int y) { return pixels[(size_t)(H - 1 - y) * W + x] & 0xffffff; };
            CHECK(at(10, 10) == (color & 0xffffff));
            CHECK(at(60, 30) == (color & 0xffffff));
            CHECK(at(100, 50) == (color & 0xffffff));
        }
    }
    gos_DestroyTexture(white);
}

TEST_CASE("Colours: fog")
{
    const DWORD white = make_texture(16, 0, [](int, int) { return (DWORD)0xffffffff; });
    for (DWORD texture : { (DWORD)0, white }) {
        CAPTURE(texture);
        const std::vector<uint32_t> pixels = render([&]() {
            default_states();
            gos_SetRenderState(gos_State_Texture, texture);
            gos_SetRenderState(gos_State_Fog, 0x00c08040);
            gos_VERTEX q[] = { vertex(0, 0, 0, 0, 0, 0xffffffff), vertex(20, 0, 0, 1, 0, 0xffffffff),
                               vertex(20, 20, 0, 1, 1, 0xffffffff), vertex(0, 20, 0, 0, 1, 0xffffffff) };
            for (gos_VERTEX& v : q)
                v.frgb = 0; // nothing but fog
            gos_DrawQuads(q, 4);
            gos_SetRenderState(gos_State_Fog, 0);
        });
        CHECK((pixels[(size_t)(H - 1 - 10) * W + 10] & 0xffffff) == 0xc08040);
    }
    gos_DestroyTexture(white);
}

TEST_CASE("Colours: the specular colour is added when it is enabled, before the fog")
{
    const DWORD grey = make_texture(16, 0, [](int, int) { return (DWORD)0xff808080; });
    for (DWORD texture : { (DWORD)0, grey }) {
        for (int enabled = 0; enabled < 2; ++enabled) {
            for (DWORD fog : { (DWORD)0, (DWORD)0x00204060 }) {
                CAPTURE(texture);
                CAPTURE(enabled);
                CAPTURE(fog);
                const std::vector<uint32_t> pixels = render([&]() {
                    default_states();
                    gos_SetRenderState(gos_State_Texture, texture);
                    gos_SetRenderState(gos_State_Specular, enabled);
                    gos_SetRenderState(gos_State_Fog, (int)fog);
                    const DWORD color = texture ? 0xffffffff : 0xff808080;
                    gos_VERTEX q[] = { vertex(0, 0, 0, 0, 0, color), vertex(20, 0, 0, 1, 0, color),
                                       vertex(20, 20, 0, 1, 1, color), vertex(0, 20, 0, 0, 1, color) };
                    for (gos_VERTEX& v : q)
                        v.frgb = (fog ? 0x00000000 : 0xff000000) | 0x1020f0;
                    gos_DrawQuads(q, 4);
                    gos_SetRenderState(gos_State_Specular, 0);
                    gos_SetRenderState(gos_State_Fog, 0);
                });
                const uint32_t expected = fog ? fog : enabled ? 0x90a0ff : 0x808080;
                CHECK((pixels[(size_t)(H - 1 - 10) * W + 10] & 0xffffff) == expected);
            }
        }
    }
    gos_DestroyTexture(grey);
}

TEST_CASE("Buffers: destroyed ones are deleted in OpenGL as well")
{
    char data[256] = { 0 };
    HGOSBUFFER buffer = gos_CreateBuffer(gosBUFFER_TYPE::UNIFORM, gosBUFFER_USAGE::STATIC_DRAW, sizeof(data), 1, data);
    gos_BindBufferBase(buffer, 5);
    GLint name = 0;
    glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, 5, &name);
    REQUIRE(glIsBuffer((GLuint)name));
    gos_DestroyBuffer(buffer);
    CHECK(!glIsBuffer((GLuint)name));
}

namespace {

// All characters are boxes of 4x8 pixels, 5 apart; but 10 apart in the upper half. Unknown ones would be 30 wide
HGOSFONT3D make_font()
{
    SDL_Surface* surface = SDL_CreateRGBSurface(0, 64, 64, 24, 0xff0000, 0xff00, 0xff, 0);
    SDL_FillRect(surface, NULL, 0xffffffff);
    REQUIRE(SDL_SaveBMP(surface, "./mc2_test_font.bmp") == 0);
    SDL_FreeSurface(surface);

    FILE* f = fopen("./mc2_test_font.glyph", "wb");
    REQUIRE(f);
    const uint32_t header[] = { 256, 0, 30, 8, 10 }; // glyphs, first, max. advance, ascent, line height
    fwrite(header, sizeof(header), 1, f);
    for (int i = 0; i < 256; ++i) {
        gosGlyphMetrics gm = { 0, 4, 0, 8, i < 128 ? 5 : 10, 1, 0, 0 };
        if (i == ' ')
            gm.maxx = 0;
        fwrite(&gm, sizeof(gm), 1, f);
    }
    fclose(f);
    HGOSFONT3D font = gos_LoadFont("./mc2_test_font");
    remove("./mc2_test_font.bmp");
    remove("./mc2_test_font.glyph");
    REQUIRE(font);
    return font;
}

} // namespace

TEST_CASE("Text: characters above 127, regions without room, render states")
{
    HGOSFONT3D font = make_font();
    gos_TextSetAttributes(font, 0xffff8040, 1.0f, true, true, false, false);

    DWORD width = 0, height = 0;
    gos_TextStringLength(&width, &height, "%s", "a\xfc" "b");
    CHECK(width == 20);

    const DWORD t = make_texture(16, 0, [](int x, int) { return (DWORD)(x < 8 ? 0xff000000 : 0xff0000ff); });
    const std::vector<uint32_t> pixels = render([&]() {
        default_states();
        gos_TextSetRegion(0, 0, W, H);
        gos_TextSetPosition(0, 0);
        gos_SetRenderState(gos_State_Texture, t); // nothing is drawn with it before the text
        gos_SetRenderState(gos_State_Filter, gos_FilterBiLinear);
        gos_TextDraw("%s", "a\xfc" "b");
        // these must return
        gos_TextSetRegion(0, 0, 0, 0);
        gos_TextSetPosition(0, 100);
        gos_TextDraw("%s", " \n a \n\n");

        gos_VERTEX q[] = { vertex(100, 0, 0, 0, 0, 0xffffffff), vertex(228, 0, 0, 1, 0, 0xffffffff),
                           vertex(228, 20, 0, 1, 1, 0xffffffff), vertex(100, 20, 0, 0, 1, 0xffffffff) };
        gos_DrawQuads(q, 4);
        gos_SetRenderState(gos_State_Texture, 0);
    });
    auto at = [&](int x, int y) { return pixels[(size_t)(H - 1 - y) * W + x] & 0xffffff; };
    CHECK(at(2, 4) == 0xff8040);
    CHECK(at(4, 4) == 0);
    CHECK(at(7, 4) == 0xff8040); // the umlaut
    CHECK(at(12, 4) == 0);
    CHECK(at(17, 4) == 0xff8040); // what follows it
    CHECK(at(22, 4) == 0);
    // the texture and the filter: black, blue, and something between them at the border
    CHECK(at(140, 10) == 0);
    CHECK(at(180, 10) == 0xff);
    CHECK(at(163, 10) > 0x40);
    CHECK(at(163, 10) < 0xc0);
    gos_DestroyTexture(t);
    gos_DeleteFont(font);
}

TEST_CASE("Text: a .d3f font comes first and is drawn at the right place")
{
    // 64x64, 'a' is the 4x8 box at (10, 20), with 2 pixels of space before it and 1 after it;
    // 'b' a box at (30, 20), 1 pixel to the left. All around them is a grey that must not be seen
    std::vector<uint32_t> head = { 0x46443344, 64, 8, 64 };
    std::vector<uint32_t> x(256), y(256), w(256), before(256), after(256);
    x['a'] = 10; y['a'] = 20; w['a'] = 4; before['a'] = 2; after['a'] = 1;
    x['b'] = 30; y['b'] = 20; w['b'] = 4; before['b'] = (uint32_t)-1;
    std::vector<uint8_t> pic(64 * 64, 0x80);
    for (int row = 20; row < 28; ++row)
        for (int col = 0; col < 4; ++col)
            pic[row * 64 + 10 + col] = pic[row * 64 + 30 + col] = 0xff;
    FILE* f = fopen("./MC2_Test_D3F.d3f", "wb");
    REQUIRE(f);
    for (const std::vector<uint32_t>* v : { &head, &x, &y, &w, &before, &after })
        fwrite(v->data(), 4, v->size(), f);
    fwrite(pic.data(), 1, pic.size(), f);
    fclose(f);
    HGOSFONT3D font = gos_LoadFont("./mc2_test_d3f");
    remove("./MC2_Test_D3F.d3f");
    REQUIRE(font);
    gos_TextSetAttributes(font, 0xffff8040, 1.0f, true, true, false, false);

    DWORD width = 0, height = 0;
    gos_TextStringLength(&width, &height, "%s", "ab");
    CHECK(width == 10);
    CHECK(height == 8);

    const std::vector<uint32_t> pixels = render([&]() {
        default_states();
        gos_TextSetRegion(0, 0, W, H);
        gos_TextSetPosition(0, 0);
        gos_TextDraw("%s", "aab");
    });
    for (int py = 0; py < 10; ++py) {
        for (int px = 0; px < 20; ++px) {
            const bool box = py < 8 && ((px >= 2 && px < 6) || (px >= 9 && px < 13) || (px >= 13 && px < 17));
            CHECK((pixels[(size_t)(H - 1 - py) * W + px] & 0xffffff) == (box ? 0xff8040u : 0u));
        }
    }
    gos_DeleteFont(font);
}

TEST_CASE("Text: without arguments it is not a format string")
{
    HGOSFONT3D font = make_font();
    gos_TextSetAttributes(font, 0xffff8040, 1.0f, true, true, false, false);

    // 5 pixels for each character
    DWORD width = 0, height = 0;
    gos_TextStringLength(&width, &height, "100%");
    CHECK(width == 20);
    gos_TextStringLength(&width, &height, "%s%n%d");
    CHECK(width == 30);
    gos_TextStringLength(&width, &height, "100%%"); // as before
    CHECK(width == 20);
    gos_TextStringLength(&width, &height, "%d%%", 100);
    CHECK(width == 20);

    const std::vector<uint32_t> pixels = render([&]() {
        default_states();
        gos_TextSetRegion(0, 0, W, H);
        gos_TextSetPosition(0, 0);
        gos_TextDraw("a%s%");
    });
    auto at = [&](int x, int y) { return pixels[(size_t)(H - 1 - y) * W + x] & 0xffffff; };
    for (int i = 0; i < 4; ++i)
        CHECK(at(i * 5 + 2, 4) == 0xff8040);
    CHECK(at(22, 4) == 0);
    gos_DeleteFont(font);
}

TEST_CASE("Text: the background is a solid rectangle, whatever is set")
{
    const DWORD t = make_texture(16, 0, [](int, int) { return (DWORD)0xff000000; });
    const std::vector<uint32_t> pixels = render([&]() {
        default_states();
        gos_SetRenderState(gos_State_Texture, t);
        gos_SetRenderState(gos_State_Fog, 0x00c08040);
        gos_TextDrawBackground(10, 20, 50, 40, 0xff345678);
        gos_SetRenderState(gos_State_Fog, 0);
        gos_SetRenderState(gos_State_Texture, 0);
    });
    size_t wrong = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            wrong += (pixels[(size_t)(H - 1 - y) * W + x] & 0xffffff) != (x >= 10 && x < 50 && y >= 20 && y < 40 ? 0x345678u : 0u);
    CHECK(wrong == 0);
    gos_DestroyTexture(t);
}

TEST_CASE("Batching: more than fits into one batch, and textures deleted right after use")
{
    gos_RendererSetBatching(true);
    const std::vector<uint32_t> pixels = render([]() {
        default_states();
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; x += 10) {
                const float fx = (float)x, fy = (float)y;
                const DWORD c = 0xff000000 | (DWORD)(y << 8) | (DWORD)(x / 10);
                gos_VERTEX q[] = { vertex(fx, fy, 0, 0, 0, c), vertex(fx + 10, fy, 0, 0, 0, c),
                                   vertex(fx + 10, fy + 1, 0, 0, 0, c), vertex(fx, fy + 1, 0, 0, 0, c) };
                gos_DrawQuads(q, 4);
            }
        }
        const DWORD t = make_texture(16, 0, [](int, int) { return (DWORD)0xff123456; });
        gos_SetRenderState(gos_State_Texture, t);
        gos_VERTEX q[] = { vertex(0, 0, 0, 0, 0, 0xffffffff), vertex(10, 0, 0, 1, 0, 0xffffffff),
                           vertex(10, 10, 0, 1, 1, 0xffffffff), vertex(0, 10, 0, 0, 1, 0xffffffff) };
        gos_DrawQuads(q, 4);
        gos_SetRenderState(gos_State_Texture, 0);
        gos_DestroyTexture(t);
    });
    size_t wrong = 0;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            const uint32_t expected = x < 10 && y < 10 ? 0x123456 : (uint32_t)(y << 8 | x / 10);
            wrong += (pixels[(size_t)(H - 1 - y) * W + x] & 0xffffff) != expected;
        }
    }
    CHECK(wrong == 0);
    uint32_t calls = 0, batches = 0;
    gos_RendererGetDrawCallStats(&calls, &batches);
    CHECK(calls == (uint32_t)(H * W / 10 + 1));
    CHECK(batches <= 5);
}

TEST_CASE("Mipmaps: used where they are allowed, also after a texture has changed")
{
    // black and white columns, sampled at every 8th texel only one of them is seen without mipmaps
    auto minified = [](DWORD t, DWORD filter) {
        const std::vector<uint32_t> pixels = render([&]() {
            default_states();
            gos_SetRenderState(gos_State_Texture, t);
            gos_SetRenderState(gos_State_Filter, filter);
            gos_VERTEX q[] = { vertex(0, 0, 0, 0, 0, 0xffffffff), vertex(16, 0, 0, 1, 0, 0xffffffff),
                               vertex(16, 16, 0, 1, 1, 0xffffffff), vertex(0, 16, 0, 0, 1, 0xffffffff) };
            gos_DrawQuads(q, 4);
        });
        return pixels[(size_t)(H - 1 - 8) * W + 8] & 0xff;
    };
    auto columns = [](int x, int) { return (DWORD)(x % 8 == 4 || x % 8 == 3 ? 0xffffffff : 0xff000000); };

    for (int mode = 0; mode <= 2; ++mode) {
        CAPTURE(mode);
        Environment.mipmaps = mode;
        const DWORD allowed = make_texture(128, 0, columns);
        const DWORD not_allowed = make_texture(128, gosHint_DisableMipmap, columns);
        CHECK(minified(allowed, gos_FilterBiLinear) == (mode >= 1 ? 64 : 255));
        CHECK(minified(not_allowed, gos_FilterBiLinear) == (mode == 2 ? 64 : 255));
        CHECK(minified(allowed, gos_FilterNone) == 255);
        gos_DestroyTexture(allowed);
        gos_DestroyTexture(not_allowed);
    }
    Environment.mipmaps = 0;
}

TEST_CASE("Anisotropic filtering: sharper where a texture is squeezed in one direction")
{
    if (!GLEW_EXT_texture_filter_anisotropic) {
        MESSAGE("not supported by the driver");
        return;
    }
    // rows are squeezed 8 times, columns are not: they should still be seen
    Environment.mipmaps = 1;
    const DWORD t = make_texture(128, 0, [](int x, int) { return (DWORD)(x / 4 % 2 ? 0xffffffff : 0xff000000); });
    auto contrast = [&](DWORD filter) {
        const std::vector<uint32_t> pixels = render([&]() {
            default_states();
            gos_SetRenderState(gos_State_Texture, t);
            gos_SetRenderState(gos_State_Filter, filter);
            gos_VERTEX q[] = { vertex(0, 0, 0, 0, 0, 0xffffffff), vertex(128, 0, 0, 1, 0, 0xffffffff),
                               vertex(128, 16, 0, 1, 1, 0xffffffff), vertex(0, 16, 0, 0, 1, 0xffffffff) };
            gos_DrawQuads(q, 4);
        });
        const size_t row = (size_t)(H - 1 - 8) * W;
        return std::abs((int)(pixels[row + 66] & 0xff) - (int)(pixels[row + 70] & 0xff));
    };
    CHECK(contrast(gos_FilterBiLinear) < 30);
    Environment.anisotropy = 8;
    CHECK(contrast(gos_FilterBiLinear) > 200);
    CHECK(contrast(gos_FilterNone) == 255);
    Environment.anisotropy = 0;
    CHECK(contrast(gos_FilterBiLinear) < 30);
    Environment.mipmaps = 0;
    gos_DestroyTexture(t);
}

namespace {

// as in mclib/tgl.h, with what the shaders use
struct ShapeVertex { float pos[3], normal[3]; DWORD light; float uv[2]; };
struct Lights { float to_world[16][16], dir[16][4], color[16][4]; int count, pad[3]; };
const int AMBIENT = 0, INFINITE_LIGHT = 1; // TG_LIGHT_...
struct Scene { float fog[4], camera[4], fog_color[4], base_color[4]; };

} // namespace

TEST_CASE("3D shapes: lit the same with and without a texture, for any number of lights")
{
    const float identity[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
    ShapeVertex v[] = { { { 0.25f, 0.25f, 0.5f }, { 0, 0, 1 }, 0xff301008, { 0, 0 } }, { { 0.75f, 0.25f, 0.5f }, { 0, 0, 1 }, 0xff301008, { 1, 0 } },
                        { { 0.75f, 0.75f, 0.5f }, { 0, 0, 1 }, 0xff301008, { 1, 1 } }, { { 0.25f, 0.75f, 0.5f }, { 0, 0, 1 }, 0xff301008, { 0, 1 } } };
    WORD indices[] = { 0, 1, 2, 0, 2, 3 };
    HGOSBUFFER vb = gos_CreateBuffer(gosBUFFER_TYPE::VERTEX, gosBUFFER_USAGE::STATIC_DRAW, sizeof(ShapeVertex), 4, v);
    HGOSBUFFER ib = gos_CreateBuffer(gosBUFFER_TYPE::INDEX, gosBUFFER_USAGE::STATIC_DRAW, sizeof(WORD), 6, indices);
    gosVERTEX_FORMAT_RECORD records[] = {
        { 0, 3, false, sizeof(ShapeVertex), offsetof(ShapeVertex, pos), gosVERTEX_ATTRIB_TYPE::FLOAT },
        { 1, 3, false, sizeof(ShapeVertex), offsetof(ShapeVertex, normal), gosVERTEX_ATTRIB_TYPE::FLOAT },
        { 2, 4, true, sizeof(ShapeVertex), offsetof(ShapeVertex, light), gosVERTEX_ATTRIB_TYPE::UNSIGNED_BYTE },
        { 3, 2, false, sizeof(ShapeVertex), offsetof(ShapeVertex, uv), gosVERTEX_ATTRIB_TYPE::FLOAT } };
    HGOSVERTEXDECLARATION decl = gos_CreateVertexDeclaration(records, 4);

    const int NUM = 128, PER_BINDING = 32;
    REQUIRE(sizeof(Lights) * PER_BINDING % 256 == 0);
    std::vector<Lights> lights(NUM);
    memset(lights.data(), 0, sizeof(Lights) * NUM);
    for (int i = 0; i < NUM; ++i) {
        lights[i].dir[0][2] = -1; // shines on the shape
        lights[i].dir[0][3] = INFINITE_LIGHT;
        lights[i].dir[1][3] = AMBIENT;
        lights[i].color[0][0] = i / 255.0f;
        lights[i].color[1][1] = 100 / 255.0f; // ambient
        lights[i].count = 2;
    }
    Scene scene;
    memset(&scene, 0, sizeof(scene));
    HGOSBUFFER lights_buffer = gos_CreateBuffer(gosBUFFER_TYPE::UNIFORM, gosBUFFER_USAGE::STATIC_DRAW, sizeof(Lights), NUM, lights.data());
    HGOSBUFFER scene_buffer = gos_CreateBuffer(gosBUFFER_TYPE::UNIFORM, gosBUFFER_USAGE::STATIC_DRAW, sizeof(Scene), 1, &scene);
    const DWORD white = make_texture(16, 0, [](int, int) { return (DWORD)0xffffffff; });

    for (int light : { 0, 31, 32, 100, 127 }) {
        for (DWORD texture : { white, (DWORD)0 }) {
            CAPTURE(light);
            CAPTURE(texture);
            const std::vector<uint32_t> pixels = render([&]() {
                default_states();
                gos_SetRenderState(gos_State_Texture, texture);
                HGOSRENDERMATERIAL mat = gos_getRenderMaterial(texture ? "gos_tex_vertex_lighted" : "gos_vertex_lighted");
                const float viewport[4] = { 0, 0, (float)W, (float)H };
                const float offset[4] = { (float)(light % PER_BINDING), 0, 0, 0 };
                gos_SetRenderMaterialParameterMat4(mat, "world_", identity);
                gos_SetRenderMaterialParameterMat4(mat, "wvp_", identity);
                gos_SetRenderMaterialParameterMat4(mat, "projection_", gos_GetProjection());
                gos_SetRenderMaterialParameterFloat4(mat, "vp", viewport);
                gos_SetRenderMaterialParameterFloat4(mat, "light_offset_", offset);
                gos_SetRenderMaterialUniformBlockBindingPoint(mat, "LightsData", 0);
                gos_SetRenderMaterialUniformBlockBindingPoint(mat, "SceneData", 1);
                gos_BindBufferRange(lights_buffer, 0, sizeof(Lights) * (light / PER_BINDING * PER_BINDING), sizeof(Lights) * PER_BINDING);
                gos_BindBufferBase(scene_buffer, 1);
                gos_ApplyRenderMaterial(mat);
                gos_RenderIndexedArray(ib, vb, decl);
            });
            // vertex colour + ambient + light
            const uint32_t expected = (uint32_t)(0x30 + light) << 16 | (0x10 + 100) << 8 | 0x08;
            CHECK((pixels[(size_t)H / 2 * W + W / 2] & 0xffffff) == expected);
            CHECK((pixels[(size_t)H / 2 * W + W / 8] & 0xffffff) == 0);
        }
    }
    gos_DestroyTexture(white);
    gos_DestroyVertexDeclaration(decl);
    for (HGOSBUFFER b : { vb, ib, lights_buffer, scene_buffer })
        gos_DestroyBuffer(b);
}

TEST_CASE("3D shapes: the same colours as TG_Shape::MultiTransformShape")
{
    struct Params { float flags[4], pink[4], yellow[4], green[4], highlight[4]; };
    auto rgb = [](DWORD c, float* f) { for (int i = 0; i < 3; ++i) f[i] = (c >> (16 - 8 * i) & 0xff) / 255.0f; };
    const DWORD PINK = 0xffff00ff, YELLOW = 0xffffff00, GREEN = 0xff00ff00, RED = 0xffff0000, BLUE = 0xff0000ff;

    // the expected colours were worked out from the CPU code
    struct Case { const char* what; DWORD vertex; bool night; float factor; bool hud, out; DWORD highlight, infinite1, infinite2, ambient, expected; };
    const Case cases[] = {
        { "plain colour", 0xff101010, false, 0, false, false, 0, 0x200000, 0x002000, 0x000004, 0x303014 },
        { "clamped", 0xff808080, false, 0, false, false, 0, 0xc0c000, 0, 0x101010, 0xffff90 },
        { "highlight after clamping", 0xff808080, false, 0, false, false, 0x100010, 0xc0c000, 0, 0x101010, 0xffffa0 },
        { "windows by day", PINK, false, 0, false, false, 0, 0, 0, 0, 0x2f2f2f },
        { "windows in the evening", PINK, false, 0.5f, false, false, 0, 0, 0, 0, 0x204060 },
        { "windows at night", PINK, true, 1, false, false, 0, 0, 0, 0x010101, 0x4181c1 },
        { "lamps by day", YELLOW, false, 0.5f, false, false, 0, 0, 0, 0x050505, 0x050505 },
        { "lamps at night", YELLOW, true, 1, false, false, 0, 0, 0, 0, 0x102030 },
        { "base lights by day", GREEN, false, 0, false, false, 0, 0, 0, 0, 0 },
        { "base lights at night", GREEN, true, 1, false, false, 0, 0, 0, 0, 0x908070 },
        { "blinking", RED, true, 1, false, false, 0, 0, 0, 0x050505, 0x050505 },
        { "blinking", BLUE, true, 1, false, false, 0, 0, 0, 0x050505, 0x050505 },
        { "lights out", 0xff808080, false, 0, false, true, 0, 0, 0, 0x050505, 0x050505 },
        { "HUD element", 0xff000000, false, 0, true, false, 0, 0, 0, 0, 0xffffff },
        { "black", 0xff000000, false, 0, false, false, 0, 0, 0, 0x102030, 0x102030 },
    };

    const float identity[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };
    gosVERTEX_FORMAT_RECORD records[] = {
        { 0, 3, false, sizeof(ShapeVertex), offsetof(ShapeVertex, pos), gosVERTEX_ATTRIB_TYPE::FLOAT },
        { 1, 3, false, sizeof(ShapeVertex), offsetof(ShapeVertex, normal), gosVERTEX_ATTRIB_TYPE::FLOAT },
        { 2, 4, true, sizeof(ShapeVertex), offsetof(ShapeVertex, light), gosVERTEX_ATTRIB_TYPE::UNSIGNED_BYTE },
        { 3, 2, false, sizeof(ShapeVertex), offsetof(ShapeVertex, uv), gosVERTEX_ATTRIB_TYPE::FLOAT } };
    HGOSVERTEXDECLARATION decl = gos_CreateVertexDeclaration(records, 4);
    const DWORD white = make_texture(16, 0, [](int, int) { return (DWORD)0xffffffff; });
    Scene scene;
    memset(&scene, 0, sizeof(scene));
    HGOSBUFFER scene_buffer = gos_CreateBuffer(gosBUFFER_TYPE::UNIFORM, gosBUFFER_USAGE::STATIC_DRAW, sizeof(Scene), 1, &scene);

    for (const Case& c : cases) {
        ShapeVertex v[] = { { { 0.25f, 0.25f, 0.5f }, { 0, 0, 1 }, c.vertex, { 0, 0 } }, { { 0.75f, 0.25f, 0.5f }, { 0, 0, 1 }, c.vertex, { 1, 0 } },
                            { { 0.75f, 0.75f, 0.5f }, { 0, 0, 1 }, c.vertex, { 1, 1 } }, { { 0.25f, 0.75f, 0.5f }, { 0, 0, 1 }, c.vertex, { 0, 1 } } };
        WORD indices[] = { 0, 1, 2, 0, 2, 3 };
        HGOSBUFFER vb = gos_CreateBuffer(gosBUFFER_TYPE::VERTEX, gosBUFFER_USAGE::STATIC_DRAW, sizeof(ShapeVertex), 4, v);
        HGOSBUFFER ib = gos_CreateBuffer(gosBUFFER_TYPE::INDEX, gosBUFFER_USAGE::STATIC_DRAW, sizeof(WORD), 6, indices);

        std::vector<Lights> lights(32);
        memset(lights.data(), 0, sizeof(Lights) * lights.size());
        Lights& l = lights[0];
        l.count = 4;
        l.dir[0][3] = AMBIENT; // not where it usually is
        rgb(c.ambient, l.color[0]);
        l.dir[1][2] = l.dir[2][2] = -1;
        l.dir[1][3] = l.dir[2][3] = INFINITE_LIGHT;
        rgb(c.infinite1, l.color[1]);
        rgb(c.infinite2, l.color[2]);
        l.dir[3][2] = 1; // from behind
        l.dir[3][3] = INFINITE_LIGHT;
        rgb(0xffffff, l.color[3]);
        HGOSBUFFER lights_buffer = gos_CreateBuffer(gosBUFFER_TYPE::UNIFORM, gosBUFFER_USAGE::STATIC_DRAW, sizeof(Lights), (uint32_t)lights.size(), lights.data());

        Params p;
        memset(&p, 0, sizeof(p));
        p.flags[0] = c.night; p.flags[1] = c.factor; p.flags[2] = c.hud; p.flags[3] = c.out;
        rgb(0x4080c0, p.pink);
        rgb(0x102030, p.yellow);
        rgb(0x908070, p.green);
        rgb(c.highlight, p.highlight);

        for (DWORD texture : { white, (DWORD)0 }) {
            CAPTURE(c.what);
            CAPTURE(texture);
            const std::vector<uint32_t> pixels = render([&]() {
                default_states();
                gos_SetRenderState(gos_State_Texture, texture);
                HGOSRENDERMATERIAL mat = gos_getRenderMaterial(texture ? "gos_tex_vertex_lighted" : "gos_vertex_lighted");
                const float viewport[4] = { 0, 0, (float)W, (float)H };
                const float offset[4] = { 0, 0, 0, 0 };
                gos_SetRenderMaterialParameterMat4(mat, "world_", identity);
                gos_SetRenderMaterialParameterMat4(mat, "wvp_", identity);
                gos_SetRenderMaterialParameterMat4(mat, "projection_", gos_GetProjection());
                gos_SetRenderMaterialParameterFloat4(mat, "vp", viewport);
                gos_SetRenderMaterialParameterFloat4(mat, "light_offset_", offset);
                gos_SetRenderMaterialParameterFloat4(mat, "shape_flags_", p.flags);
                gos_SetRenderMaterialParameterFloat4(mat, "hot_pink_", p.pink);
                gos_SetRenderMaterialParameterFloat4(mat, "hot_yellow_", p.yellow);
                gos_SetRenderMaterialParameterFloat4(mat, "hot_green_", p.green);
                gos_SetRenderMaterialParameterFloat4(mat, "highlight_", p.highlight);
                gos_SetRenderMaterialUniformBlockBindingPoint(mat, "LightsData", 0);
                gos_SetRenderMaterialUniformBlockBindingPoint(mat, "SceneData", 1);
                gos_BindBufferBase(lights_buffer, 0);
                gos_BindBufferBase(scene_buffer, 1);
                gos_ApplyRenderMaterial(mat);
                gos_RenderIndexedArray(ib, vb, decl);
            });
            CHECK((pixels[(size_t)H / 2 * W + W / 2] & 0xffffff) == c.expected);
        }
        for (HGOSBUFFER b : { vb, ib, lights_buffer })
            gos_DestroyBuffer(b);
    }
    gos_DestroyTexture(white);
    gos_DestroyVertexDeclaration(decl);
    gos_DestroyBuffer(scene_buffer);
}

TEST_CASE("Vertex streaming: right after going around its buffers many times")
{
    // 8 MB of vertices are about 27 of these draw calls
    std::vector<gos_VERTEX> v(9000, vertex(0, 0, 0.5f, 0, 0, 0xff0000ff));
    for (int frame = 0; frame < 40; ++frame) {
        std::vector<DWORD> colours;
        const std::vector<uint32_t> pixels = render([&]() {
            default_states();
            for (int i = 0; i < 8; ++i) {
                // everything is in one pixel, but for the last two triangles
                const DWORD colour = 0xff000000 | (DWORD)(frame * 8 + i + 1) * 0x010305;
                const float x = i * 40.0f;
                const gos_VERTEX quad[] = { vertex(x, 0, 0.5f, 0, 0, colour), vertex(x + 40, 0, 0.5f, 0, 0, colour), vertex(x + 40, H, 0.5f, 0, 0, colour),
                    vertex(x, 0, 0.5f, 0, 0, colour), vertex(x + 40, H, 0.5f, 0, 0, colour), vertex(x, H, 0.5f, 0, 0, colour) };
                std::copy(quad, quad + 6, v.end() - 6);
                // different states, so that nothing is batched
                gos_SetRenderState(gos_State_ZCompare, i & 1);
                gos_DrawTriangles(v.data(), (int)v.size());
                colours.push_back(colour);
            }
        });
        for (int i = 0; i < 8; ++i)
            REQUIRE(pixels[(size_t)H / 2 * W + i * 40 + 20] == colours[i]);
    }
}

// Not run by default: mc2_render_tests -ns -tc="Benchmark*". Tiny triangles, so it is the work per draw
// call that counts and not the filling
TEST_CASE("Benchmark: many batches in a frame" * doctest::skip())
{
    const DWORD textures[] = { make_texture(16, 0, [](int, int) { return (DWORD)0xffffffff; }), make_texture(16, 0, [](int, int) { return (DWORD)0xff808080; }) };
    std::vector<gos_VERTEX> v;
    for (int i = 0; i < 24; ++i)
        v.push_back(vertex(10.0f + (i % 3 == 1), 10.0f + (i % 3 == 2), 0.5f, 0, 0, 0xffffffff));
    const int FRAMES = 60, BATCHES = 3000;
    double best = 1e9;
    for (int frame = 0; frame < FRAMES; ++frame) {
        const auto start = std::chrono::steady_clock::now();
        gos_RendererBeginFrame();
        default_states();
        for (int i = 0; i < BATCHES; ++i) {
            gos_SetRenderState(gos_State_Texture, textures[i & 1]);
            gos_DrawTriangles(v.data(), (int)v.size());
        }
        gos_RendererEndFrame();
        glFinish();
        best = std::min(best, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / BATCHES);
    }
    printf("%.2f us per batch, %s\n", best, (const char*)glGetString(GL_RENDERER));
    for (DWORD t : textures)
        gos_DestroyTexture(t);
}

TEST_CASE("Anti-aliasing: the window has the samples asked for")
{
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    if (Environment.antiAliasSamples == 0)
        CHECK(samples == 0);
    else
        printf("%d samples asked for, got %d\n", Environment.antiAliasSamples, samples);
    CHECK(samples <= 16);
}

int main(int argc, char** argv)
{
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        printf("skipped, no display: %s\n", SDL_GetError());
        return 77;
    }
    // is there an OpenGL the game can run on?
    {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_Window* window = SDL_CreateWindow("test", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        SDL_GLContext context = window ? SDL_GL_CreateContext(window) : NULL;
        GLint major = 0, minor = 0;
        if (context) {
            glGetIntegerv(GL_MAJOR_VERSION, &major);
            glGetIntegerv(GL_MINOR_VERSION, &minor);
            SDL_GL_DeleteContext(context);
        }
        if (window)
            SDL_DestroyWindow(window);
        SDL_GL_ResetAttributes();
        if (major * 10 + minor < 33) {
            printf("skipped, OpenGL 3.3 is needed\n");
            SDL_Quit();
            return 77;
        }
    }

    const char* samples = getenv("MC2_TEST_SAMPLES");
    Environment.antiAliasSamples = samples ? atoi(samples) : 0;
    HGOSWINDOW window = gos_CreateWindow(W, H, 32, 0);
    if (!window || !gos_CreateRenderer(window, W, H)) {
        printf("the renderer could not be created\n");
        return 1;
    }
    gos_SetScreenMode(W, H, 32, 0, 0, 0, 0, false, 0, 0, 0, 0);
    gos_RendererHandleEvents();
    g_disable_quads = false;
    while (glGetError() != GL_NO_ERROR) {}

    doctest::Context doctest_context;
    doctest_context.applyCommandLine(argc, argv);
    const int result = doctest_context.run();

    gos_DestroyRenderer();
    gos_DestroyWindow();
    return result;
}
