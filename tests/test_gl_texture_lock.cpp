// Checks TextureLock against what OpenGL really has in the texture. Needs a display and OpenGL, exits
// with 77 ("skipped" for CTest) when there is none.
#ifdef _WIN32
#define NOMINMAX // doctest uses std::min and std::max
#include <windows.h>
#endif
#include <GL/glew.h>
#include <SDL2/SDL.h>

#define DOCTEST_CONFIG_IMPLEMENT
#include "doctest/doctest.h"

#include "utils/gl_utils.h"
#include "utils/texture_lock.h"
#include "test_utils.h"

#include <cstdio>

#undef main

namespace {

std::vector<uint32_t> read_back(const Texture& t)
{
    std::vector<uint32_t> p((size_t)t.w * t.h);
    glBindTexture(GL_TEXTURE_2D, t.id);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_BGRA, GL_UNSIGNED_BYTE, p.data());
    glBindTexture(GL_TEXTURE_2D, 0);
    return p;
}

std::vector<uint32_t> contents(const uint32_t* p, const Texture& t)
{
    return std::vector<uint32_t>(p, p + (size_t)t.w * t.h);
}

} // namespace

TEST_CASE("TextureLock: locks always show what the texture contains")
{
    const int w = 13, h = 7; // odd row length
    for (TexFormat fmt : { TF_RGBA8, TF_RGB8, TF_R8 }) {
        CAPTURE((int)fmt);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        std::vector<unsigned char> data = test_utils::random_bytes(w * h * 4, 5);
        Texture tex = create2DTexture(w, h, fmt, data.data());
        TextureLock lock;

        for (uint32_t i = 0; i < 6; ++i) {
            CAPTURE(i);
            uint32_t* p = lock.lock(tex, false);
            CHECK(contents(p, tex) == read_back(tex));
            // change part of it, alpha included
            for (size_t k = i; k < (size_t)w * h; k += 3)
                p[k] = 0x9e3779b9u * (uint32_t)(k + 1) * (i + 1);
            lock.unlock(tex);
            CHECK(lock.has_copy() == (i > 0 && fmt != TF_R8));
        }

        // writes to a read only lock are dropped
        const std::vector<uint32_t> before = read_back(tex);
        uint32_t* p = lock.lock(tex, true);
        CHECK(contents(p, tex) == before);
        p[0] = ~p[0];
        lock.unlock(tex);
        CHECK(read_back(tex) == before);
        CHECK(contents(lock.lock(tex, false), tex) == before);
        lock.unlock(tex);

        // the texture was changed directly
        data = test_utils::random_bytes(w * h * 4, 6);
        lock.invalidate();
        updateTexture(tex, data.data());
        CHECK(contents(lock.lock(tex, false), tex) == read_back(tex));
        lock.unlock(tex);

        destroyTexture(&tex);
    }
    CHECK(glGetError() == GL_NO_ERROR);
}

TEST_CASE("TextureLock: channels are BGRA8")
{
    const unsigned char rgba[4] = { 0x11, 0x22, 0x33, 0x44 };
    Texture tex = create2DTexture(1, 1, TF_RGBA8, rgba);
    TextureLock lock;
    CHECK(*lock.lock(tex, true) == 0x44112233u);
    lock.unlock(tex);
    destroyTexture(&tex);
}

int main(int argc, char** argv)
{
    SDL_SetMainReady();
    SDL_Window* window = NULL;
    SDL_GLContext context = NULL;
    if (SDL_Init(SDL_INIT_VIDEO) == 0) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        window = SDL_CreateWindow("test", 0, 0, 64, 64, SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN);
        if (window)
            context = SDL_GL_CreateContext(window);
    }
    if (!context) {
        printf("skipped, no OpenGL: %s\n", SDL_GetError());
        SDL_Quit();
        return 77;
    }
    glewExperimental = GL_TRUE;
    glewInit();
    while (glGetError() != GL_NO_ERROR) {}
    printf("OpenGL %s, %s\n", (const char*)glGetString(GL_VERSION), (const char*)glGetString(GL_RENDERER));
    // Without a driver Windows gives an OpenGL 1.1 context whatever was asked for. The game can't run on
    // it, and only OpenGL 3.0 and later guarantee that RGBA8 and RGB8 textures are stored exactly
    if (!GLEW_VERSION_3_3) {
        printf("skipped, OpenGL 3.3 is needed\n");
        SDL_Quit();
        return 77;
    }

    doctest::Context doctest_context;
    doctest_context.applyCommandLine(argc, argv);
    const int result = doctest_context.run();

    SDL_GL_DeleteContext(context);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
