// core/assert.cpp - what a failed PYCO_SCRIPT_ASSERT does (pyco-script/src/internal.h): one line on stderr, then a
// trap.
//
// The trap is a CPU trap instruction, not abort(): a debugger stops right here, with the failing assert one frame up
// and nothing unwound, and the library needs no C function beyond fprintf for it
// (cmake/pyco_script_dependency_check.cmake).

#include "../internal.h"

#include <stdio.h>

#if defined(_MSC_VER)
#include <intrin.h> // __fastfail
#endif

namespace pyco_script
{
    void _assert_failed(const char *file, int32_t line, const char *condition, const char *message)
    {
        fprintf(stderr, "PYCO_SCRIPT_ASSERT failed: %s:%d: %s: %s\n", file, static_cast<int>(line), condition, message);
#if defined(_MSC_VER)
        __fastfail(7); // FAST_FAIL_FATAL_APP_EXIT
#else
        __builtin_trap();
#endif
    }
} // namespace pyco_script
