#pragma once
// internal.h - the seams between Pyco Script's modules: what several of them share and no host sees. The library's
// sources include it as "../internal.h", and the test suites as <pyco-script/src/internal.h>.
//
// It holds the three macros every module uses, and the core module's allocation: the wrappers every allocation goes
// through, arenas, and the tracking allocator tests run under. The core module's containers follow, from
// core/containers.h. The macros are macros only because the preprocessor is needed: PYCO_SCRIPT_ASSERT for __FILE__,
// __LINE__ and the condition's text, PYCO_SCRIPT_COUNT_OF for an unevaluated operand that works on any array in a
// constant expression, and PYCO_SCRIPT_UNUSED so the reason stands where the value is marked.

#include <pyco-script/pyco_script.h>

// The build defines PYCO_SCRIPT_ASSERTS as 0 or 1 for every Pyco Script target (cmake/pyco_script_flags.cmake). Without
// it every assert would silently be compiled one way, so its absence is an error.
#if !defined(PYCO_SCRIPT_ASSERTS)
#error "PYCO_SCRIPT_ASSERTS must be defined to 0 or 1 by the build (cmake/pyco_script_flags.cmake)"
#endif

// Whether this is a build with the address sanitizer, which the compiler alone says.
#if defined(__SANITIZE_ADDRESS__)
#define PYCO_SCRIPT_ADDRESS_SANITIZED 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define PYCO_SCRIPT_ADDRESS_SANITIZED 1
#endif
#endif
#if !defined(PYCO_SCRIPT_ADDRESS_SANITIZED)
#define PYCO_SCRIPT_ADDRESS_SANITIZED 0
#endif

#if PYCO_SCRIPT_ADDRESS_SANITIZED
// The sanitizer's own two, declared as its interface header does, so no module includes a header of the compiler's.
extern "C" void __asan_poison_memory_region(const volatile void *memory, size_t size);
extern "C" void __asan_unpoison_memory_region(const volatile void *memory, size_t size);
#endif

namespace pyco_script
{
    // What a failed PYCO_SCRIPT_ASSERT does: one line on stderr naming the place and the condition, then a trap. There
    // is no handler to install: a failed assert is a bug in Pyco Script, and a handler would be global mutable state
    // (D8).
    [[noreturn]] void _assert_failed(const char *file, int32_t line, const char *condition, const char *message);

    // Never defined: PYCO_SCRIPT_COUNT_OF only takes the size of its result. Binding a reference to an array of N
    // elements is what refuses a pointer, which `sizeof(a) / sizeof(a[0])` would accept and miscount.
    template <typename T, size_t N>
    char (&_count_of(T (&array)[N]))[N];

    namespace core
    {
        constexpr bool is_power_of_two(size_t value)
        {
            return value != 0 && (value & (value - 1)) == 0;
        }

        // A configuration copy (pyco_script_config.h) may change these; what the code below relies on is checked here.
        static_assert(is_power_of_two(DEFAULT_ALIGNMENT) && is_power_of_two(MAXIMUM_ALIGNMENT), "Pyco Script's alignments must be powers of two");
        static_assert(DEFAULT_ALIGNMENT >= alignof(void *) && DEFAULT_ALIGNMENT <= MAXIMUM_ALIGNMENT, "DEFAULT_ALIGNMENT must fit a pointer and MAXIMUM_ALIGNMENT");
        static_assert(is_power_of_two(HEAP_MALLOC_ALIGNMENT) && HEAP_MALLOC_ALIGNMENT >= alignof(void *) && HEAP_MALLOC_ALIGNMENT <= MAXIMUM_ALIGNMENT, "HEAP_MALLOC_ALIGNMENT must be a power of two from a pointer's alignment to MAXIMUM_ALIGNMENT");
        static_assert(ARENA_FIRST_CHUNK_SIZE >= 1024 && ARENA_FIRST_CHUNK_SIZE <= ARENA_LARGEST_CHUNK_SIZE, "an arena's chunk sizes must grow from at least 1 KiB");
        static_assert(VM_RECURSION_LIMIT >= 1 && VM_RECURSION_LIMIT <= UINT32_MAX / 256 - 1, "the VM's recursion limit must allow the entry, and its frames' registers must be countable");
        static_assert(VM_NESTED_ENTRIES >= 1, "the VM must let one entry of a context run");
        static_assert(VM_REGISTER_CAPACITY >= 1, "the VM's first register stack must hold a register");

