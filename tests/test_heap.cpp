#include "doctest/doctest.h"

#include "gameos.hpp"
#include "mclib.h"
#include "heap.h"

#include <atomic>
#include <cstring>
#include <thread>
#include <vector>

TEST_CASE("Heaps: destroying a heap frees what is left on it")
{
    HGOSHEAP a = gos_CreateMemoryHeap("a");
    HGOSHEAP b = gos_CreateMemoryHeap("b");
    std::vector<void*> blocks;
    for (int i = 0; i < 1000; ++i) {
        blocks.push_back(gos_MallocOnHeap(16 + i, a));
        memset(blocks.back(), 0xcd, 16 + i);
    }
    void* other = gos_MallocOnHeap(8, b);
    CHECK(gos_GetHeapBlockCount(a) == 1000);

    CHECK(gos_FreeOnHeap(blocks[0], a));
    CHECK_FALSE(gos_FreeOnHeap(other, a)); // stays where it is
    gos_Free(blocks[1]);                   // knows about the heap as well
    CHECK(gos_GetHeapBlockCount(a) == 998);
    CHECK(gos_FreeOnHeap(NULL, a));

    // ASan's leak check notices if the rest is not freed
    gos_DestroyMemoryHeap(a, false);
    CHECK(gos_GetHeapBlockCount(b) == 1);
    memset(other, 1, 8);
    gos_DestroyMemoryHeap(b, false);
}

TEST_CASE("Heaps: UserHeap")
{
    UserHeap* heap = new UserHeap;
    REQUIRE(heap->init(65536, "test") == NO_ERR);

    char* p = (char*)heap->calloc(100);
    REQUIRE(p != nullptr);
    CHECK(p[0] == 0);
    CHECK(p[99] == 0);
    CHECK(heap->Free(p) == NO_ERR);
    void* left = heap->Malloc(100);
    memset(left, 1, 100);

    // objects made while a heap is the current one don't belong to it
    HGOSHEAP current = gos_CreateMemoryHeap("current");
    gos_PushCurrentHeap(current);
    int* object = new int(42);
    gos_PopCurrentHeap();
    gos_DestroyMemoryHeap(current, false);
    CHECK(*object == 42);
    delete object;

    heap->destroy();
    // the block went with the heap; code that frees it later must not free it twice
    REQUIRE(heap->init(65536, "again") == NO_ERR);
    heap->Free(left);
    delete heap;
}

TEST_CASE("Heaps: several threads")
{
    HGOSHEAP heap = gos_CreateMemoryHeap("threads");
    std::vector<std::thread> threads;
    std::atomic<int> failed(0);
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&]() {
            for (int i = 0; i < 20000; ++i) {
                void* p = gos_MallocOnHeap(32, heap);
                int* q = new int(i);
                delete q;
                if (i % 100 != 0 && !gos_FreeOnHeap(p, heap))
                    ++failed;
            }
        });
    }
    for (std::thread& t : threads)
        t.join();
    CHECK(failed == 0);
    CHECK(gos_GetHeapBlockCount(heap) == 4 * 200);
    gos_DestroyMemoryHeap(heap, false);
}
