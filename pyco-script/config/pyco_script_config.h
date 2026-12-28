#pragma once
// pyco_script_config.h - Pyco Script's compile-time configuration.
//
// To change a value, copy this file into a directory of your own, edit the copy, and point the CMake cache variable
// PYCO_SCRIPT_CONFIG_DIRECTORY at that directory. The include path decides which file is used; no macros are involved.
// The library and the program that embeds it must be built with the same copy, which the PUBLIC include path ensures.
// A copy defines every constant this file defines; pyco-script/src/internal.h checks the values it relies on.

#include <stddef.h>
#include <stdint.h>

namespace pyco_script
{
    // ---- allocation ---------------------------------------------------------------------------------------------

    // The alignment Pyco Script asks for when it needs nothing more: enough for every scalar, and for the VM's vec4 and
    // quat registers.
    constexpr size_t DEFAULT_ALIGNMENT = 16;
    // The largest alignment Pyco Script ever asks an allocator for: a page. Cache-line (64) alignment of hot VM data is
    // the realistic case above the default.
    constexpr size_t MAXIMUM_ALIGNMENT = 4096;
    // The alignment every block from the C library's malloc and realloc has, which the heap allocator relies on: a
    // request aligned to this or less goes to malloc as it is, and only a larger one is over-allocated and aligned
    // inside. The default is the larger of alignof(max_align_t) and what the compiler declares operator new
    // guarantees (C++17's __STDCPP_DEFAULT_NEW_ALIGNMENT__): 16 on 64-bit macOS, Linux and Windows, 8 on 32-bit x86
    // and ARM. A host whose malloc aligns to less sets it lower; builds with asserts on check every block malloc and
    // realloc return against it.
    constexpr size_t HEAP_MALLOC_ALIGNMENT = __STDCPP_DEFAULT_NEW_ALIGNMENT__ > alignof(max_align_t) ? __STDCPP_DEFAULT_NEW_ALIGNMENT__ : alignof(max_align_t);

    // An arena's first chunk, and the size its chunks double up to. A request larger than the largest chunk gets a
    // chunk of exactly its own size.
    constexpr size_t ARENA_FIRST_CHUNK_SIZE = 64 * 1024;
    constexpr size_t ARENA_LARGEST_CHUNK_SIZE = 16 * 1024 * 1024;

    // ---- the VM -------------------------------------------------------------------------------------------------

    // An execution context's recursion limit when its options give none: how deeply script calls may nest, the host's
    // call of an entry counting one level.
    constexpr uint32_t VM_RECURSION_LIMIT = 1024;
    // How many entries of one execution context may stand inside each other, the outermost counted: a host's function
    // that a script calls may start another, and each stands on the thread's own stack too, with the host's frames: a
    // level takes about 4,400 bytes of it in an optimized build and 11,000 in a debug one, and the host's own more.
    constexpr uint32_t VM_NESTED_ENTRIES = 16;
    // An execution context's first register stack, in registers, when its options give none. It grows by doubling,
    // never past what the recursion limit lets frames of 256 registers fill, so a host that wants no allocation in a
    // run gives a first capacity that large.
    constexpr uint32_t VM_REGISTER_CAPACITY = 4096;
    // The frames' memory, which holds their struct slots: a chunk's size, kept once made, a frame larger than it
    // getting a chunk of its own size.
    constexpr uint64_t VM_MEMORY_CHUNK_SIZE = 64 * 1024;
} // namespace pyco_script
