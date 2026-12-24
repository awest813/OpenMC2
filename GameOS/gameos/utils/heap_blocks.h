#ifndef HEAP_BLOCKS_H
#define HEAP_BLOCKS_H

#include <stddef.h>

// Remembers which named heap a malloc'ed block belongs to, so that destroying the heap can free what is
// left on it. Thread safe: operator delete, which has to check every block, is used by driver threads.
namespace heap_blocks {

void add(void* ptr, const void* heap);
// the block is about to be freed, whatever heap it is on (cheap when it is on none)
void forget(void* ptr);
// true if the block was on this heap. It isn't any more then, the caller has to free it
bool remove(void* ptr, const void* heap);
// forgets all blocks of the heap, and frees them if asked to
void release_all(const void* heap, bool free_blocks);
size_t count(const void* heap);

} // namespace heap_blocks

#endif // HEAP_BLOCKS_H
