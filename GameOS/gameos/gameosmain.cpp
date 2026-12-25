#include "gameos.hpp"
#include "gos_render.h"
#include <stdio.h>
#include <time.h>

#include <SDL2/SDL.h>
#ifndef SDL_CPUPauseInstruction // since SDL 2.24, Ubuntu 22.04 has 2.0.20
#define SDL_CPUPauseInstruction()
#endif
#include "gos_input.h"

#include "utils/camera.h"
#include "utils/shader_builder.h"
#include "utils/gl_utils.h"
#include "utils/timing.h"
#include "utils/viewport.h"
#include "utils/fixed_step.h"
#include "utils/frame_stats.h"
#include <limits.h>

#include <signal.h>

extern graphics::RenderContextHandle gos_GetRenderContext();
extern void gos_DestroyRenderer();
extern void gos_RendererBeginFrame();
extern void gos_RendererEndFrame();
extern void gos_RendererHandleEvents();
extern void gos_RendererGetDrawCallStats(uint32_t* draw_calls, uint32_t* batches);
extern void gos_RenderUpdateDebugInput();
extern void gos_RenderEnableDebugDrawCalls();
extern bool gos_RenderGetEnableDebugDrawCalls();

extern bool gosExitGameOS();

extern bool gos_CreateAudio();
extern void gos_DestroyAudio();

static bool g_exit = false;
static bool g_focus_lost = false;
#if 0
static camera g_camera;
#endif

static void handle_key_down( SDL_Keysym* keysym ) {
    switch( keysym->sym ) {
        case SDLK_ESCAPE:
            if(keysym->mod & KMOD_RALT)
                g_exit = true;
            break;
        case 'd':
            if(keysym->mod & KMOD_RALT)
                gos_RenderEnableDebugDrawCalls();
            break;
    }
}

static void set_mouse_capture(bool enabled)
{
    graphics::RenderWindowHandle win = gos_GetWindow();
    bool fullscreen = graphics::is_window_fullscreen(win);
    SDL_bool capture = (enabled /*&& fullscreen*/) ? SDL_TRUE : SDL_FALSE;
    graphics::grab_window(win, (bool)capture);

    SDL_CaptureMouse(capture);
    SDL_ShowCursor(enabled ? SDL_DISABLE : SDL_ENABLE);
}

static void process_events( void ) {

    input::beginUpdateMouseState();

    SDL_Event event;
    while( SDL_PollEvent( &event ) ) {

        if(g_focus_lost) {
            if(event.type != SDL_WINDOWEVENT || event.window.event != SDL_WINDOWEVENT_FOCUS_GAINED) {
                continue;
            } else {
                g_focus_lost = false;
            }
        }

        switch( event.type ) {
        case SDL_KEYDOWN:
            handle_key_down( &event.key.keysym );
            // fallthrough
        case SDL_KEYUP:
            input::handleKeyEvent(&event);
            break;
        case SDL_TEXTINPUT:
            input::handleTextEvent(&event);
            break;
        case SDL_QUIT:
            g_exit = true;
            break;
        case SDL_WINDOWEVENT:
            switch(event.window.event) {
                case SDL_WINDOWEVENT_RESIZED:
                case SDL_WINDOWEVENT_SIZE_CHANGED:
                {
                    float w = (float)event.window.data1;(void)w;
                    float h = (float)event.window.data2;(void)h;
                    SPEW(("INPUT", "resize event: w: %f h:%f\n", w, h));
                    break;
                }
                case SDL_WINDOWEVENT_FOCUS_LOST:
                    g_focus_lost = true;
                    set_mouse_capture(false);
                    break;
                case SDL_WINDOWEVENT_FOCUS_GAINED:
                    g_focus_lost = false;
                    set_mouse_capture(true);
                    break;
            }
            break;
        case SDL_MOUSEMOTION:
            input::handleMouseMotion(&event); 
            break;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            input::handleMouseButton(&event);
            break;
        case SDL_MOUSEWHEEL:
            input::handleMouseWheel(&event);
            break;
        }
    }

    input::updateMouseState();
    input::updateKeyboardState();
}

extern bool g_disable_quads;

static void draw_screen( void )
{
    g_disable_quads = false;

    // the window may have been resized or moved to a display with different scaling
    graphics::get_drawable_size(gos_GetWindow(), &Environment.drawableWidth, &Environment.drawableHeight);
    const int drawable_w = Environment.drawableWidth;
    const int drawable_h = Environment.drawableHeight;

    // the game renders at its own (logical) resolution, fit it into the window keeping the aspect
    // ratio unless asked to stretch
    const presentation::Rect vp = presentation::compute_viewport(Environment.screenWidth, Environment.screenHeight,
            drawable_w, drawable_h, Environment.stretchToWindow);

    // clear the whole window (black bars), then keep all rendering, including clears, inside the viewport
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, drawable_w, drawable_h);
    glDepthMask(GL_TRUE);
    glClear( GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT );
    glCullFace(GL_FRONT);
    //CHECK_GL_ERROR;

    // GL's origin is bottom left
    const int vp_y = drawable_h - (vp.y + vp.h);
    glViewport(vp.x, vp_y, vp.w, vp.h);
    glScissor(vp.x, vp_y, vp.w, vp.h);
    glEnable(GL_SCISSOR_TEST);

    CHECK_GL_ERROR;

    // TODO: reset all states to sane defaults!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!!
    glDepthMask(GL_TRUE);
    glClear( GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT );

    gos_RendererBeginFrame();
    Environment.UpdateRenderers();
    gos_RendererEndFrame();

    glDisable(GL_SCISSOR_TEST);

    //CHECK_GL_ERROR;
}

