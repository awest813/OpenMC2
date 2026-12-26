//---------------------------------------------------------------------------
//
// framepool.h - blocks of memory which are all given back at the end of a frame
//
//---------------------------------------------------------------------------

#ifndef FRAMEPOOL_H
#define FRAMEPOOL_H

#include<stddef.h>
#include<memory>
#include<vector>

// The pools for vertices and shapes had a fixed size, and nothing but debug builds noticed when more was drawn.
// This one gets more memory then. Blocks never move: what was handed out stays valid until reset().
template<typename T>
class FramePool
{
	public:
		FramePool (void) : size(0), used(0), total(0) {}

		// for this many elements per frame to begin with
		void init (size_t count)
		{
			destroy();
			size = count;
			chunk.reset(new T[count]());
		}

		void destroy (void)
		{
			extra.clear();
			chunk.reset();
			size = used = total = 0;
		}

		T *getBlock (size_t count)
		{
			total += count;
			if (count <= size - used)
			{
				T *result = chunk.get() + used;
				used += count;
				return result;
			}
			extra.emplace_back(new T[count]());
			return extra.back().get();
		}

		void reset (void)
		{
			//---------------------------------------------------------
			// The next frame probably needs as much: make it one chunk
			if (!extra.empty())
				init(total + total / 2);
			used = total = 0;
		}

		size_t capacity (void) const
		{
			return size;
		}

	protected:
		std::unique_ptr<T[]>				chunk;
		std::vector<std::unique_ptr<T[]> >	extra;		// what did not fit in this frame
		size_t								size;
		size_t								used;		// of the chunk
		size_t								total;		// asked for in this frame
};

#endif
