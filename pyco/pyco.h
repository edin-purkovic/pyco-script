#pragma once
// pyco.h - Pyco's public API: the one header a program that embeds Pyco includes.
//
// This stage of the library exposes only the types the rest of the API is written in. Everything else in the
// library is internal (pyco/src/internal.h), and nothing here depends on how the library was built: the public
// header holds no asserts and no build-dependent definitions.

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
} // namespace pyco
