// core/arena.cpp - arenas (pyco-script/src/internal.h): bump allocation in chunks from a parent allocator, given back
// by rewinding, resetting or destroying, never one allocation at a time.
//
// The chunks in use form a chain from the current one back through `_previous`. A rewind moves the chunks after its
// marker's to the spare list, from which the next chunks are taken before the parent is asked again, so an arena
// rewound at the end of every frame or job stops calling its parent once it has grown to what a frame needs.
//
// With the address sanitizer (AQ586) a chunk's data is poisoned whole when the parent gives it, a block is unpoisoned
// when it is handed out, and what a shrink, a move, a free or a rewind gives back is poisoned again. The offset is then
// past a gap after the last block, at a multiple of 8, so no two blocks touch, and each begins where the sanitizer can
// tell it from the bytes before it.

#include "../internal.h"

#include <string.h>

namespace pyco_script
{
    namespace core
    {
        struct arena_chunk_t
        {
            arena_chunk_t *_previous; // the chunk in use before this one, or the next spare
            size_t _size;             // bytes taken from the parent, this header included
            size_t _used;             // bytes of data in use when the arena moved on to a later chunk
            size_t _start;            // the arena's running position at this chunk's first byte of data
        };

        // The header is rounded to DEFAULT_ALIGNMENT, so data starts as aligned as the chunk is.
        constexpr size_t _HEADER_SIZE = (sizeof(arena_chunk_t) + DEFAULT_ALIGNMENT - 1) & ~(DEFAULT_ALIGNMENT - 1);

        // Released memory is filled with this when asserts are on, so a use after a rewind reads garbage a test sees
        // rather than stale data that happens to work.
        constexpr uint8_t _RELEASED_FILL = 0xDD;

        // The bytes no block may take after each block, at least: none but in a build with the address sanitizer.
        constexpr size_t _GAP = PYCO_SCRIPT_ADDRESS_SANITIZED ? 16 : 0;

        static uint8_t *_data(arena_chunk_t *chunk)
        {
            return reinterpret_cast<uint8_t *>(chunk) + _HEADER_SIZE;
        }

        static size_t _capacity(const arena_chunk_t *chunk)
        {
            return chunk->_size - _HEADER_SIZE;
        }

        static size_t _position(const arena_t *arena)
        {
            return arena->_current ? arena->_current->_start + arena->_offset : 0;
        }

        static void _fill_released(uint8_t *bytes, size_t count)
        {
            if constexpr (PYCO_SCRIPT_ASSERTS != 0)
            {
                core::unpoison(bytes, count); // the gaps between the blocks there
                memset(bytes, _RELEASED_FILL, count);
            }
            core::poison(bytes, count);
        }

        // Where the next block may begin after one that ends at `end`, both offsets into the current chunk's data: past
        // the gap, or at the chunk's end when that is nearer.
        static size_t _after(const arena_t *arena, size_t end)
        {
            if constexpr (_GAP == 0)
            {
                PYCO_SCRIPT_UNUSED(arena); // only a gap is held to the chunk
                return end;
            }
            else
            {
                size_t capacity = _capacity(arena->_current);
                size_t next = (end + _GAP + 7) & ~size_t{7};
                return next < capacity ? next : capacity;
            }
        }

        // Where an allocation of `size` at `alignment` would end in the current chunk, as an offset into its data, or
        // 0 when it does not fit (an allocation never ends at offset 0, since its size is at least 1).
        static size_t _fit(const arena_t *arena, size_t size, size_t alignment, size_t *start)
        {
            arena_chunk_t *chunk = arena->_current;
            if (!chunk)
            {
                return 0;
            }
            uintptr_t data = reinterpret_cast<uintptr_t>(_data(chunk));
            uintptr_t at = (data + arena->_offset + alignment - 1) & ~static_cast<uintptr_t>(alignment - 1);
            size_t offset = static_cast<size_t>(at - data);
            if (offset > _capacity(chunk) || size > _capacity(chunk) - offset)
            {
                return 0;
            }
            *start = offset;
            return offset + size;
        }

