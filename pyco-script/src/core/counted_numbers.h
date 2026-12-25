#pragma once
// core/counted_numbers.h - the float parsers with their exact path's work counted, for the compile-time VM alone
// (plans/006-abstraction 04 R24, R28, AQ510). vm_compile_time.h includes it, never vm.h, so the run's VM, which
// never counts, reads none of it (R25). Each is numbers.h's parser of the same name, whose result it gives exactly,
// and adds to `*places`, saturating, the work of each exact comparison its rounding takes when Eisel-Lemire's product
// cannot decide (a decimal near a halfway point): the significant digits it reads into a big integer, at most 769 for
// a float64 and 114 for a float32, and the power of five it multiplies by, at most about 1,100. A decimal the product
// decides adds nothing.

#include "../internal.h"

namespace pyco_script
{
    namespace core
    {
        bool parse_float64(string_view_t text, float64_t *value, uint64_t *places);
        bool parse_float32(string_view_t text, float32_t *value, uint64_t *places);
    } // namespace core
} // namespace pyco_script