        // ---- allocation (core/allocator.cpp) ------------------------------------------------------------------------

        // The only way the library allocates. A null allocator is the heap (pyco_script.h). They assert the allocator
        // contract, apply DEFAULT_ALIGNMENT, refuse a size so large that rounding it would overflow (returning 0, as
        // for any failure), and copy when the allocator has no `reallocate`. `reallocate` of a null pointer with an
        // old size of 0 allocates; `free` of a null pointer does nothing.
        void *allocate(const allocator_t *allocator, size_t size, size_t alignment = DEFAULT_ALIGNMENT);
        void *reallocate(const allocator_t *allocator, void *pointer, size_t old_size, size_t new_size, size_t alignment = DEFAULT_ALIGNMENT);
        void free(const allocator_t *allocator, void *pointer, size_t size, size_t alignment = DEFAULT_ALIGNMENT);
        // How many allocations, reallocations and frees, process-wide, took the heap by a null allocator: a case gives
        // every allocator explicitly and holds this unchanged, so no site that defaults to the heap escapes it (AQ128).
        // Defined only where the tests are built (PYCO_SCRIPT_TEST_HOOKS, AQ507).
        uint64_t heap_defaults();

        // ---- memory no block holds ----------------------------------------------------------------------------------

        // The address sanitizer guards what malloc hands out. An allocator of ours that takes a block from its parent
        // and hands out parts of it knows the bytes that no part holds, and tells the sanitizer of them: they are
        // poisoned, so an access there stops the program, as one past the end of a block of malloc's does (AQ586).
        // Whoever poisons memory unpoisons it before writing there itself and before the parent has it back.
        //
        // The sanitizer keeps, for every 8 bytes, how many of them from the first on may be used. So a poisoned region
        // holds to the byte where it begins, and a part that begins on a multiple of 8 opens no byte before it. Both
        // functions do nothing in a build without the sanitizer.
        inline void poison([[maybe_unused]] const void *memory, [[maybe_unused]] size_t size)
        {
#if PYCO_SCRIPT_ADDRESS_SANITIZED
            __asan_poison_memory_region(memory, size);
#endif
        }

        inline void unpoison([[maybe_unused]] const void *memory, [[maybe_unused]] size_t size)
        {
#if PYCO_SCRIPT_ADDRESS_SANITIZED
            __asan_unpoison_memory_region(memory, size);
#endif
        }

        // ---- arenas (core/arena.cpp) --------------------------------------------------------------------------------

        // Bump allocation in chunks taken from a parent allocator. Nothing is freed on its own: an arena gives memory
        // back by rewinding to a marker, by resetting, and by being destroyed. Chunks are never moved, so an allocation
        // never moves either. `arena_t arena = {}` is a valid empty arena over the heap with the default chunk sizes;
        // `{.parent = allocator}` names another parent.
        //
        // An arena is neither moved nor copied once allocator_of has been called: the view it returns points at it.
        //
        // In a build with the address sanitizer every byte of its chunks that no live block holds is poisoned, and a
        // gap of such bytes follows each block, so an access past a block's end, or of a block that a rewind, a free
        // or a move gave back, stops the program.
        struct arena_chunk_t;

        struct arena_t
        {
            const allocator_t *parent; // 0 = the heap
            size_t first_chunk_size;   // 0 = ARENA_FIRST_CHUNK_SIZE
            size_t largest_chunk_size; // 0 = ARENA_LARGEST_CHUNK_SIZE
            arena_chunk_t *_current;   // the chunk allocations come from; its `_previous` chain holds the earlier ones
            arena_chunk_t *_spare;     // chunks a rewind released, kept for reuse until trim or destroy
            size_t _offset;            // bytes of the current chunk's data in use
            size_t _next_chunk_size;   // the size of the next chunk taken from the parent; 0 = not started
            size_t _floor;             // the position of the most recent mark, set back by rewind (allocator_of)
            allocator_t _view;         // what allocator_of returns the address of
        };

        // A position in an arena, to rewind to.
        struct arena_marker_t
        {
            arena_chunk_t *_chunk;
            size_t _offset;
            size_t _position;
        };

