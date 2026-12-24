#include "doctest/doctest.h"
#include "utils/ui_layout.h"
#include "utils/viewport.h"

#include <utility>

static std::pair<int, int> logical(int w, int h, int scale)
{
    int lw = 0, lh = 0;
    ui_layout::logical_resolution(w, h, scale, &lw, &lh);
    return std::make_pair(lw, lh);
}

TEST_CASE("UI scale: resolution the game runs at")
{
    typedef std::pair<int, int> P;
    CHECK(logical(1920, 1080, 100) == P(1920, 1080));
    CHECK(logical(800, 600, 100) == P(800, 600));
    CHECK(logical(1920, 1080, 150) == P(1280, 720));
    CHECK(logical(3840, 2160, 200) == P(1920, 1080));
    // never below 640x480
    CHECK(logical(800, 600, 400) == P(640, 480));
    CHECK(logical(1920, 1080, 1000) == P(853, 480));
    CHECK(logical(640, 480, 200) == P(640, 480));
    // automatic
    CHECK(logical(3840, 2160, 0) == P(1280, 720));
    CHECK(logical(1920, 1080, 0) == P(1280, 720));
    CHECK(logical(1600, 1200, 0) == P(1024, 768));
    CHECK(logical(3440, 1440, 0) == P(1920, 804));
    CHECK(logical(800, 600, 0) == P(800, 600));
    CHECK(logical(1366, 768, 0) == P(1280, 720));
}

TEST_CASE("UI layouts: choice for a width")
{
    const int widths[] = { 640, 800, 1024, 1280, 1600, 1920 };
    for (int i = 0; i < 6; ++i) {
        CHECK(ui_layout::widest_fitting(widths[i], widths, 6) == i);
        CHECK(ui_layout::narrowest_covering(widths[i], widths, 6) == i);
    }
    CHECK(ui_layout::widest_fitting(1366, widths, 6) == 3);
    CHECK(ui_layout::widest_fitting(2560, widths, 6) == 5);
    CHECK(ui_layout::widest_fitting(500, widths, 6) == 0);
    CHECK(ui_layout::narrowest_covering(1366, widths, 6) == 4);
    CHECK(ui_layout::narrowest_covering(2560, widths, 6) == 5);
}

TEST_CASE("Viewport: logical position to window")
{
    // 800x600 in a 1920x1080 window at 2x pixel density: scaled by 1.8, bars of 240 left and right
    const presentation::Rect vp = presentation::compute_viewport(800, 600, 3840, 2160, false);
    float x = 0, y = 0;
    presentation::logical_to_window(0, 0, 800, 600, 1920, 1080, 3840, 2160, vp, &x, &y);
    CHECK(x == doctest::Approx(240));
    CHECK(y == doctest::Approx(0));
    presentation::logical_to_window(400, 300, 800, 600, 1920, 1080, 3840, 2160, vp, &x, &y);
    CHECK(x == doctest::Approx(960));
    CHECK(y == doctest::Approx(540));
}
