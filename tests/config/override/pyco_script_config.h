#pragma once
// config/override/pyco_script_config.h - an embedding program's own copy of pyco_script_config.h, as the override check
// builds against it (config/override_check.cpp). Like any copy it defines every constant the library's copy defines; it
// also defines a marker the library's copy lacks, so the check can tell which copy pyco_script.h included.

#include <stddef.h>
#include <stdint.h>

namespace pyco_script
{
    constexpr size_t DEFAULT_ALIGNMENT = 16;
    constexpr size_t MAXIMUM_ALIGNMENT = 4096;
    constexpr size_t HEAP_MALLOC_ALIGNMENT = __STDCPP_DEFAULT_NEW_ALIGNMENT__ > alignof(max_align_t) ? __STDCPP_DEFAULT_NEW_ALIGNMENT__ : alignof(max_align_t);
    constexpr size_t ARENA_FIRST_CHUNK_SIZE = 64 * 1024;
    constexpr size_t ARENA_LARGEST_CHUNK_SIZE = 16 * 1024 * 1024;
    constexpr uint32_t VM_RECURSION_LIMIT = 1024;
    constexpr uint32_t VM_NESTED_ENTRIES = 16;
    // A second host's configuration of the VM, unlike the library's copy, so the edge check (config/override_edge.cpp)
    // holds a constant's run to the same memory limit under it (plans/006-abstraction 04 R6, AQ476).
    constexpr uint32_t VM_REGISTER_CAPACITY = 256;
    constexpr uint64_t VM_MEMORY_CHUNK_SIZE = 4 * 1024;

    constexpr uint32_t _CONFIG_OVERRIDE_MARKER = 7;
} // namespace pyco_script
