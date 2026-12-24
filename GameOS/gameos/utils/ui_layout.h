#ifndef UI_LAYOUT_H
#define UI_LAYOUT_H

// The game's screens are drawn for a few fixed widths. These helpers choose the resolution the game runs
// at (its "logical" resolution) for a window, and a layout for a resolution. Kept free of game code so
// they can be unit tested.

namespace ui_layout {

const int MIN_WIDTH = 640;
const int MIN_HEIGHT = 480;

// The resolution to run at in a window_w x window_h window. Fewer logical pixels make everything in the
// interface bigger; the 3D view is still drawn with all pixels of the window.
//  ui_scale 100     - the window's own resolution (the original behaviour)
//  ui_scale 101...  - enlarged by that percentage, but never below 640x480
//  ui_scale 0       - automatic: the smallest resolution with the window's aspect ratio which is at least 720
//                     high and has a width the interface was made for
inline void logical_resolution(int window_w, int window_h, int ui_scale, int* w, int* h)
{
    *w = window_w;
    *h = window_h;
    if (window_w <= 0 || window_h <= 0 || ui_scale == 100)
        return;

    if (ui_scale == 0) {
        const int widths[] = { 1024, 1280, 1600, 1920 };
        for (int width : widths) {
            const int height = (int)(((long long)width * window_h + window_w / 2) / window_w);
            if (width <= window_w && height >= 720) {
                *w = width;
                *h = height;
                return;
            }
        }
        return;
    }

    if (ui_scale < 100)
        return;
    double scale = ui_scale / 100.0;
    if (window_w / scale < MIN_WIDTH)
        scale = (double)window_w / MIN_WIDTH;
    if (window_h / scale < MIN_HEIGHT)
        scale = (double)window_h / MIN_HEIGHT;
    if (scale <= 1.0)
        return;
    *w = (int)(window_w / scale + 0.5);
    *h = (int)(window_h / scale + 0.5);
}

// Index of the widest layout that fits the width, or the narrowest one. widths is in ascending order.
inline int widest_fitting(int width, const int* widths, int count)
{
    int best = 0;
    for (int i = 0; i < count; ++i) {
        if (widths[i] <= width)
            best = i;
    }
    return best;
}

// Index of the narrowest layout that covers the width, or the widest one. widths is in ascending order.
inline int narrowest_covering(int width, const int* widths, int count)
{
    for (int i = 0; i < count; ++i) {
        if (widths[i] >= width)
            return i;
    }
    return count - 1;
}

} // namespace ui_layout

#endif // UI_LAYOUT_H
