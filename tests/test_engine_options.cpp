#include "doctest/doctest.h"
#include "../code/engine_options.h"

#include <string>

using namespace engine_options;

TEST_CASE("Engine options: every choice can be reached in both directions")
{
    for (int id = 0; id < COUNT; ++id) {
        const Option& option = get(id);
        CAPTURE(option.label);
        REQUIRE(option.choiceCount > 1);
        REQUIRE(option.choiceCount <= MAX_CHOICES);

        long value = option.choices[0].value;
        for (int i = 1; i <= option.choiceCount; ++i) {
            const long next = step(id, value, 1);
            CHECK(next == option.choices[i % option.choiceCount].value);
            CHECK(step(id, next, -1) == value);
            value = next;
        }
        CHECK(value == option.choices[0].value);
    }
}

TEST_CASE("Engine options: a value from options.cfg that is not a choice")
{
    char text[64];
    describe(UI_SCALE, 130, text, sizeof(text));
    CHECK(std::string(text) == "130%");
    CHECK(step(UI_SCALE, 130, 1) == 150);
    CHECK(step(UI_SCALE, 130, -1) == 125);
    CHECK(step(UI_SCALE, 500, -1) == 0); // automatic comes after 300%

    describe(FRAME_CAP, 100, text, sizeof(text));
    CHECK(std::string(text) == "100 fps");
    CHECK(step(FRAME_CAP, 100, 1) == 120);
    CHECK(step(FRAME_CAP, 100, -1) == 75);
    CHECK(step(FRAME_CAP, 300, 1) == 0);
    CHECK(step(FRAME_CAP, 300, -1) == 240);

    describe(UI_SCALE, 0, text, sizeof(text));
    CHECK(std::string(text) == "Automatic");
    describe(AUDIO_RATE, 192000, text, 4);
    CHECK(std::string(text) == "192");
}

TEST_CASE("Engine options: the button finds a free place")
{
    const Rect area = { 0, 0, 800, 600 };
    Rect spot;

    REQUIRE(findFreeSpot(area, nullptr, 0, 100, 20, 4, &spot));
    CHECK(spot.left == 4);
    CHECK(spot.bottom == 596);
    CHECK(spot.right - spot.left == 100);
    CHECK(spot.bottom - spot.top == 20);

    // the bottom left and a column on the right are taken
    const Rect used[] = { { 0, 500, 400, 600 }, { 600, 0, 800, 600 } };
    REQUIRE(findFreeSpot(area, used, 2, 100, 20, 4, &spot));
    CHECK(spot.left >= 400);
    CHECK(spot.right <= 600);
    for (const Rect& r : used)
        CHECK_FALSE(spot.overlaps(r));

    CHECK_FALSE(findFreeSpot(area, &area, 1, 100, 20, 4, &spot));
    CHECK_FALSE(findFreeSpot(area, nullptr, 0, 900, 20, 4, &spot));
}

TEST_CASE("Engine options: the panel fits the screen")
{
    const long sizes[][2] = { { 640, 480 }, { 800, 600 }, { 1366, 768 }, { 3840, 2160 } };
    for (const auto& size : sizes) {
        for (long lineHeight : { 12L, 18L, 40L }) {
            CAPTURE(size[0]);
            CAPTURE(lineHeight);
            PanelLayout l;
            layoutPanel(size[0], size[1], 130, 160, 200, lineHeight, &l);

            CHECK(l.panel.left >= 0);
            CHECK(l.panel.top >= 0);
            CHECK(l.panel.right <= size[0]);
            CHECK(l.panel.bottom <= size[1]);

            for (int i = 0; i < COUNT; ++i) {
                CHECK(l.previous[i].left >= l.rows[i].left);
                CHECK(l.previous[i].right <= l.values[i].left);
                CHECK(l.values[i].right <= l.next[i].left);
                CHECK(l.next[i].right <= l.panel.right);
                CHECK(l.values[i].right - l.values[i].left >= 160);
                if (i)
                    CHECK_FALSE(l.rows[i].overlaps(l.rows[i - 1]));
            }
            CHECK_FALSE(l.note.overlaps(l.rows[COUNT - 1]));
            for (const Rect& b : l.buttons) {
                CHECK_FALSE(b.overlaps(l.note));
                CHECK(b.right <= l.panel.right);
                CHECK(b.bottom <= l.panel.bottom);
            }
        }
    }
}
