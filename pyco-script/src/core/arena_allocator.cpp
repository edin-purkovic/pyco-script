// core/arena_allocator.cpp - the arena allocator (pyco-script/pyco_script.h, W6): a bump allocator over a host's
// buffer, for a call's run allocator. A block is taken from the buffer's unused end, aligned as asked, and refused once
// the buffer can't hold it: the buffer's size is the arena's cap. A free gives nothing back, and a reallocation of the
// last block grows or shrinks it in place, since a string grown by appends is most often the last block taken; any
// other moves to a new block. A reset makes the whole buffer free again.

#include "../internal.h"

#include <string.h>

namespace pyco_script
{
    // The offset of a block of `size` bytes aligned to `alignment` at or after `from`, or SIZE_MAX when the buffer
    // holds none.
    static size_t _fitting(const arena_t *arena, size_t from, size_t size, size_t alignment)
    {
        uintptr_t base = reinterpret_cast<uintptr_t>(arena->buffer);
        uintptr_t first = base + from;
        size_t at = ((first + alignment - 1) & ~static_cast<uintptr_t>(alignment - 1)) - base;
        return at > arena->capacity || size > arena->capacity - at ? SIZE_MAX : at;
    }

    static void *_arena_allocate(void *user_data, size_t size, size_t alignment)
    {
        arena_t *arena = static_cast<arena_t *>(user_data);
        size_t at = _fitting(arena, arena->used, size, alignment);
        if (at == SIZE_MAX)
        {
            return nullptr;
        }
        arena->last = at;
        arena->used = at + size;
        return arena->buffer + at;
    }

    static void *_arena_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
    {
        arena_t *arena = static_cast<arena_t *>(user_data);
        size_t at = static_cast<size_t>(static_cast<uint8_t *>(pointer) - arena->buffer);
        if (at == arena->last && at + old_size == arena->used)
        {
            if (new_size > arena->capacity - at)
            {
                return nullptr;
            }
            arena->used = at + new_size;
            return pointer;
        }
        void *moved = _arena_allocate(arena, new_size, alignment);
        if (moved != nullptr)
        {
            memcpy(moved, pointer, old_size < new_size ? old_size : new_size);
        }
        return moved;
    }

    static void _arena_free(void *user_data, void *pointer, size_t size, size_t alignment)
    {
        PYCO_SCRIPT_UNUSED(user_data); // nothing is given back before a reset
        PYCO_SCRIPT_UNUSED(pointer);
        PYCO_SCRIPT_UNUSED(size);
        PYCO_SCRIPT_UNUSED(alignment);
    }

    void initialize(arena_t *arena, void *buffer, size_t capacity)
    {
        *arena = {
            .allocator = {.allocate = _arena_allocate, .reallocate = _arena_reallocate, .free = _arena_free, .user_data = arena},
            .buffer = static_cast<uint8_t *>(buffer),
            .capacity = buffer != nullptr ? capacity : 0,
            .used = 0,
            .last = SIZE_MAX,
        };
    }

    const allocator_t *allocator_of(arena_t *arena)
    {
        return &arena->allocator;
    }

    void reset(arena_t *arena)
    {
        arena->used = 0;
        arena->last = SIZE_MAX;
    }
} // namespace pyco_script
