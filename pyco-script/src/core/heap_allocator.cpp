// core/heap_allocator.cpp - heap_allocator() (pyco-script/pyco_script.h): the C library's heap, honouring every
// alignment up to MAXIMUM_ALIGNMENT with malloc, realloc and free alone, the only C allocation functions the dependency
// check allows.
//
// Up to HEAP_MALLOC_ALIGNMENT (pyco_script_config.h) malloc's own alignment suffices, and builds with asserts on check
// every block it returns against that. Above it, a block is over-allocated, aligned inside, and the pointer malloc
// returned is kept in the word just before the aligned block. `free` and `reallocate` know which kind a block is from
// the alignment they are given, which the allocator contract makes the one it was allocated with.

#include "../internal.h"

#include <stdlib.h>
#include <string.h>

namespace pyco_script
{
    static bool _natural(size_t alignment)
    {
        return alignment <= HEAP_MALLOC_ALIGNMENT;
    }

    // A block straight from malloc or realloc. A host whose malloc aligns to less than the configuration says would
    // otherwise get misaligned blocks with nothing to show for it.
    static void *_direct(void *block)
    {
        PYCO_SCRIPT_ASSERT((reinterpret_cast<uintptr_t>(block) & (HEAP_MALLOC_ALIGNMENT - 1)) == 0, "malloc returned a block aligned to less than HEAP_MALLOC_ALIGNMENT; set it lower in pyco_script_config.h");
        return block;
    }

    static void *_allocate_aligned(size_t size, size_t alignment)
    {
        // Room for the alignment and for the pointer before the block, refused if that would overflow.
        if (size > SIZE_MAX - alignment - sizeof(void *))
        {
            return nullptr;
        }
        void *original = malloc(size + alignment + sizeof(void *));
        if (!original)
        {
            return nullptr;
        }
        uintptr_t first = reinterpret_cast<uintptr_t>(original) + sizeof(void *);
        uintptr_t aligned = (first + alignment - 1) & ~static_cast<uintptr_t>(alignment - 1);
        void **block = reinterpret_cast<void **>(aligned);
        block[-1] = original;
        return block;
    }

    static void _free_aligned(void *pointer)
    {
        ::free(static_cast<void **>(pointer)[-1]);
    }

    static void *_heap_allocate(void *user_data, size_t size, size_t alignment)
    {
        PYCO_SCRIPT_UNUSED(user_data); // the heap has no state of its own
        return _natural(alignment) ? _direct(malloc(size)) : _allocate_aligned(size, alignment);
    }

    static void *_heap_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
    {
        PYCO_SCRIPT_UNUSED(user_data); // the heap has no state of its own
        if (_natural(alignment))
        {
            return _direct(realloc(pointer, new_size));
        }
        void *moved = _allocate_aligned(new_size, alignment);
        if (!moved)
        {
            return nullptr;
        }
        memcpy(moved, pointer, old_size < new_size ? old_size : new_size);
        _free_aligned(pointer);
        return moved;
    }

    static void _heap_free(void *user_data, void *pointer, size_t size, size_t alignment)
    {
        PYCO_SCRIPT_UNUSED(user_data); // the heap has no state of its own
        PYCO_SCRIPT_UNUSED(size);      // malloc's blocks know their own size
        if (_natural(alignment))
        {
            ::free(pointer);
        }
        else
        {
            _free_aligned(pointer);
        }
    }

    // A constant: the heap allocator carries no state, so there is nothing mutable at file scope (D8).
    static const allocator_t _HEAP = {
        .allocate = _heap_allocate,
        .reallocate = _heap_reallocate,
        .free = _heap_free,
        .user_data = nullptr,
    };

    const allocator_t *heap_allocator()
    {
        return &_HEAP;
    }
} // namespace pyco_script