        // Makes `chunk` the current one, after the chain in use.
        static void _push(arena_t *arena, arena_chunk_t *chunk)
        {
            if (arena->_current)
            {
                arena->_current->_used = arena->_offset;
            }
            chunk->_start = _position(arena);
            chunk->_previous = arena->_current;
            chunk->_used = 0;
            arena->_current = chunk;
            arena->_offset = 0;
        }

        // A chunk that can hold `size` at `alignment`: a spare if one is big enough, otherwise a new one from the
        // parent. Returns false, changing nothing, when the parent has none to give.
        static bool _grow(arena_t *arena, size_t size, size_t alignment)
        {
            // The worst case wastes alignment - 1 bytes before the block.
            if (size > SIZE_MAX - alignment - _HEADER_SIZE)
            {
                return false;
            }
            size_t needed = size + alignment - 1;
            arena_chunk_t **link = &arena->_spare;
            while (*link)
            {
                if (_capacity(*link) >= needed)
                {
                    arena_chunk_t *spare = *link;
                    *link = spare->_previous;
                    _push(arena, spare);
                    return true;
                }
                link = &(*link)->_previous;
            }
            size_t first = arena->first_chunk_size ? arena->first_chunk_size : ARENA_FIRST_CHUNK_SIZE;
            size_t largest = arena->largest_chunk_size ? arena->largest_chunk_size : ARENA_LARGEST_CHUNK_SIZE;
            size_t next = arena->_next_chunk_size ? arena->_next_chunk_size : first;
            bool dedicated = needed + _HEADER_SIZE > largest;
            size_t chunk_size = dedicated ? needed + _HEADER_SIZE : (needed + _HEADER_SIZE > next ? needed + _HEADER_SIZE : next);
            void *memory = core::allocate(arena->parent, chunk_size, DEFAULT_ALIGNMENT);
            if (!memory)
            {
                return false;
            }
            arena_chunk_t *chunk = static_cast<arena_chunk_t *>(memory);
            chunk->_size = chunk_size;
            core::poison(_data(chunk), _capacity(chunk));
            _push(arena, chunk);
            if (!dedicated)
            {
                arena->_next_chunk_size = next > largest / 2 ? largest : next * 2;
            }
            else if (!arena->_next_chunk_size)
            {
                arena->_next_chunk_size = next;
            }
            return true;
        }

        void *allocate(arena_t *arena, size_t size, size_t alignment)
        {
            PYCO_SCRIPT_ASSERT(size > 0, "Pyco Script never allocates 0 bytes");
            PYCO_SCRIPT_ASSERT(is_power_of_two(alignment) && alignment <= MAXIMUM_ALIGNMENT, "an alignment is a power of two up to MAXIMUM_ALIGNMENT");
            size_t start = 0;
            size_t end = _fit(arena, size, alignment, &start);
            if (!end)
            {
                if (!_grow(arena, size, alignment))
                {
                    return nullptr;
                }
                end = _fit(arena, size, alignment, &start);
                PYCO_SCRIPT_ASSERT(end != 0, "a chunk made for a request holds it");
            }
            arena->_offset = _after(arena, end);
            uint8_t *block = _data(arena->_current) + start;
            core::unpoison(block, size);
            return block;
        }

        arena_marker_t mark(arena_t *arena)
        {
            arena_marker_t marker = {._chunk = arena->_current, ._offset = arena->_offset, ._position = _position(arena)};
            arena->_floor = marker._position;
            return marker;
        }

        // Whether `marker` still names a place in the arena's chain: its chunk is in use, unchanged since the marker
        // was taken. A chunk released and reused has a new start, which is how a marker from before a rewind that
        // went past it is told apart.
        [[maybe_unused]] static bool _valid(const arena_t *arena, const arena_marker_t &marker) // only asserts call this
        {
            if (marker._position > _position(arena))
            {
                return false;
            }
            if (!marker._chunk)
            {
                return marker._position == 0;
            }
            for (const arena_chunk_t *chunk = arena->_current; chunk; chunk = chunk->_previous)
            {
                if (chunk == marker._chunk)
                {
                    return chunk->_start + marker._offset == marker._position;
                }
            }
            return false;
        }

