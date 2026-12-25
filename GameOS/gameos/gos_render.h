#ifndef GAMEOS_GRAPHICS_H
#define GAMEOS_GRAPHICS_H

namespace graphics {

struct RenderWindow;
struct RenderContext;

typedef RenderWindow*   RenderWindowHandle;
typedef RenderContext*   RenderContextHandle;

void set_verbose(bool is_verbose);

// samples per pixel of windows created from now on, 0 = no anti-aliasing. A window gets fewer if the driver has no more
void                set_multisampling       (int samples);
RenderWindowHandle  create_window           (const char* pwinname, int width, int height, int wanted_bpp, int display_index);
bool                resize_window           (RenderWindowHandle rw_handle, int width, int height);
void                get_window_size         (RenderWindowHandle rw_handle, int* width, int* height);
int                 get_window_bpp          (RenderWindowHandle rw_handle);
// may be different than window size (e.g. when switching to fullscreen)
void                get_drawable_size       (RenderWindowHandle rw_handle, int* width, int* height);
void                swap_window             (RenderWindowHandle h);
bool                is_window_minimized     (RenderWindowHandle h);
// 0 = off, 1 = vsync, -1 = adaptive vsync (falls back to vsync)
void                set_swap_interval       (int interval);
void                destroy_window          (RenderWindowHandle rw_handle);
void                grab_window             (RenderWindowHandle h, bool b_grab);
bool                set_window_fullscreen   (RenderWindowHandle rw_handle, bool fullscreen);
bool                is_window_fullscreen    (RenderWindowHandle rw_handle);
bool                is_mode_supported       (int width, int height, int bpp);
int                 get_window_display_index(RenderContextHandle ctx_h);
bool                get_desktop_display_mode(int display_index, int* width, int* height, int* bpp);
int                 get_num_display_modes   (int display_index);
bool                get_display_mode_by_index(int display_index, int mode_index, int* width, int* height, int* bpp);

// the newest of the OpenGL versions the renderer supports that the driver has (3.3 - 4.2 core or newer)
RenderContextHandle init_render_context     (RenderWindowHandle render_window);
// environment variable MC2_GL_VERSION, e.g. 3.3: use nothing newer, to compare or to avoid a driver bug
bool                get_forced_gl_version   (int* major, int* minor);
void                make_current_context    (RenderContextHandle ctx_h);
void                destroy_render_context  (RenderContextHandle rc_handle);

};

#endif // GAMEOS_GRAPHICS_H


