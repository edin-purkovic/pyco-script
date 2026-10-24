#pragma once
// pyco.h - Pyco's public API: the one header a program that embeds Pyco includes.
//
// So far it holds the types the rest of the API is written in, and the allocator interface through which every byte
// Pyco uses is allocated. Everything else in the library is internal (pyco/src/internal.h), and nothing here depends
// on how the library was built: the public header holds no asserts and no build-dependent definitions.

#include <stdint.h>
#include <stddef.h>
#include <float.h>
#include <pyco_config.h> // by name, never by relative path: PYCO_CONFIG_DIRECTORY decides which copy this is

namespace pyco
{
    using float32_t = float;
    using float64_t = double;

    // Pyco's float and float64 are IEEE 754 binary32 and binary64 (docs/language/03), and the VM computes them with the
    // host compiler's float and double. A compiler whose float types are anything else can't give the results the
    // specification promises, so it doesn't build Pyco.
    static_assert(FLT_RADIX == 2, "Pyco needs binary floating point");
    static_assert(FLT_MANT_DIG == 24 && sizeof(float32_t) == 4, "Pyco needs float to be IEEE 754 binary32");
    static_assert(DBL_MANT_DIG == 53 && sizeof(float64_t) == 8, "Pyco needs double to be IEEE 754 binary64");

    // ---- allocation ---------------------------------------------------------------------------------------------

    // How Pyco gets memory: a host passes one of these wherever Pyco asks for an allocator, and Pyco never allocates
    // any other way. A null `const allocator_t *` is the heap allocator below.
    //
    // The contract Pyco keeps: `size` is never 0; `alignment` is a power of two no larger than MAXIMUM_ALIGNMENT;
    // `reallocate` and `free` receive a block's size and alignment exactly as it was allocated (or last reallocated);
    // Pyco never frees 0 or frees a block twice; and an allocator is called from one thread at a time unless the host
    // makes it thread-safe. The contract an allocator keeps: a block aligned to at least `alignment`, or 0 when it
    // can't give one (Pyco then fails the operation, changing nothing). `allocate` and `free` are required.
    struct allocator_t
    {
        void *(*allocate)(void *user_data, size_t size, size_t alignment);
        void *(*reallocate)(void *user_data, void *pointer, size_t old_size, size_t new_size, size_t alignment); // 0 = allocate, copy, free
        void (*free)(void *user_data, void *pointer, size_t size, size_t alignment);
        void *user_data;
    };

    // The C library's heap, honouring every alignment up to MAXIMUM_ALIGNMENT: the allocator a null pointer means.
    const allocator_t *heap_allocator();
} // namespace pyco
