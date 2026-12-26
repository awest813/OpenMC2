#include "doctest/doctest.h"
#include "framepool.h"

TEST_CASE("FramePool: more than there is room for")
{
    FramePool<int> pool;
    pool.init(100);
    for (int frame = 0; frame < 3; ++frame) {
        std::vector<int*> blocks;
        for (int i = 0; i < 40; ++i) {
            blocks.push_back(pool.getBlock(30));
            for (int k = 0; k < 30; ++k)
                blocks[i][k] = i;
        }
        // nothing was moved or overwritten
        for (int i = 0; i < 40; ++i)
            for (int k = 0; k < 30; ++k)
                REQUIRE(blocks[i][k] == i);
        pool.reset();
        CHECK(pool.capacity() == 1800); // room for one and a half times of what the first frame took
    }
}

TEST_CASE("FramePool: exactly full, and empty blocks")
{
    FramePool<int> pool;
    pool.init(10);
    int* a = pool.getBlock(4);
    int* b = pool.getBlock(6);
    CHECK(b == a + 4);
    CHECK(pool.getBlock(0) != nullptr);
    pool.reset();
    CHECK(pool.capacity() == 10);
    CHECK(pool.getBlock(10) == a);
    pool.reset();

    FramePool<int> none; // not initialized
    int* c = none.getBlock(5);
    c[4] = 1;
    none.reset();
    CHECK(none.capacity() == 7);
}