        void *allocate(arena_t *arena, size_t size, size_t alignment = DEFAULT_ALIGNMENT);
        arena_marker_t mark(arena_t *arena);
        // Gives back everything allocated since `marker` was taken. Rewinding to a marker that a later rewind already
        // went past is an assert. The chunks it releases stay with the arena for reuse, so an arena rewound per frame
        // or per job settles at no parent calls at all; with asserts on, the memory given back is filled with 0xDD.
        void rewind(arena_t *arena, arena_marker_t marker);
        void reset(arena_t *arena);   // rewinds to the start
        void trim(arena_t *arena);    // returns the chunks kept for reuse to the parent
        void destroy(arena_t *arena); // returns every chunk to the parent; the arena keeps its configuration
        // The arena as an allocator, for containers that live in it: `free` does nothing, and `reallocate` grows the
        // arena's most recent allocation in place when its chunk has room and it was made after the most recent mark
        // (a block from before a mark, grown in place, would be partly given back by a rewind to it), and shrinks any
        // block in place without giving memory back. The view is the arena's own, so it lives exactly as long as the
        // arena: a container can hold the pointer for as long as it holds memory from the arena.
        const allocator_t *allocator_of(arena_t *arena);

        // ---- the tracking allocator (core/tracking_allocator.cpp) ---------------------------------------------------

        // Wraps a parent and checks every call made through it: what it records is reported, never trapped on, so a
        // test that misuses memory fails with a report instead of crashing. Every test case runs under one. It is
        // not thread-safe, and like an arena it is neither moved nor copied once allocator_of has been called.
        //
        // The guard after a block shows a write there once the block is checked. In a build with the address sanitizer
        // it is poisoned too, so a read there, or a write, stops the program where it is made. What nothing wrote yet
        // is filled, a new block and what a growth adds, so a read of it is no zero by chance.
        enum class tracking_error_kind_t : uint32_t
        {
            none = 0,
            unknown_free,       // a free of a pointer that is not live here: freed twice, or never allocated here
            unknown_reallocate, // the same for a reallocate
            size_mismatch,      // a free or reallocate whose size is not the block's
            alignment_mismatch, // the same for the alignment
            guard_damaged,      // the 16 bytes after a block were written: an overrun
        };

        struct tracking_error_t
        {
            tracking_error_kind_t kind;
            uint64_t sequence; // the block's allocation number; 0 when the pointer is unknown
            size_t size;       // the block's size and alignment, when it is known
            size_t alignment;
            size_t given; // for a mismatch, the size or alignment the call gave
        };

        struct tracking_leak_t
        {
            uint64_t sequence;
            size_t size;
            size_t alignment;
        };

        constexpr uint32_t TRACKING_KEPT_ERRORS = 16; // the first errors are kept in full; the rest are counted
        constexpr size_t TRACKING_GUARD_SIZE = 16;

        struct tracking_record_t;

        struct tracking_allocator_t
        {
            const allocator_t *parent; // 0 = the heap
            uint64_t fail_at;          // 0 = never; otherwise the allocation with this number (counting from 1) returns 0
            uint64_t break_at;         // 0 = never; otherwise that allocation traps, so a debugger shows who made it
            size_t limit_bytes;        // 0 = none; otherwise one that would take the live bytes past it returns 0
#if PYCO_SCRIPT_MOVED_BELOW
            // The setting's moves (core/containers.h) numbered, and refused, as an allocation is. Otherwise they are
            // not, and none is made while `fail_at` is ahead.
            bool counts_moves;
#endif
            tracking_record_t *_records;
            uint32_t _capacity;
            uint32_t _live;
            uint64_t _sequence;
            size_t _live_bytes;
            size_t _peak_bytes;
            uint64_t _past_limit;
            uint64_t _refused; // the allocations refused otherwise: at fail_at, or by the parent
            tracking_error_t _errors[TRACKING_KEPT_ERRORS];
            uint32_t _error_count;
            allocator_t _view; // what allocator_of returns the address of
        };

        const allocator_t *allocator_of(tracking_allocator_t *tracking); // the tracker's own view, as an arena's

