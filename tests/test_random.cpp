#include "doctest/doctest.h"

#include "gameos.hpp"
#include "mathfunc.h"

// mclib/routines.cpp. The game asks for a range of 0, for example for beams which do not wiggle
TEST_CASE("Random numbers: inside of the range, also when there is none")
{
    gos_srand(1);
    for (int i = 0; i < 100; ++i) {
        CHECK(RandomNumber(0) == 0);
        CHECK(RandomNumber(1) == 0);
    }

    int count[10] = { 0 };
    for (int i = 0; i < 100000; ++i) {
        const long n = RandomNumber(10);
        REQUIRE(n >= 0);
        REQUIRE(n < 10);
        count[n]++;
    }
    for (int n : count) {
        CHECK(n > 9000);
        CHECK(n < 11000);
    }

    // no overflow with a 32 bit long
    long largest = 0;
    for (int i = 0; i < 1000; ++i) {
        const long n = RandomNumber(1000000);
        REQUIRE(n >= 0);
        REQUIRE(n < 1000000);
        largest = n > largest ? n : largest;
    }
    CHECK(largest > 900000);
}