        void rewind(arena_t *arena, arena_marker_t marker)
        {
            PYCO_SCRIPT_ASSERT(_valid(arena, marker), "rewinding to a marker this arena has already gone back past");
            // The chunks after the marker's go to the spare list. They are pushed from the newest back, so the one
            // right after the marker's ends up first, and is the first the arena takes again.
            size_t used = arena->_offset;
            while (arena->_current != marker._chunk)
            {
                arena_chunk_t *chunk = arena->_current;
                _fill_released(_data(chunk), used);
                arena->_current = chunk->_previous;
                used = arena->_current ? arena->_current->_used : 0;
                chunk->_previous = arena->_spare;
                arena->_spare = chunk;
            }
            if (arena->_current)
            {
                _fill_released(_data(arena->_current) + marker._offset, used - marker._offset);
            }
            arena->_offset = marker._offset;
            // Every marker still valid is at or before this one, so it is the floor again.
            arena->_floor = marker._position;
        }

        void reset(arena_t *arena)
        {
            rewind(arena, {});
        }

        void trim(arena_t *arena)
        {
            while (arena->_spare)
            {
                arena_chunk_t *chunk = arena->_spare;
                arena->_spare = chunk->_previous;
                core::unpoison(_data(chunk), _capacity(chunk));
                core::free(arena->parent, chunk, chunk->_size, DEFAULT_ALIGNMENT);
            }
        }

        void destroy(arena_t *arena)
        {
            reset(arena);
            trim(arena);
            // The view stays: containers may still hold it, and the arena it points at is still a valid empty one.
            *arena = {.parent = arena->parent, .first_chunk_size = arena->first_chunk_size, .largest_chunk_size = arena->largest_chunk_size, ._view = arena->_view};
        }

        static void *_arena_allocate(void *user_data, size_t size, size_t alignment)
        {
            return allocate(static_cast<arena_t *>(user_data), size, alignment);
        }

        static void *_arena_reallocate(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment)
        {
            arena_t *arena = static_cast<arena_t *>(user_data);
            // Shrinking keeps the block where it is and gives nothing back: only a rewind moves an arena's position
            // back, which is what keeps every marker taken since valid.
            if (new_size <= old_size)
            {
                core::poison(static_cast<uint8_t *>(pointer) + new_size, old_size - new_size);
                return pointer;
            }
            // Growing happens in place when the block is the arena's most recent allocation, its chunk has room, and
            // it starts at or after the floor: a block from before the most recent mark, grown in place, would end
            // past the mark, and a rewind to it would give its end back while the block is still in use. Compared as
            // addresses, since the block may be in any chunk.
            if (arena->_current)
            {
                uintptr_t data = reinterpret_cast<uintptr_t>(_data(arena->_current));
                uintptr_t block = reinterpret_cast<uintptr_t>(pointer);
                size_t at = static_cast<size_t>(block - data);
                bool last = block >= data && at < arena->_offset && _after(arena, at + old_size) == arena->_offset;
                if (last && arena->_current->_start + at >= arena->_floor && new_size <= _capacity(arena->_current) - at)
                {
                    arena->_offset = _after(arena, at + new_size);
                    core::unpoison(pointer, new_size);
                    return pointer;
                }
            }
            void *moved = allocate(arena, new_size, alignment);
            if (!moved)
            {
                return nullptr;
            }
            memcpy(moved, pointer, old_size < new_size ? old_size : new_size);
            core::poison(pointer, old_size);
            return moved;
        }

        static void _arena_free(void *user_data, void *pointer, size_t size, size_t alignment)
        {
            // An arena gives memory back only when it rewinds, but the block is no one's from here on.
            core::poison(pointer, size);
            PYCO_SCRIPT_UNUSED(user_data);
            PYCO_SCRIPT_UNUSED(alignment);
        }

        const allocator_t *allocator_of(arena_t *arena)
        {
            arena->_view = {.allocate = _arena_allocate, .reallocate = _arena_reallocate, .free = _arena_free, .user_data = arena};
            return &arena->_view;
        }
    } // namespace core
} // namespace pyco_script
