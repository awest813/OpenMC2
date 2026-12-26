#include "utils/heap_blocks.h"

#include <stdint.h>
#include <stdlib.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <new>
#include <unordered_map>
#include <utility>

namespace heap_blocks {

namespace {

// the global operator delete ends up here, so the table must not use it
template<typename T>
struct MallocAllocator {
    typedef T value_type;
    MallocAllocator() {}
    template<typename U> MallocAllocator(const MallocAllocator<U>&) {}
    T* allocate(size_t n) {
        void* p = malloc(n * sizeof(T));
        if(!p)
            throw std::bad_alloc();
        return static_cast<T*>(p);
    }
    void deallocate(T* p, size_t) { free(p); }
    template<typename U> bool operator==(const MallocAllocator<U>&) const { return true; }
    template<typename U> bool operator!=(const MallocAllocator<U>&) const { return false; }
};

typedef std::unordered_map<void*, const void*, std::hash<void*>, std::equal_to<void*>,
        MallocAllocator<std::pair<void* const, const void*> > > Blocks;

struct Table {
    std::mutex mutex;
    Blocks blocks;
};

// never destroyed: static objects of other files are deleted after this file's would be
Table& table()
{
    alignas(Table) static unsigned char storage[sizeof(Table)];
    static Table* t = new(storage) Table();
    return *t;
}

// How many blocks with the same address hash there are. Most blocks are on no heap, which this tells
// without taking the lock. Zero initialized before any code runs
const int FILTER_BITS = 20;
std::atomic<uint32_t> g_filter[(size_t)1 << FILTER_BITS];

std::atomic<uint32_t>& filter(const void* ptr)
{
    const uint64_t h = (uint64_t)((uintptr_t)ptr >> 4) * 0x9e3779b97f4a7c15ull;
    return g_filter[h >> (64 - FILTER_BITS)];
}

} // namespace

void add(void* ptr, const void* heap)
{
    Table& t = table();
    std::lock_guard<std::mutex> lock(t.mutex);
    // still known when it was freed without telling: the address is reused, so the old block is gone
    if(t.blocks.insert(std::make_pair(ptr, heap)).second)
        ++filter(ptr);
    else
        t.blocks[ptr] = heap;
}

void forget(void* ptr)
{
    if(!ptr || filter(ptr).load(std::memory_order_relaxed) == 0)
        return;
    Table& t = table();
    std::lock_guard<std::mutex> lock(t.mutex);
    if(t.blocks.erase(ptr))
        --filter(ptr);
}

bool remove(void* ptr, const void* heap)
{
    Table& t = table();
    std::lock_guard<std::mutex> lock(t.mutex);
    Blocks::iterator it = t.blocks.find(ptr);
    if(it == t.blocks.end() || it->second != heap)
        return false;
    t.blocks.erase(it);
    --filter(ptr);
    return true;
}

void release_all(const void* heap, bool free_blocks)
{
    Table& t = table();
    std::lock_guard<std::mutex> lock(t.mutex);
    for(Blocks::iterator it = t.blocks.begin(); it != t.blocks.end(); ) {
        if(it->second == heap) {
            --filter(it->first);
            if(free_blocks)
                free(it->first);
            it = t.blocks.erase(it);
        } else {
            ++it;
        }
    }
}

size_t count(const void* heap)
{
    Table& t = table();
    std::lock_guard<std::mutex> lock(t.mutex);
    size_t n = 0;
    for(Blocks::const_iterator it = t.blocks.begin(); it != t.blocks.end(); ++it)
        n += it->second == heap;
    return n;
}

} // namespace heap_blocks