        uint32_t live_count(const tracking_allocator_t *tracking);
        size_t live_bytes(const tracking_allocator_t *tracking);
        size_t peak_bytes(const tracking_allocator_t *tracking);
        uint64_t allocation_count(const tracking_allocator_t *tracking); // every allocate and reallocate made, failed ones included
        uint64_t past_limit(const tracking_allocator_t *tracking);       // those refused by `limit_bytes`
        uint64_t refused_count(const tracking_allocator_t *tracking);    // those refused otherwise, at fail_at or by the parent
        // The live blocks, in allocation order, up to `capacity` of them; returns how many there are in all.
        uint32_t leaks(const tracking_allocator_t *tracking, tracking_leak_t *leaks, uint32_t capacity);
        uint32_t error_count(const tracking_allocator_t *tracking);                   // every error, kept or not
        tracking_error_t error(const tracking_allocator_t *tracking, uint32_t index); // index < min(error_count, TRACKING_KEPT_ERRORS)
        void check(tracking_allocator_t *tracking);                                   // checks every live block's guard, recording any damage
        void destroy(tracking_allocator_t *tracking);                                 // returns the live blocks to the parent and frees the table
    } // namespace core
} // namespace pyco_script

// Checks an invariant of Pyco Script's own code. The condition is always compiled, so it type-checks and counts as a
// use in every build, but it is evaluated only when PYCO_SCRIPT_ASSERTS is 1: in release it costs nothing. `message` is
// a string literal saying what should have held. A static function that only asserts call is never emitted with asserts
// off, which clang reports (-Wunneeded-internal-declaration): mark that function [[maybe_unused]], with the reason.
#define PYCO_SCRIPT_ASSERT(condition, message)                                          \
    do                                                                                  \
    {                                                                                   \
        if constexpr (PYCO_SCRIPT_ASSERTS != 0)                                         \
        {                                                                               \
            if (!(condition))                                                           \
            {                                                                           \
                ::pyco_script::_assert_failed(__FILE__, __LINE__, #condition, message); \
            }                                                                           \
        }                                                                               \
    } while (0)

// The number of elements of an array, as a uint32_t constant expression. A pointer does not compile.
#define PYCO_SCRIPT_COUNT_OF(array) (static_cast<uint32_t>(sizeof(::pyco_script::_count_of(array))))

// Marks a value as deliberately unused, with the reason written beside it.
#define PYCO_SCRIPT_UNUSED(value) static_cast<void>(value)

// A point no run reaches, by an invariant the code asserts just before it, so the compiler may assume it and drop
// what would lead there, a switch's range check. Write the reason beside it.
#if defined(_MSC_VER)
#define PYCO_SCRIPT_UNREACHABLE() __assume(0)
#else
#define PYCO_SCRIPT_UNREACHABLE() __builtin_unreachable()
#endif

// Keeps a function out of its callers. Cold code, such as a diagnostic's, then takes no room in the frames of a
// recursive descent that calls it, whose stack is bounded and measured (plans/003 02 R4).
#if defined(_MSC_VER)
#define PYCO_SCRIPT_NOINLINE __declspec(noinline)
#else
#define PYCO_SCRIPT_NOINLINE __attribute__((noinline))
#endif

// Puts a function into its callers: a small step every call or every instruction takes, whose call would cost more
// than its body (plans/005-data 06 R27).
#if defined(_MSC_VER)
#define PYCO_SCRIPT_INLINE __forceinline
#else
#define PYCO_SCRIPT_INLINE inline __attribute__((always_inline))
#endif

// ---- the 128-bit product and the leading-zero count ----------------------------------------------------------------
// The hash and the float conversions need the full product of two 64-bit integers. A compiler's 128-bit type is used
// only where the target multiplies 64 by 64 bits in hardware; elsewhere (32-bit x86 and ARM, wasm32) the type would be
// a call into a compiler helper such as __multi3, which the dependency check refuses, so the product is built from four
// 32-bit ones there.
#if defined(__SIZEOF_INT128__) && UINTPTR_MAX == UINT64_MAX
#define PYCO_SCRIPT_NATIVE_MULTIPLY_128 1
#elif defined(_MSC_VER) && defined(_M_X64)
#define PYCO_SCRIPT_NATIVE_MULTIPLY_128 2
#else
#define PYCO_SCRIPT_NATIVE_MULTIPLY_128 0
#endif
#if defined(_MSC_VER)
#include <intrin.h>
#endif

namespace pyco_script
{
    namespace core
    {
        struct uint128_t
        {
            uint64_t low;
            uint64_t high;
        };

        // The same bits as the native product on every target; the suite compares the two where both exist.
        constexpr uint128_t multiply_128_portable(uint64_t first, uint64_t second)
        {
            uint64_t first_low = first & 0xFFFFFFFFu;
            uint64_t first_high = first >> 32;
            uint64_t second_low = second & 0xFFFFFFFFu;
            uint64_t second_high = second >> 32;
            uint64_t low_low = first_low * second_low;
            uint64_t low_high = first_low * second_high;
            uint64_t high_low = first_high * second_low;
            uint64_t high_high = first_high * second_high;
            uint64_t middle = (low_low >> 32) + (low_high & 0xFFFFFFFFu) + (high_low & 0xFFFFFFFFu);
            return {.low = (middle << 32) | (low_low & 0xFFFFFFFFu), .high = high_high + (low_high >> 32) + (high_low >> 32) + (middle >> 32)};
        }

        inline uint128_t multiply_128(uint64_t first, uint64_t second)
        {
#if PYCO_SCRIPT_NATIVE_MULTIPLY_128 == 1
            __extension__ typedef unsigned __int128 native_t;
            native_t product = static_cast<native_t>(first) * second;
            return {.low = static_cast<uint64_t>(product), .high = static_cast<uint64_t>(product >> 64)};
#elif PYCO_SCRIPT_NATIVE_MULTIPLY_128 == 2
            uint64_t high = 0;
            uint64_t low = _umul128(first, second, &high);
            return {.low = low, .high = high};
#else
            return multiply_128_portable(first, second);
#endif
        }

        // The count of a 64-bit value's leading zero bits, 64 for zero: the float conversions' normalizing shift and
        // the float transcendentals' reduction (AQ316, D8: no builtin where a compiler lacks it). The same count as the
        // native instruction's; the suite compares the two where both exist.
        constexpr uint32_t leading_zeros_portable(uint64_t value)
        {
            uint32_t count = 0;
            for (uint64_t bit = uint64_t{1} << 63; bit != 0 && (value & bit) == 0; bit >>= 1)
            {
                count++;
            }
            return count;
        }

        inline uint32_t leading_zeros(uint64_t value)
        {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_ARM64))
            unsigned long index = 0;
            return _BitScanReverse64(&index, value) ? 63 - static_cast<uint32_t>(index) : 64;
#elif defined(__GNUC__) || defined(__clang__)
            return value == 0 ? 64 : static_cast<uint32_t>(__builtin_clzll(value));
#else
            return leading_zeros_portable(value);
#endif
        }

        // The count of a 64-bit value's trailing zero bits, 64 for zero: the register sets' lowest member (codegen's
        // allocation, the bytecode verifier's carry; AQ319, D8). The same count as the native instruction's; the suite
        // compares the two where both exist.
        constexpr uint32_t trailing_zeros_portable(uint64_t value)
        {
            uint32_t count = 0;
            for (uint64_t bit = 1; bit != 0 && (value & bit) == 0; bit <<= 1)
            {
                count++;
            }
            return count;
        }

        inline uint32_t trailing_zeros(uint64_t value)
        {
#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_ARM64))
            unsigned long index = 0;
            return _BitScanForward64(&index, value) ? static_cast<uint32_t>(index) : 64;
#elif defined(__GNUC__) || defined(__clang__)
            return value == 0 ? 64 : static_cast<uint32_t>(__builtin_ctzll(value));
#else
            return trailing_zeros_portable(value);
#endif
        }
    } // namespace core
} // namespace pyco_script

// The containers use the allocation functions and PYCO_SCRIPT_ASSERT above, so they come next; text uses the
// containers, numbers use text, and the scalars use the 128-bit product and numbers' decimals.
#include "core/containers.h"
#include "core/text.h"
#include "core/numbers.h"
#include "core/scalars.h"
#include "core/evaluate.h"
#include "core/vectors.h"
#include "core/elements.h"
#include "core/math.h"
#include "core/lanes.h"
#include "core/dominators.h"
#include "core/narrow.h"