extern float frameRate;

// waits until timing::gettickcount() has advanced by sec since start: sleeps most of the time, spins the last bit
static void wait_since(uint64_t start, double sec)
{
    for(;;) {
        const double remaining = sec - timing::ticks2sec(timing::gettickcount() - start);
        if(remaining <= 0.0)
            break;
        if(remaining > 0.002)
            SDL_Delay((Uint32)((remaining - 0.001) * 1000.0));
        else
            SDL_CPUPauseInstruction(); // leaves the core to its other thread
    }
}

static void update_game(void)
{
    process_events();

    if(gos_RenderGetEnableDebugDrawCalls()) {
        gos_RenderUpdateDebugInput();
    } else {
        Environment.DoGameLogic();
    }

    // applies a new screen mode
    gos_RendererHandleEvents();
}


#ifndef DISABLE_GAMEOS_MAIN
int main(int argc, char** argv)
{
    //signal(SIGTRAP, SIG_IGN);

    // gather command line
	size_t cmdline_len = 0;
    for(int i=0;i<argc;++i) {
        cmdline_len += strlen(argv[i]);
        cmdline_len += 1; // ' '
    }
    char* cmdline = new char[cmdline_len + 1];
    size_t offset = 0;
    for(int i=0;i<argc;++i) {
        size_t arglen = strlen(argv[i]);
        memcpy(cmdline + offset, argv[i], arglen);
        cmdline[offset + arglen] = ' ';
        offset += arglen + 1;
    }
    cmdline[cmdline_len] = '\0';

    // fills in Environment structure
    GetGameOSEnvironment(cmdline);

    delete[] cmdline;
    cmdline = NULL;

    Environment.InitializeGameEngine();

	timing::init();

    graphics::RenderWindowHandle win = gos_GetWindow();
    graphics::RenderContextHandle ctx = gos_GetRenderContext();
    int applied_swap_interval = INT_MIN;

    FrameStats stats;

    FixedStep fixed_step;
    int fixed_rate = 0;
    const uint64_t loop_start_tick = timing::gettickcount();

    while( !g_exit ) {

		uint64_t start_tick = timing::gettickcount();
        stats.beginFrame();

        if(Environment.fixedTimestep > 0) {
            // Every logic step has the same length, whatever the frame rate. A frame is drawn after one
            // or, when drawing can't keep up, several steps, never more often than the logic runs
            const double step = 1.0 / Environment.fixedTimestep;
            double now = timing::ticks2sec(start_tick - loop_start_tick);
            if(fixed_rate != Environment.fixedTimestep) {
                fixed_rate = Environment.fixedTimestep;
                fixed_step.reset(now);
            }
            wait_since(start_tick, fixed_step.time_to_wait(now));
            now = timing::ticks2sec(timing::gettickcount() - loop_start_tick);

            const int steps = fixed_step.take(now, step, Environment.canSkipDrawing);
            for(int i = 0; i < steps && !g_exit; ++i) {
                // the step may have ended the mission or opened a screen that needs every step drawn
                if(i > 0 && (!Environment.canSkipDrawing || gosExitGameOS()))
                    break;
                frameRate = (float)Environment.fixedTimestep;
                update_game();
            }
        } else {
            fixed_rate = 0;
            update_game();
        }
        stats.endPart(FrameStats::LOGIC);

        win = gos_GetWindow();
        ctx = gos_GetRenderContext();

        graphics::make_current_context(ctx);
        if(Environment.swapInterval != applied_swap_interval) {
            graphics::set_swap_interval(Environment.swapInterval);
            applied_swap_interval = Environment.swapInterval;
        }
        stats.beginGpu();
        draw_screen();
        stats.endGpu();
        stats.endPart(FrameStats::DRAWING);
        graphics::swap_window(win);
        stats.endPart(FrameStats::SWAP);
        if(stats.enabled()) {
            uint32_t draw_calls, batches;
            gos_RendererGetDrawCallStats(&draw_calls, &batches);
            stats.endFrame(draw_calls, batches);
        }

        g_exit |= gosExitGameOS();

        // optional frame rate cap
        if(Environment.maxFrameRate > 0)
            wait_since(start_tick, 1.0 / Environment.maxFrameRate);
        // vsync does not wait for a window nobody sees, a core and the GPU would run flat out
        if(graphics::is_window_minimized(win))
            wait_since(start_tick, 1.0 / 30.0);

		uint64_t end_tick = timing::gettickcount();
		double dt_sec = timing::ticks2sec(end_tick - start_tick);
		frameRate = (float)(1.0 / dt_sec);
    }
    
    Environment.TerminateGameEngine();

    return 0;
}
#endif // DISABLE_GAMEOS_MAIN
