#pragma once
// pyco_config.h - Pyco's compile-time configuration.
//
// To change a value, copy this file into a directory of your own, edit the copy, and point the CMake cache variable
// PYCO_CONFIG_DIRECTORY at that directory. The include path decides which file is used; no macros are involved. The
// library and the program that embeds it must be built with the same copy, which the PUBLIC include path ensures.
// A copy defines every constant this file defines.
//
// The first constants arrive with the allocators (plan 002, stage 02).

#include <stdint.h>

namespace pyco
{
} // namespace pyco
