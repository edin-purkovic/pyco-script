// core/allocator.cpp - the wrappers every allocation in the library goes through (pyco-script/src/internal.h): the null
// allocator meaning the heap, the default alignment, the contract's asserts, the overflow refusal, and the copy for an
// allocator that has no `reallocate`. The allocators themselves are core/heap_allocator.cpp, core/arena.cpp and
// core/tracking_allocator.cpp.

#include "../internal.h"

#include "atomic.h"

#include <string.h>

namespace pyco_script
{
    namespace core
    {
#if PYCO_SCRIPT_TEST_HOOKS
        // The tests' count (AQ128), the library's one static mutable state, compiled in only where the tests are built
        // (AQ507).
        static uint64_t _heap_defaults = 0;

        uint64_t heap_defaults()
        {
            return load_relaxed(&_heap_defaults);
        }
#endif

        static const allocator_t *_resolved(const allocator_t *allocator)
        {
#if PYCO_SCRIPT_TEST_HOOKS
            if (allocator == nullptr)
            {
                add_relaxed(&_heap_defaults, 1);
            }
#endif
            const allocator_t *resolved = allocator ? allocator : heap_allocator();
            PYCO_SCRIPT_ASSERT(resolved->allocate && resolved->free, "an allocator must have allocate and free");
            return resolved;
        }

        // Whether a request is within the contract. A size so large that adding the alignment to it would overflow is
        // a request no allocator could serve, and is refused like any other failure rather than passed on wrapped.
        static bool _acceptable(size_t size, size_t alignment)
        {
            PYCO_SCRIPT_ASSERT(size > 0, "Pyco Script never allocates 0 bytes");
            PYCO_SCRIPT_ASSERT(is_power_of_two(alignment) && alignment <= MAXIMUM_ALIGNMENT, "an alignment is a power of two up to MAXIMUM_ALIGNMENT");
            return size <= SIZE_MAX - alignment;
        }

        // What an allocator gave, held to its half of the contract: a block aligned as asked, or 0. A host's that
        // ignores the alignment would otherwise put a type where it can't stand, with nothing to show for it.
        static void *_given(void *block, size_t alignment)
        {
            PYCO_SCRIPT_ASSERT((reinterpret_cast<uintptr_t>(block) & (alignment - 1)) == 0, "an allocator gives a block aligned as it was asked to");
            return block;
        }

        void *allocate(const allocator_t *allocator, size_t size, size_t alignment)
        {
            if (!_acceptable(size, alignment))
            {
                return nullptr;
            }
            const allocator_t *resolved = _resolved(allocator);
            return _given(resolved->allocate(resolved->user_data, size, alignment), alignment);
        }

        void *reallocate(const allocator_t *allocator, void *pointer, size_t old_size, size_t new_size, size_t alignment)
        {
            if (!pointer)
            {
                PYCO_SCRIPT_ASSERT(old_size == 0, "reallocating nothing has an old size of 0");
                return allocate(allocator, new_size, alignment);
            }
            PYCO_SCRIPT_ASSERT(old_size > 0, "a block has the size it was allocated with");
            if (!_acceptable(new_size, alignment))
            {
                return nullptr;
            }
            const allocator_t *resolved = _resolved(allocator);
            if (resolved->reallocate)
            {
                return _given(resolved->reallocate(resolved->user_data, pointer, old_size, new_size, alignment), alignment);
            }
            // No reallocate: a new block, the bytes both sizes hold, then the old block freed. On failure the old block
            // is untouched, as a reallocate's would be.
            void *moved = _given(resolved->allocate(resolved->user_data, new_size, alignment), alignment);
            if (!moved)
            {
                return nullptr;
            }
            memcpy(moved, pointer, old_size < new_size ? old_size : new_size);
            resolved->free(resolved->user_data, pointer, old_size, alignment);
            return moved;
        }

        void free(const allocator_t *allocator, void *pointer, size_t size, size_t alignment)
        {
            if (!pointer)
            {
                return;
            }
            PYCO_SCRIPT_ASSERT(size > 0, "a block has the size it was allocated with");
            const allocator_t *resolved = _resolved(allocator);
            resolved->free(resolved->user_data, pointer, size, alignment);
        }
    } // namespace core
} // namespace pyco_script
