// Draws with the game's renderer and looks at the pixels. Needs a display, OpenGL 4.2 and the shaders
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

#include <cstdio>
#include <cstdlib>
#include <functional>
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
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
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
        if (major * 10 + minor < 42) {
            printf("skipped, OpenGL 4.2 is needed\n");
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
