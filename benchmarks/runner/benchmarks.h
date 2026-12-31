#pragma once
// benchmarks/runner/benchmarks.h - the C++ references of the benchmarks (plans/003 11): for each, the same algorithm
// with the same types and widths as its Pyco Script program, in a translation unit of its own
// (benchmarks/<name>/<name>.cpp), each kernel noinline, its inputs read at run time and its result returned, so the C++
// compiler can't fold the work away. The runner (run_benchmarks.cpp) holds each Pyco Script result to them.
//
// Two references each (R3):
// - the plain one, idiomatic C++ with no overflow checks, the baseline D3 measures against;
// - the checked one, every integer operation Pyco Script checks done by `__builtin_*_overflow` and its kin, so a second
//   ratio measures the interpreter apart from the checks Pyco Script's semantics owe. It returns false where Pyco
//   Script traps.
// fib has a third, whose calls go through a pointer the runner holds (`fib_self`), so the compiler keeps both of
// its calls, as Pyco Script makes them.
//
// A reference takes the arguments as the runner read them and gives its result's bits as pyco_script.h's value holds
// them: a signed result sign-extended to 64 bits, an unsigned one zero-extended.

#include <stdint.h>

#if defined(_MSC_VER)
#define BENCHMARK_NOINLINE __declspec(noinline)
#include <intrin.h>
// A barrier the compiler moves no memory access across, so a loop's round can't be taken out of the loop.
#define BENCHMARK_BARRIER() _ReadWriteBarrier()
// A value the compiler can no longer know, so a call taking it in a loop is made every round (R32).
#define BENCHMARK_OPAQUE(value)                \
    do                                         \
    {                                          \
        volatile auto _opaque_copy = (value);  \
        (value) = _opaque_copy;                \
    } while (0)
// A pointer whose pointee the compiler must take as read and written, so a copy into it is made whole.
#define BENCHMARK_ESCAPE(pointer) _ReadWriteBarrier()
#else
#define BENCHMARK_NOINLINE __attribute__((noinline))
#define BENCHMARK_BARRIER() __asm__ __volatile__("" ::: "memory")
// A value the compiler can no longer know, so a call taking it in a loop is made every round (R32): a call that reads
// no memory, given what it was given last round, is otherwise taken out of the loop, which a memory barrier can't stop.
#define BENCHMARK_OPAQUE(value) __asm__ __volatile__("" : "+r"(value))
// A pointer whose pointee the compiler must take as read and written, so a copy into it is made whole.
#define BENCHMARK_ESCAPE(pointer) __asm__ __volatile__("" : : "r"(pointer) : "memory")
#endif

namespace benchmarks
{
    // The checked references' arithmetic: true with the result when it fits, false where Pyco Script traps
    // (integer_overflow, or division_by_zero for a divisor of 0). clang's and gcc's builtins; MSVC's branch by wider
    // arithmetic or by bounds, unbuilt here (docs/claude/verification.md, by hand).
#if defined(_MSC_VER)
    inline bool add_checked(int32_t a, int32_t b, int32_t *result)
    {
        int64_t wide = static_cast<int64_t>(a) + b;
        *result = static_cast<int32_t>(wide);
        return wide >= INT32_MIN && wide <= INT32_MAX;
    }
    inline bool sub_checked(int32_t a, int32_t b, int32_t *result)
    {
        int64_t wide = static_cast<int64_t>(a) - b;
        *result = static_cast<int32_t>(wide);
        return wide >= INT32_MIN && wide <= INT32_MAX;
    }
    inline bool mul_checked(int32_t a, int32_t b, int32_t *result)
    {
        int64_t wide = static_cast<int64_t>(a) * b;
        *result = static_cast<int32_t>(wide);
        return wide >= INT32_MIN && wide <= INT32_MAX;
    }
    inline bool add_checked(int64_t a, int64_t b, int64_t *result)
    {
        if ((b > 0 && a > INT64_MAX - b) || (b < 0 && a < INT64_MIN - b))
        {
            return false;
        }
        *result = a + b;
        return true;
    }
    inline bool mul_checked(int64_t a, int64_t b, int64_t *result)
    {
        if (a != 0 && b != 0 && ((a == -1 && b == INT64_MIN) || (b == -1 && a == INT64_MIN) || (a > 0 ? (b > 0 ? a > INT64_MAX / b : b < INT64_MIN / a) : (b > 0 ? a < INT64_MIN / b : a < INT64_MAX / b))))
        {
            return false;
        }
        *result = a * b;
        return true;
    }
#else
    inline bool add_checked(int32_t a, int32_t b, int32_t *result)
    {
        return !__builtin_add_overflow(a, b, result);
    }
    inline bool sub_checked(int32_t a, int32_t b, int32_t *result)
    {
        return !__builtin_sub_overflow(a, b, result);
    }
    inline bool mul_checked(int32_t a, int32_t b, int32_t *result)
    {
        return !__builtin_mul_overflow(a, b, result);
    }
    inline bool add_checked(int64_t a, int64_t b, int64_t *result)
    {
        return !__builtin_add_overflow(a, b, result);
    }
    inline bool mul_checked(int64_t a, int64_t b, int64_t *result)
    {
        return !__builtin_mul_overflow(a, b, result);
    }
#endif
    // `/` and `%` trap on a divisor of 0, and on the smallest value by -1, whose quotient does not fit.
    inline bool divide_checked(int32_t a, int32_t b, int32_t *result)
    {
        if (b == 0 || (a == INT32_MIN && b == -1))
        {
            return false;
        }
        *result = a / b;
        return true;
    }
    inline bool remainder_checked(int32_t a, int32_t b, int32_t *result)
    {
        if (b == 0 || (a == INT32_MIN && b == -1))
        {
            return false;
        }
        *result = a % b;
        return true;
    }
    inline bool divide_checked(int64_t a, int64_t b, int64_t *result)
    {
        if (b == 0 || (a == INT64_MIN && b == -1))
        {
            return false;
        }
        *result = a / b;
        return true;
    }
    inline bool remainder_checked(int64_t a, int64_t b, int64_t *result)
    {
        if (b == 0 || (a == INT64_MIN && b == -1))
        {
            return false;
        }
        *result = a % b;
        return true;
    }

