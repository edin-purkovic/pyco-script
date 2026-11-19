// tools/rounding_check.cpp - core's own `floor`, `ceil`, `trunc` and `round` by the significand's bits
// (pyco-script/src/core/math.h), which a target without the instructions runs, held to the instructions core uses where
// the target has them, over every float32 input (plans/005-data 09 R15), each NaN alike with any NaN:
//
//     build/release/bin/pyco-script-rounding-check
//
// It prints the inputs checked and each function's differences, the first few with their bits, and exits 1 on any. On a
// target without the instructions core's functions are the routines themselves, and the check holds trivially. Four
// threads, a quarter of the inputs each; its ctest entry, pyco-script-rounding-check, is release's.

#include <pyco-script/src/internal.h>

#include <pthread.h>
#include <stdio.h>

using namespace pyco_script;

namespace
{
    constexpr uint32_t _THREADS = 4;
    constexpr uint32_t _FUNCTIONS = 4;
    constexpr uint32_t _SHOWN_MOST = 4;

    struct _part_t
    {
        uint64_t first;
        uint64_t last;
        uint64_t differences[_FUNCTIONS];
        uint32_t shown[_FUNCTIONS][_SHOWN_MOST];
    };

    bool _alike(float actual, float expected)
    {
        return (actual != actual && expected != expected) || core::bits_of(actual) == core::bits_of(expected);
    }

    void *_check(void *argument)
    {
        _part_t *part = static_cast<_part_t *>(argument);
        for (uint64_t bits = part->first; bits < part->last; bits++)
        {
            float x = core::float32_of(static_cast<uint32_t>(bits));
            bool alike[_FUNCTIONS] = {_alike(core::floor_by_bits(x), core::math_floor(x)), _alike(core::ceil_by_bits(x), core::math_ceil(x)),
                                      _alike(core::truncate_by_bits(x), core::math_trunc(x)), _alike(core::round_by_bits(x), core::math_round(x))};
            for (uint32_t function = 0; function < _FUNCTIONS; function++)
            {
                if (!alike[function])
                {
                    if (part->differences[function] < _SHOWN_MOST)
                    {
                        part->shown[function][part->differences[function]] = static_cast<uint32_t>(bits);
                    }
                    part->differences[function]++;
                }
            }
        }
        return nullptr;
    }
} // namespace

int main()
{
    static const char *const NAMES[_FUNCTIONS] = {"floor", "ceil", "trunc", "round"};
    _part_t parts[_THREADS] = {};
    pthread_t threads[_THREADS];
    for (uint32_t index = 0; index < _THREADS; index++)
    {
        parts[index].first = (uint64_t{1} << 32) / _THREADS * index;
        parts[index].last = (uint64_t{1} << 32) / _THREADS * (index + 1);
        if (pthread_create(&threads[index], nullptr, _check, &parts[index]) != 0)
        {
            printf("pyco-script-rounding-check: a thread could not start\n");
            return 1;
        }
    }
    for (uint32_t index = 0; index < _THREADS; index++)
    {
        pthread_join(threads[index], nullptr);
    }
    uint64_t total = 0;
    for (uint32_t function = 0; function < _FUNCTIONS; function++)
    {
        uint64_t differences = 0;
        for (uint32_t index = 0; index < _THREADS; index++)
        {
            differences += parts[index].differences[function];
            for (uint32_t shown = 0; shown < parts[index].differences[function] && shown < _SHOWN_MOST; shown++)
            {
                printf("pyco-script-rounding-check: %s of 0x%08x: the routine's bits differ from the instruction's\n", NAMES[function], parts[index].shown[function][shown]);
            }
        }
        printf("pyco-script-rounding-check: %s: %llu differences\n", NAMES[function], static_cast<unsigned long long>(differences));
        total += differences;
    }
    printf("pyco-script-rounding-check: 4294967296 float32 inputs, 4 functions: %s\n", total == 0 ? "held" : "NOT HELD");
    return total == 0 ? 0 : 1;
}
