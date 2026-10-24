#pragma once
// internal.h - the seams between Pyco's modules: what several of them share and no host sees. The library's sources
// include it as "../internal.h", and the test suites as <pyco/src/internal.h>.
//
// It holds the three macros every module uses. They are macros only because the preprocessor is needed: PYCO_ASSERT
// for __FILE__, __LINE__ and the condition's text, PYCO_COUNT_OF for an unevaluated operand that works on any array
// in a constant expression, and PYCO_UNUSED so the reason stands where the value is marked.

#include <pyco/pyco.h>

// The build defines PYCO_ASSERTS as 0 or 1 for every Pyco target (cmake/pyco_flags.cmake). Without it every assert
// would silently be compiled one way, so its absence is an error.
#if !defined(PYCO_ASSERTS)
#error "PYCO_ASSERTS must be defined to 0 or 1 by the build (cmake/pyco_flags.cmake)"
#endif

namespace pyco
{
    // What a failed PYCO_ASSERT does: one line on stderr naming the place and the condition, then a trap. There is no
    // handler to install: a failed assert is a bug in Pyco, and a handler would be global mutable state (D8).
    [[noreturn]] void _assert_failed(const char *file, int32_t line, const char *condition, const char *message);

    // Never defined: PYCO_COUNT_OF only takes the size of its result. Binding a reference to an array of N elements
    // is what refuses a pointer, which `sizeof(a) / sizeof(a[0])` would accept and miscount.
    template <typename T, size_t N>
    char (&_count_of(T (&array)[N]))[N];
} // namespace pyco

// Checks an invariant of Pyco's own code. The condition is always compiled, so it type-checks and counts as a use in
// every build, but it is evaluated only when PYCO_ASSERTS is 1: in release it costs nothing. `message` is a string
// literal saying what should have held. A static function that only asserts call is never emitted with asserts off,
// which clang reports (-Wunneeded-internal-declaration): mark that function [[maybe_unused]], with the reason.
#define PYCO_ASSERT(condition, message)                                          \
    do                                                                           \
    {                                                                            \
        if constexpr (PYCO_ASSERTS != 0)                                         \
        {                                                                        \
            if (!(condition))                                                    \
            {                                                                    \
                ::pyco::_assert_failed(__FILE__, __LINE__, #condition, message); \
            }                                                                    \
        }                                                                        \
    } while (0)

// The number of elements of an array, as a uint32_t constant expression. A pointer does not compile.
#define PYCO_COUNT_OF(array) (static_cast<uint32_t>(sizeof(::pyco::_count_of(array))))

// Marks a value as deliberately unused, with the reason written beside it.
#define PYCO_UNUSED(value) static_cast<void>(value)