    // A signed result's bits, sign-extended, as pyco_script.h's value of a signed type holds them.
    inline uint64_t bits_of(int32_t value)
    {
        return static_cast<uint64_t>(static_cast<int64_t>(value));
    }
    inline uint64_t bits_of(int64_t value)
    {
        return static_cast<uint64_t>(value);
    }

    using plain_t = uint64_t (*)(const int32_t *arguments);
    using checked_t = bool (*)(const int32_t *arguments, uint64_t *result);

    uint64_t fib(const int32_t *arguments);
    bool fib_checked(const int32_t *arguments, uint64_t *result);
    uint64_t fib_both_calls(const int32_t *arguments);
    // The pointer fib_both_calls recurses through. Volatile, so every call loads it and calls what it holds: the
    // compiler can't see the callee, and so can't turn either call into a loop, even with link-time optimization,
    // which would see the pointer written once (pyco-62). One load a call is noise beside the call.
    extern int32_t (*volatile fib_self)(int32_t n);
    int32_t fib_both_calls_of(int32_t n);

    uint64_t fib_iterative(const int32_t *arguments);
    bool fib_iterative_checked(const int32_t *arguments, uint64_t *result);
    uint64_t tak(const int32_t *arguments);
    bool tak_checked(const int32_t *arguments, uint64_t *result);
    uint64_t loops(const int32_t *arguments);
    bool loops_checked(const int32_t *arguments, uint64_t *result);
    uint64_t primes(const int32_t *arguments);
    bool primes_checked(const int32_t *arguments, uint64_t *result);
    uint64_t collatz(const int32_t *arguments);
    bool collatz_checked(const int32_t *arguments, uint64_t *result);
    uint64_t hash(const int32_t *arguments);
    bool hash_checked(const int32_t *arguments, uint64_t *result);
    uint64_t mandelbrot(const int32_t *arguments);
    bool mandelbrot_checked(const int32_t *arguments, uint64_t *result);
    // Counted values (counted/counted.cpp, plans/005-data 06 R26): the four `calls_K` share `calls`, since a C++ call
    // holds no counted slot.
    uint64_t appended(const int32_t *arguments);
    bool appended_checked(const int32_t *arguments, uint64_t *result);
    uint64_t passed(const int32_t *arguments);
    bool passed_checked(const int32_t *arguments, uint64_t *result);
    uint64_t calls(const int32_t *arguments);
    bool calls_checked(const int32_t *arguments, uint64_t *result);
    uint64_t calls_through(const int32_t *arguments);
    bool calls_through_checked(const int32_t *arguments, uint64_t *result);
    // A host's functions called from a script (hosted/hosted.cpp, plans/007-boundary 02): the same functions called
    // from C++.
    uint64_t host_numbers(const int32_t *arguments);
    bool host_numbers_checked(const int32_t *arguments, uint64_t *result);
    uint64_t host_struct(const int32_t *arguments);
    bool host_struct_checked(const int32_t *arguments, uint64_t *result);
    uint64_t host_property(const int32_t *arguments);
    bool host_property_checked(const int32_t *arguments, uint64_t *result);
    uint64_t host_interface(const int32_t *arguments);
    bool host_interface_checked(const int32_t *arguments, uint64_t *result);
    uint64_t host_text(const int32_t *arguments);
    bool host_text_checked(const int32_t *arguments, uint64_t *result);
    uint64_t host_callback(const int32_t *arguments);
    bool host_callback_checked(const int32_t *arguments, uint64_t *result);
    uint64_t host_emit(const int32_t *arguments);
    bool host_emit_checked(const int32_t *arguments, uint64_t *result);
    // Dynamic arrays (arrays/arrays.cpp, 06 R7, R26): `sum_index` and `sum_for` share `sum_index`, since C++ walks an
    // array one way.
    uint64_t sum_index(const int32_t *arguments);
    bool sum_index_checked(const int32_t *arguments, uint64_t *result);
    uint64_t pushed(const int32_t *arguments);
    bool pushed_checked(const int32_t *arguments, uint64_t *result);
    uint64_t sieve(const int32_t *arguments);
    bool sieve_checked(const int32_t *arguments, uint64_t *result);
    // Struct constants (constants/constants.cpp, 06 R36): a nested default copied whole each round, under the inline
    // threshold and past it.
    uint64_t copied_under(const int32_t *arguments);
    bool copied_under_checked(const int32_t *arguments, uint64_t *result);
    uint64_t copied_over(const int32_t *arguments);
    bool copied_over_checked(const int32_t *arguments, uint64_t *result);
    // Vectors (particles/particles.cpp, 08, Q6's kernel): 10,000 particles moved n steps, their positions' bits hashed.
    uint64_t particles(const int32_t *arguments);
    bool particles_checked(const int32_t *arguments, uint64_t *result);
    // Matrices (matrices/matrices.cpp, 08-2, Q6's kernels): `m * v` over 1,000 points and `m * r` over 100 frames, n
    // rounds, their sums' bits hashed.
    uint64_t transforms(const int32_t *arguments);
    bool transforms_checked(const int32_t *arguments, uint64_t *result);
    uint64_t compositions(const int32_t *arguments);
    bool compositions_checked(const int32_t *arguments, uint64_t *result);
    // W13's kernels (plans/005-data 12 R2, each in benchmarks/<name>/): 64 bodies' n-body steps, a word count into a
    // map, two sorts, strings built by the `strings` module, and entities stepped through an enum's states.
    uint64_t nbody(const int32_t *arguments);
    bool nbody_checked(const int32_t *arguments, uint64_t *result);
    uint64_t words(const int32_t *arguments);
    bool words_checked(const int32_t *arguments, uint64_t *result);
    uint64_t sorted_structs(const int32_t *arguments);
    bool sorted_structs_checked(const int32_t *arguments, uint64_t *result);
    uint64_t sorted_keys(const int32_t *arguments);
    bool sorted_keys_checked(const int32_t *arguments, uint64_t *result);
    uint64_t built(const int32_t *arguments);
    bool built_checked(const int32_t *arguments, uint64_t *result);
    uint64_t states(const int32_t *arguments);
    bool states_checked(const int32_t *arguments, uint64_t *result);
    // M4b's kernels (plans/006-abstraction 05 X13): records sorted by keys computed once an element, by a plain
    // function and by one with a captured value; member calls over an array of three types, each object a counted block
    // of its own; and a table made by the compiler, or once a run.
    uint64_t sorted_by(const int32_t *arguments);
    bool sorted_by_checked(const int32_t *arguments, uint64_t *result);
    uint64_t sorted_by_captured(const int32_t *arguments);
    bool sorted_by_captured_checked(const int32_t *arguments, uint64_t *result);
    uint64_t shapes(const int32_t *arguments);
    bool shapes_checked(const int32_t *arguments, uint64_t *result);
    uint64_t shapes_grown(const int32_t *arguments);
    bool shapes_grown_checked(const int32_t *arguments, uint64_t *result);
    uint64_t baked(const int32_t *arguments);
    bool baked_checked(const int32_t *arguments, uint64_t *result);
    uint64_t unbaked(const int32_t *arguments);
    bool unbaked_checked(const int32_t *arguments, uint64_t *result);
    // Totals kept in a struct (totals/totals.cpp, plans/008-speed 02 P).
    uint64_t totals(const int32_t *arguments);
    bool totals_checked(const int32_t *arguments, uint64_t *result);
    // Stage 06's kernels (plans/008-speed 06 W3): a vector or a struct chosen between two; vectors' lengths, products
    // and directions; sines, cosines and angles; and sums, a least, a greatest and a fill of whole arrays.
    uint64_t chosen(const int32_t *arguments);
    bool chosen_checked(const int32_t *arguments, uint64_t *result);
    uint64_t flock(const int32_t *arguments);
    bool flock_checked(const int32_t *arguments, uint64_t *result);
    uint64_t turrets(const int32_t *arguments);
    bool turrets_checked(const int32_t *arguments, uint64_t *result);
    uint64_t wholes(const int32_t *arguments);
    bool wholes_checked(const int32_t *arguments, uint64_t *result);

    // The self-test's references (runner/fixtures.cpp): one that gives its input, and one folded on a constant.
    uint64_t identity(const int32_t *arguments);
    bool identity_checked(const int32_t *arguments, uint64_t *result);
    uint64_t constant(const int32_t *arguments);
    bool constant_checked(const int32_t *arguments, uint64_t *result);

    // The boundary's C++ counterparts (boundary/boundary.cpp): a call across translation units of a function that
    // returns 0, and of one of four parameters and two results.
    int32_t nothing();
    void four(int32_t a, int32_t b, int32_t c, int32_t d, int32_t *first, int32_t *second);
} // namespace benchmarks
